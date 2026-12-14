#include "backends/openfoam/two_d_mesh_extruder.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <limits>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace cfdworkbench::openfoam {
namespace {

using Edge = std::pair<std::size_t, std::size_t>;

Edge edgeKey(std::size_t a, std::size_t b)
{
    return {std::min(a, b), std::max(a, b)};
}

std::vector<int> tagsOf(const mesh::MeshElement& element)
{
    if (!element.physical_tags.empty()) return element.physical_tags;
    return element.physical_tag > 0 ? std::vector<int>{element.physical_tag} : std::vector<int>{};
}

std::string physicalName(const mesh::MeshElement& element)
{
    if (!element.physical_names.empty() && !element.physical_names.front().empty())
        return element.physical_names.front();
    if (!element.physical_name.empty()) return element.physical_name;
    return "PhysicalGroup_" + std::to_string(element.physical_tag);
}

bool validWord(const std::string& word)
{
    static const std::regex pattern(R"(^[A-Za-z_][A-Za-z0-9_.-]*$)");
    return std::regex_match(word, pattern);
}

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << std::defaultfloat << value;
    return out.str();
}

struct CellRecord {
    const mesh::MeshElement* element = nullptr;
    std::vector<std::size_t> nodes;
    int physicalTag = 0;
    int gmshType = 0;
};

struct LineRecord {
    std::vector<std::size_t> nodes;
    int physicalTag = 0;
};

} // namespace

TwoDExtrusionResult TwoDMeshExtruder::extrude(
    const mesh::MeshData& source,
    const physics::EngineeringModelConfiguration& engineeringModel,
    double thickness,
    const std::filesystem::path& outputMeshFile)
{
    if (source.topological_dimension != 2)
        throw std::runtime_error("The 2D extrusion utility requires a topological-dimension-2 Gmsh surface mesh.");
    if (source.format != mesh::MeshFormat::Gmsh22 && source.format != mesh::MeshFormat::Gmsh41)
        throw std::runtime_error("2D extrusion requires an ASCII Gmsh MSH 2.2 or 4.1 source mesh.");
    if (!std::isfinite(thickness) || thickness <= 0.0)
        throw std::runtime_error("The 2D extrusion thickness must be finite and greater than zero metres.");
    const auto modelIssues = physics::validateEngineeringModelConfiguration(source, engineeringModel);
    if (!modelIssues.empty()) throw std::runtime_error("The saved 2D engineering model is invalid: " + modelIssues.front());
    if (source.points.empty() || source.cell_count == 0)
        throw std::runtime_error("The 2D mesh has no points or surface cells.");

    std::vector<CellRecord> cells;
    std::vector<LineRecord> lines;
    std::map<int, std::string> volumeNames;
    std::map<int, std::string> patchNames;
    std::map<int, std::size_t> lineCounts;
    double zMin = std::numeric_limits<double>::infinity();
    double zMax = -std::numeric_limits<double>::infinity();
    for (const auto& point : source.points) {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            throw std::runtime_error("The 2D mesh contains non-finite node coordinates.");
        zMin = std::min(zMin, point.z);
        zMax = std::max(zMax, point.z);
    }
    const double coordinateScale = std::max({1.0, std::abs(zMin), std::abs(zMax)});
    if (zMax - zMin > coordinateScale * 1.0e-10)
        throw std::runtime_error("Only planar meshes parallel to the XY plane can be extruded as 2D OpenFOAM cases.");

    for (const auto& element : source.elements) {
        if (element.dimension == 2) {
            if ((element.gmsh_type != 2 && element.gmsh_type != 3)
                || element.point_indices.size() != (element.gmsh_type == 2 ? 3U : 4U))
                throw std::runtime_error("Only first-order Gmsh triangles and quadrilaterals are supported for 2D extrusion.");
            const auto tags = tagsOf(element);
            if (tags.size() != 1 || tags.front() <= 0)
                throw std::runtime_error("Every 2D surface cell must have exactly one physical surface tag.");
            const auto name = physicalName(element);
            if (!validWord(name)) throw std::runtime_error("Invalid physical surface-region name: " + name);
            const auto found = volumeNames.find(tags.front());
            if (found != volumeNames.end() && found->second != name)
                throw std::runtime_error("A physical surface tag is associated with inconsistent region names.");
            volumeNames[tags.front()] = name;
            cells.push_back({&element, element.point_indices, tags.front(), element.gmsh_type});
        } else if (element.dimension == 1) {
            if (element.gmsh_type != 1 || element.point_indices.size() != 2)
                throw std::runtime_error("Every 2D boundary segment must be a first-order two-node Gmsh line element.");
            const auto tags = tagsOf(element);
            if (tags.size() != 1 || tags.front() <= 0)
                throw std::runtime_error("Every 2D boundary line must belong to exactly one physical curve group.");
            lines.push_back({element.point_indices, tags.front()});
            ++lineCounts[tags.front()];
        }
    }
    if (cells.size() != source.cell_count || cells.empty())
        throw std::runtime_error("The parsed 2D surface-cell count is inconsistent with the source mesh.");

    for (const auto& patch : source.boundary_patches) {
        if (patch.dimension != 1 || patch.physical_tag <= 0 || !validWord(patch.name))
            throw std::runtime_error("A 2D boundary patch has an invalid name, dimension or physical tag.");
        if (lineCounts[patch.physical_tag] != patch.face_count || patch.face_count == 0)
            throw std::runtime_error("A named 2D boundary patch has a line-element count mismatch: " + patch.name);
        patchNames.emplace(patch.physical_tag, patch.name);
    }
    if (patchNames.empty()) throw std::runtime_error("The 2D mesh has no physical curve boundary groups.");

    std::map<Edge, std::size_t> edgeIncidence;
    for (const auto& cell : cells) {
        for (std::size_t i = 0; i < cell.nodes.size(); ++i) {
            const auto a = cell.nodes[i];
            const auto b = cell.nodes[(i + 1) % cell.nodes.size()];
            if (a >= source.points.size() || b >= source.points.size() || a == b)
                throw std::runtime_error("The 2D mesh contains invalid cell connectivity.");
            ++edgeIncidence[edgeKey(a, b)];
        }
    }
    std::map<Edge, int> boundaryAssignments;
    for (const auto& line : lines) {
        const auto a = line.nodes[0], b = line.nodes[1];
        if (a >= source.points.size() || b >= source.points.size() || a == b)
            throw std::runtime_error("The 2D mesh contains an invalid boundary line.");
        const auto key = edgeKey(a, b);
        const auto incidence = edgeIncidence.find(key);
        if (incidence == edgeIncidence.end() || incidence->second != 1)
            throw std::runtime_error("A named boundary line does not match exactly one exterior surface-mesh edge.");
        if (!boundaryAssignments.emplace(key, line.physicalTag).second)
            throw std::runtime_error("A 2D exterior edge is assigned to more than one physical curve patch.");
    }
    std::size_t exteriorEdges = 0;
    for (const auto& edge : edgeIncidence) {
        if (edge.second > 2) throw std::runtime_error("The 2D mesh contains a non-manifold edge shared by more than two cells.");
        if (edge.second == 1) ++exteriorEdges;
    }
    if (boundaryAssignments.size() != exteriorEdges)
        throw std::runtime_error("Some exterior edges are missing physical curve assignments; case generation has been stopped.");

    std::size_t maxTag = 0;
    for (const auto& entry : patchNames) maxTag = std::max(maxTag, static_cast<std::size_t>(entry.first));
    if (maxTag >= static_cast<std::size_t>(std::numeric_limits<int>::max() - 1))
        throw std::runtime_error("Physical tag range is exhausted; cannot reserve the frontAndBack group.");
    int frontAndBackTag = static_cast<int>(maxTag + 1);
    while (volumeNames.count(frontAndBackTag) != 0) {
        if (frontAndBackTag >= std::numeric_limits<int>::max() - 1)
            throw std::runtime_error("Cannot reserve a unique frontAndBack physical tag.");
        ++frontAndBackTag;
    }

    std::ostringstream msh;
    msh.imbue(std::locale::classic());
    msh << "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n";
    msh << "$PhysicalNames\n" << (volumeNames.size() + patchNames.size() + 1) << "\n";
    for (const auto& entry : patchNames) msh << "2 " << entry.first << " \"" << entry.second << "\"\n";
    msh << "2 " << frontAndBackTag << " \"frontAndBack\"\n";
    for (const auto& entry : volumeNames) msh << "3 " << entry.first << " \"" << entry.second << "\"\n";
    msh << "$EndPhysicalNames\n";

    const std::size_t pointCount = source.points.size();
    msh << "$Nodes\n" << pointCount * 2 << "\n";
    const double midPlane = 0.5 * (zMin + zMax);
    const double zBottom = midPlane - 0.5 * thickness;
    const double zTop = midPlane + 0.5 * thickness;
    for (std::size_t i = 0; i < pointCount; ++i) {
        const auto& p = source.points[i];
        msh << i + 1 << ' ' << number(p.x) << ' ' << number(p.y) << ' ' << number(zBottom) << '\n';
    }
    for (std::size_t i = 0; i < pointCount; ++i) {
        const auto& p = source.points[i];
        msh << pointCount + i + 1 << ' ' << number(p.x) << ' ' << number(p.y) << ' ' << number(zTop) << '\n';
    }
    msh << "$EndNodes\n";

    const std::size_t elementCount = cells.size() + lines.size() + 2 * cells.size();
    msh << "$Elements\n" << elementCount << "\n";
    std::size_t elementId = 1;
    const auto nodeId = [](std::size_t index) { return index + 1; };
    for (const auto& cell : cells) {
        std::vector<std::size_t> nodes = cell.nodes;
        // Ensure a positive XY orientation before making the prism/hex nodes.
        double signedArea2 = 0.0;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const auto& a = source.points[nodes[i]];
            const auto& b = source.points[nodes[(i + 1) % nodes.size()]];
            signedArea2 += a.x * b.y - b.x * a.y;
        }
        if (signedArea2 < 0.0) std::reverse(nodes.begin(), nodes.end());
        const int volumeType = cell.gmshType == 2 ? 6 : 5;
        msh << elementId++ << ' ' << volumeType << " 2 " << cell.physicalTag << ' ' << cell.physicalTag;
        for (const auto index : nodes) msh << ' ' << nodeId(index);
        for (const auto index : nodes) msh << ' ' << nodeId(index) + pointCount;
        msh << '\n';
    }
    for (const auto& line : lines) {
        msh << elementId++ << " 3 2 " << line.physicalTag << ' ' << line.physicalTag
            << ' ' << nodeId(line.nodes[0]) << ' ' << nodeId(line.nodes[1])
            << ' ' << nodeId(line.nodes[1]) + pointCount << ' ' << nodeId(line.nodes[0]) + pointCount << '\n';
    }
    for (const auto& cell : cells) {
        std::vector<std::size_t> nodes = cell.nodes;
        double signedArea2 = 0.0;
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            const auto& a = source.points[nodes[i]];
            const auto& b = source.points[nodes[(i + 1) % nodes.size()]];
            signedArea2 += a.x * b.y - b.x * a.y;
        }
        if (signedArea2 < 0.0) std::reverse(nodes.begin(), nodes.end());
        const int surfaceType = cell.gmshType;
        const std::vector<std::size_t> bottom = [&]() {
            auto reversed = nodes;
            std::reverse(reversed.begin(), reversed.end());
            return reversed;
        }();
        msh << elementId++ << ' ' << surfaceType << " 2 " << frontAndBackTag << ' ' << frontAndBackTag;
        for (const auto index : bottom) msh << ' ' << nodeId(index);
        msh << '\n';
        msh << elementId++ << ' ' << surfaceType << " 2 " << frontAndBackTag << ' ' << frontAndBackTag;
        for (const auto index : nodes) msh << ' ' << nodeId(index) + pointCount;
        msh << '\n';
    }
    msh << "$EndElements\n";

    std::error_code fsError;
    const auto absoluteOutput = std::filesystem::absolute(outputMeshFile, fsError).lexically_normal();
    if (fsError || absoluteOutput.empty() || absoluteOutput == absoluteOutput.root_path())
        throw std::runtime_error("The temporary extruded Gmsh output path is invalid.");
    std::filesystem::create_directories(absoluteOutput.parent_path(), fsError);
    if (fsError) throw std::runtime_error("Cannot create the temporary 2D extrusion directory: " + fsError.message());
    {
        std::ofstream output(absoluteOutput, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot create the extruded Gmsh mesh: " + absoluteOutput.string());
        const auto text = msh.str();
        output.write(text.data(), static_cast<std::streamsize>(text.size()));
        output.flush();
        if (!output) throw std::runtime_error("Failed while writing the extruded Gmsh mesh.");
    }

    auto parsed = mesh::readGmsh(absoluteOutput);
    if (parsed.mesh.topological_dimension != 3 || parsed.mesh.cell_count != source.cell_count)
        throw std::runtime_error("The generated one-layer extrusion did not parse back as the expected 3D prism/hex mesh.");
    auto extrudedModel = physics::makeDefaultEngineeringModelConfiguration(parsed.mesh);
    extrudedModel.materialName = engineeringModel.materialName;
    for (auto& zone : extrudedModel.cellZones) zone.materialName = extrudedModel.materialName;
    extrudedModel.density = engineeringModel.density;
    extrudedModel.dynamicViscosity = engineeringModel.dynamicViscosity;
    extrudedModel.turbulenceModel = engineeringModel.turbulenceModel;
    extrudedModel.initialVelocity = engineeringModel.initialVelocity;
    extrudedModel.initialKinematicPressure = engineeringModel.initialKinematicPressure;
    extrudedModel.pressureReferenceCell = engineeringModel.pressureReferenceCell;
    extrudedModel.pressureReferenceValue = engineeringModel.pressureReferenceValue;
    extrudedModel.turbulenceIntensity = engineeringModel.turbulenceIntensity;
    extrudedModel.turbulenceLengthScale = engineeringModel.turbulenceLengthScale;
    for (auto& extrudedPatch : extrudedModel.boundaryConditions) {
        const auto original = std::find_if(engineeringModel.boundaryConditions.begin(), engineeringModel.boundaryConditions.end(),
            [&](const auto& candidate) { return candidate.name == extrudedPatch.name && candidate.physicalTag == extrudedPatch.physicalTag; });
        if (original != engineeringModel.boundaryConditions.end()) {
            const auto faceCount = extrudedPatch.faceCount;
            extrudedPatch = *original;
            extrudedPatch.faceCount = faceCount;
        } else if (extrudedPatch.name == "frontAndBack") {
            extrudedPatch.type = physics::BoundaryConditionType::ZeroGradient;
            extrudedPatch.velocity = {{0.0, 0.0, 0.0}};
            extrudedPatch.meshPatchType = "empty";
            extrudedPatch.velocityCondition = "empty";
            extrudedPatch.pressureCondition = "empty";
        } else {
            throw std::runtime_error("The generated 3D extrusion contains an unexpected boundary patch: " + extrudedPatch.name);
        }
    }
    const auto extrudedIssues = physics::validateEngineeringModelConfiguration(parsed.mesh, extrudedModel, true);
    if (!extrudedIssues.empty())
        throw std::runtime_error("The generated 2D extrusion engineering model is invalid: " + extrudedIssues.front());

    TwoDExtrusionResult result;
    result.meshFile = absoluteOutput;
    result.extrudedMesh = std::move(parsed.mesh);
    result.extrudedEngineeringModel = std::move(extrudedModel);
    result.extrusionThickness = thickness;
    return result;
}

} // namespace cfdworkbench::openfoam
