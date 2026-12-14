#include "geometry/cad_geometry.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <stdexcept>
#include <string>
#include <utility>

#ifndef CFDWORKBENCH_WITH_OCCT
#define CFDWORKBENCH_WITH_OCCT 0
#endif

#if CFDWORKBENCH_WITH_OCCT
#include <BRepBndLib.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Geom_Curve.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IGESControl_Reader.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <Poly_Polygon3D.hxx>
#include <Precision.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Version.hxx>
#include <StlAPI_Reader.hxx>
#include <TopAbs_Orientation.hxx>
#include <TopAbs_ShapeEnum.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <Bnd_Box.hxx>
#include <gp_Pnt.hxx>
#include <TColgp_Array1OfPnt.hxx>
#endif

namespace cfdworkbench::geometry {

class CadGeometryNative {
public:
#if CFDWORKBENCH_WITH_OCCT
    explicit CadGeometryNative(TopoDS_Shape value) : shape(std::move(value)) {}
    TopoDS_Shape shape;
#endif
};

namespace {

std::string lowerExtension(const std::filesystem::path& file)
{
    std::string extension = file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return extension;
}

#if CFDWORKBENCH_WITH_OCCT

std::string statusText(IFSelect_ReturnStatus status)
{
    switch (status) {
    case IFSelect_RetDone: return "reader completed successfully";
    case IFSelect_RetVoid: return "reader returned no data";
    case IFSelect_RetError: return "reader reported an error";
    case IFSelect_RetFail: return "reader failed";
    case IFSelect_RetStop: return "reader stopped";
    default: return "reader returned an unknown status";
    }
}

TopoDS_Shape readShape(const std::filesystem::path& file)
{
    // OCCT file readers accept UTF-8 paths on supported modern builds; using
    // u8string avoids the active Windows ANSI code page corrupting user paths.
    const std::string nativePath = file.u8string();
    if (nativePath.empty()) throw std::runtime_error("The CAD file path is empty.");
    const std::string extension = lowerExtension(file);

    TopoDS_Shape shape;
    if (extension == ".step" || extension == ".stp") {
        STEPControl_Reader reader;
        const IFSelect_ReturnStatus status = reader.ReadFile(nativePath.c_str());
        if (status != IFSelect_RetDone) {
            throw std::runtime_error("OpenCASCADE could not read the STEP file: " + statusText(status) + ".");
        }
        const Standard_Integer transferred = reader.TransferRoots();
        if (transferred <= 0) throw std::runtime_error("The STEP file contains no transferable geometric roots.");
        shape = reader.OneShape();
    } else if (extension == ".iges" || extension == ".igs") {
        IGESControl_Reader reader;
        const IFSelect_ReturnStatus status = reader.ReadFile(nativePath.c_str());
        if (status != IFSelect_RetDone) {
            throw std::runtime_error("OpenCASCADE could not read the IGES file: " + statusText(status) + ".");
        }
        const Standard_Integer transferred = reader.TransferRoots();
        if (transferred <= 0) throw std::runtime_error("The IGES file contains no transferable geometric roots.");
        shape = reader.OneShape();
    } else if (extension == ".brep") {
        BRep_Builder builder;
        if (!BRepTools::Read(shape, nativePath.c_str(), builder) || shape.IsNull()) {
            throw std::runtime_error("OpenCASCADE could not read the BREP file.");
        }
    } else if (extension == ".stl") {
        StlAPI_Reader reader;
        if (!reader.Read(shape, nativePath.c_str()) || shape.IsNull()) {
            throw std::runtime_error("OpenCASCADE could not read the STL file.");
        }
    } else {
        throw std::runtime_error("Unsupported CAD format. Supported formats are STEP, IGES, BREP and STL. Gmsh .geo files are meshing scripts, not CAD BREP files.");
    }

    if (shape.IsNull()) throw std::runtime_error("The CAD reader returned an empty shape.");
    return shape;
}

CadGeometryModel extractGeometry(const std::filesystem::path& file,
                                 const TopoDS_Shape& shape)
{
    CadGeometryModel model;
    model.source_path = file;
    model.source_format = lowerExtension(file).substr(1);
    model.native_shape = std::make_shared<CadGeometryNative>(shape);

    Bnd_Box bounds;
    BRepBndLib::Add(shape, bounds, Standard_True);
    if (!bounds.IsVoid()) {
        Standard_Real xmin = 0.0, ymin = 0.0, zmin = 0.0;
        Standard_Real xmax = 0.0, ymax = 0.0, zmax = 0.0;
        bounds.Get(xmin, ymin, zmin, xmax, ymax, zmax);
        model.bounds.minimum = {xmin, ymin, zmin};
        model.bounds.maximum = {xmax, ymax, zmax};
        model.bounds.valid = true;
    }

    for (TopExp_Explorer explorer(shape, TopAbs_SOLID); explorer.More(); explorer.Next()) ++model.solid_count;
    for (TopExp_Explorer explorer(shape, TopAbs_SHELL); explorer.More(); explorer.Next()) ++model.shell_count;

    TopTools_IndexedMapOfShape faceMap;
    TopExp::MapShapes(shape, TopAbs_FACE, faceMap);
    model.faces.reserve(static_cast<std::size_t>(faceMap.Extent()));

    // Build real body-to-face membership from the BREP. The earlier tree only
    // created Body 1..N labels from a count, which did not identify the faces
    // belonging to each body. Prefer solids, then shells; residual standalone
    // faces are grouped into connected surface bodies by shared topology edges.
    TopTools_IndexedMapOfShape bodyMap;
    if (model.solid_count > 0) {
        TopExp::MapShapes(shape, TopAbs_SOLID, bodyMap);
    } else if (model.shell_count > 0) {
        TopExp::MapShapes(shape, TopAbs_SHELL, bodyMap);
    }
    std::vector<int> faceBody(static_cast<std::size_t>(faceMap.Extent()), -1);
    for (Standard_Integer bodyIndex = 1; bodyIndex <= bodyMap.Extent(); ++bodyIndex) {
        CadBodyInfo body;
        body.id = static_cast<int>(model.bodies.size());
        body.name = (model.solid_count > 0 ? "Solid Body " : "Shell Body ") + std::to_string(bodyIndex);
        TopTools_IndexedMapOfShape bodyFaces;
        TopExp::MapShapes(bodyMap(bodyIndex), TopAbs_FACE, bodyFaces);
        for (Standard_Integer localFaceIndex = 1; localFaceIndex <= bodyFaces.Extent(); ++localFaceIndex) {
            const Standard_Integer globalFaceIndex = faceMap.FindIndex(bodyFaces(localFaceIndex));
            if (globalFaceIndex <= 0) continue;
            const int faceId = globalFaceIndex - 1;
            if (faceBody[static_cast<std::size_t>(faceId)] < 0) {
                faceBody[static_cast<std::size_t>(faceId)] = body.id;
                body.face_ids.push_back(faceId);
            }
        }
        if (!body.face_ids.empty()) model.bodies.push_back(std::move(body));
    }

    // Some IGES/STL imports arrive as compounds of faces rather than shells.
    // In that case, group connected faces by shared topological edges instead
    // of incorrectly labelling the entire compound as one body or inventing
    // body membership from the total face count.
    if (std::any_of(faceBody.begin(), faceBody.end(), [](int id) { return id < 0; })) {
        TopTools_IndexedDataMapOfShapeListOfShape edgeFaces;
        TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, edgeFaces);
        for (Standard_Integer seedIndex = 1; seedIndex <= faceMap.Extent(); ++seedIndex) {
            const int seedFaceId = seedIndex - 1;
            if (faceBody[static_cast<std::size_t>(seedFaceId)] >= 0) continue;

            CadBodyInfo body;
            body.id = static_cast<int>(model.bodies.size());
            body.name = "Surface Body " + std::to_string(body.id + 1);
            std::vector<int> pendingFaces{seedFaceId};
            faceBody[static_cast<std::size_t>(seedFaceId)] = body.id;
            while (!pendingFaces.empty()) {
                const int currentFaceId = pendingFaces.back();
                pendingFaces.pop_back();
                body.face_ids.push_back(currentFaceId);
                const TopoDS_Face currentFace = TopoDS::Face(faceMap(currentFaceId + 1));
                for (TopExp_Explorer edgeExplorer(currentFace, TopAbs_EDGE);
                     edgeExplorer.More(); edgeExplorer.Next()) {
                    const Standard_Integer adjacencyIndex = edgeFaces.FindIndex(edgeExplorer.Current());
                    if (adjacencyIndex <= 0) continue;
                    const TopTools_ListOfShape& adjacentFaces = edgeFaces.FindFromIndex(adjacencyIndex);
                    for (TopTools_ListIteratorOfListOfShape iterator(adjacentFaces);
                         iterator.More(); iterator.Next()) {
                        const Standard_Integer neighbourIndex = faceMap.FindIndex(iterator.Value());
                        if (neighbourIndex <= 0) continue;
                        const int neighbourFaceId = neighbourIndex - 1;
                        if (faceBody[static_cast<std::size_t>(neighbourFaceId)] >= 0) continue;
                        faceBody[static_cast<std::size_t>(neighbourFaceId)] = body.id;
                        pendingFaces.push_back(neighbourFaceId);
                    }
                }
            }
            model.bodies.push_back(std::move(body));
        }
    }
    model.body_count = model.bodies.size();

    for (Standard_Integer faceIndex = 1; faceIndex <= faceMap.Extent(); ++faceIndex) {
        const TopoDS_Face face = TopoDS::Face(faceMap(faceIndex));
        TopLoc_Location location;
        const Handle(Poly_Triangulation) triangulation = BRep_Tool::Triangulation(face, location);
        CadFaceInfo faceInfo;
        faceInfo.id = faceIndex - 1;
        faceInfo.body_id = faceBody[static_cast<std::size_t>(faceIndex - 1)];
        faceInfo.name = "Face " + std::to_string(faceIndex);
        if (!triangulation.IsNull()) {
            const std::size_t vertexOffset = model.vertices.size();
            model.vertices.reserve(model.vertices.size() + static_cast<std::size_t>(triangulation->NbNodes()));
            for (Standard_Integer nodeIndex = 1; nodeIndex <= triangulation->NbNodes(); ++nodeIndex) {
                gp_Pnt point = triangulation->Node(nodeIndex);
                point.Transform(location.Transformation());
                model.vertices.push_back({point.X(), point.Y(), point.Z()});
            }
            model.triangles.reserve(model.triangles.size() + static_cast<std::size_t>(triangulation->NbTriangles()));
            const bool reverse = face.Orientation() == TopAbs_REVERSED;
            for (Standard_Integer triangleIndex = 1; triangleIndex <= triangulation->NbTriangles(); ++triangleIndex) {
                Standard_Integer a = 0, b = 0, c = 0;
                triangulation->Triangle(triangleIndex).Get(a, b, c);
                if (reverse) std::swap(b, c);
                const auto ia = vertexOffset + static_cast<std::size_t>(a - 1);
                const auto ib = vertexOffset + static_cast<std::size_t>(b - 1);
                const auto ic = vertexOffset + static_cast<std::size_t>(c - 1);
                model.triangles.push_back({ia, ib, ic, faceInfo.id, faceInfo.body_id});
                ++faceInfo.triangle_count;
            }
        }
        model.faces.push_back(std::move(faceInfo));
    }

    // Keep original BREP edge topology and generate a lightweight display
    // polyline for each edge. The mesh is only a graphics tessellation; the
    // native TopoDS_Shape remains retained in native_shape for downstream CAD.
    TopTools_IndexedMapOfShape edgeMap;
    TopExp::MapShapes(shape, TopAbs_EDGE, edgeMap);
    model.edges.reserve(static_cast<std::size_t>(edgeMap.Extent()));
    model.edge_info.reserve(static_cast<std::size_t>(edgeMap.Extent()));
    for (Standard_Integer edgeIndex = 1; edgeIndex <= edgeMap.Extent(); ++edgeIndex) {
        const TopoDS_Edge edge = TopoDS::Edge(edgeMap(edgeIndex));
        CadEdgeInfo edgeInfo;
        edgeInfo.id = edgeIndex - 1;
        edgeInfo.name = "Edge " + std::to_string(edgeIndex);

        Standard_Real first = 0.0, last = 0.0;
        TopLoc_Location location;
        const Handle(Geom_Curve) curve = BRep_Tool::Curve(edge, location, first, last);
        CadPolyline polyline;
        polyline.edge_id = edgeInfo.id;
        if (!curve.IsNull() && std::isfinite(first) && std::isfinite(last)
            && std::abs(last - first) > Precision::PConfusion()) {
            // Adaptive-enough uniform sampling for the engineering viewport;
            // the native curve remains in the retained BREP for CAD operations.
            constexpr int segments = 24;
            polyline.points.reserve(segments + 1);
            for (int sample = 0; sample <= segments; ++sample) {
                const Standard_Real parameter = first + (last - first)
                    * static_cast<Standard_Real>(sample) / static_cast<Standard_Real>(segments);
                gp_Pnt point = curve->Value(parameter);
                point.Transform(location.Transformation());
                polyline.points.push_back({point.X(), point.Y(), point.Z()});
            }
        } else {
            // Faceted/triangulated imports (notably STL) may store an edge
            // polygon instead of an analytic Geom_Curve.
            TopLoc_Location polygonLocation;
            const Handle(Poly_Polygon3D) polygon = BRep_Tool::Polygon3D(edge, polygonLocation);
            if (!polygon.IsNull()) {
                const TColgp_Array1OfPnt& nodes = polygon->Nodes();
                polyline.points.reserve(static_cast<std::size_t>(nodes.Length()));
                for (Standard_Integer nodeIndex = nodes.Lower(); nodeIndex <= nodes.Upper(); ++nodeIndex) {
                    gp_Pnt point = nodes(nodeIndex);
                    point.Transform(polygonLocation.Transformation());
                    polyline.points.push_back({point.X(), point.Y(), point.Z()});
                }
            }
        }

        edgeInfo.has_display_polyline = polyline.points.size() >= 2;
        if (edgeInfo.has_display_polyline) model.edges.push_back(std::move(polyline));
        model.edge_info.push_back(std::move(edgeInfo));
    }

    if (model.vertices.empty() || model.triangles.empty()) {
        throw std::runtime_error("OpenCASCADE imported the CAD topology, but no display triangles were generated. Check that the file contains faces/surfaces.");
    }
    return model;
}

#endif

} // namespace

double CadBounds::diagonal() const noexcept
{
    if (!valid) return 0.0;
    const double dx = maximum.x - minimum.x;
    const double dy = maximum.y - minimum.y;
    const double dz = maximum.z - minimum.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool CadGeometryModel::empty() const noexcept
{
    return vertices.empty() || triangles.empty();
}

bool cadKernelAvailable() noexcept
{
#if CFDWORKBENCH_WITH_OCCT
    return true;
#else
    return false;
#endif
}

std::string cadKernelVersion()
{
#if CFDWORKBENCH_WITH_OCCT
    return OCC_VERSION_COMPLETE;
#else
    return "OpenCASCADE unavailable (build with CFDWORKBENCH_ENABLE_OCCT=ON and install OCCT development libraries)";
#endif
}

bool isSupportedCadFile(const std::filesystem::path& file)
{
    const auto extension = lowerExtension(file);
    return extension == ".step" || extension == ".stp"
        || extension == ".iges" || extension == ".igs"
        || extension == ".brep" || extension == ".stl";
}

std::vector<std::string> supportedCadExtensions()
{
    return {".step", ".stp", ".iges", ".igs", ".brep", ".stl"};
}

CadGeometryModel importCadGeometry(const std::filesystem::path& file,
                                   const CadImportOptions& options)
{
    if (!std::filesystem::exists(file)) throw std::runtime_error("CAD file does not exist: " + file.string());
    if (!std::filesystem::is_regular_file(file)) throw std::runtime_error("CAD input must be a regular file.");
    if (!isSupportedCadFile(file)) {
        throw std::runtime_error("Unsupported CAD file extension. Use STEP, IGES, BREP or STL.");
    }
    if (!std::isfinite(options.linear_deflection) || options.linear_deflection <= 0.0
        || !std::isfinite(options.angular_deflection_radians)
        || options.angular_deflection_radians <= 0.0
        || options.angular_deflection_radians >= 3.14159265358979323846) {
        throw std::runtime_error("CAD tessellation deflection values must be finite and positive; angular deflection must be less than pi radians.");
    }
#if CFDWORKBENCH_WITH_OCCT
    TopoDS_Shape shape = readShape(file);
    BRepCheck_Analyzer validity(shape, Standard_True);
    if (!validity.IsValid()) {
        throw std::runtime_error("OpenCASCADE imported the file, but its BREP topology is invalid. Repair the source geometry in a CAD system and re-export it before meshing.");
    }
    BRepMesh_IncrementalMesh mesher(shape,
                                    options.linear_deflection,
                                    options.relative_linear_deflection ? Standard_True : Standard_False,
                                    options.angular_deflection_radians,
                                    options.parallel_tessellation ? Standard_True : Standard_False);
    mesher.Perform();
    if (!mesher.IsDone()) throw std::runtime_error("OpenCASCADE failed to tessellate the imported CAD shape.");
    return extractGeometry(file, shape);
#else
    (void)options;
    throw std::runtime_error("CAD import is unavailable because CFD Workbench was built without OpenCASCADE. Install the OCCT development package and configure CMake with -DOpenCASCADE_DIR=<path-to-OpenCASCADEConfig.cmake>.");
#endif
}

} // namespace cfdworkbench::geometry
