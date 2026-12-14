#include "mesh/gmsh_meshing.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace cfdworkbench::mesh {
namespace {

std::string gmshQuotedPath(const std::filesystem::path& path)
{
    std::string value = path.lexically_normal().generic_u8string();
    if (value.empty()) throw std::invalid_argument("Gmsh input path is empty.");
    if (value.find('\n') != std::string::npos || value.find('\r') != std::string::npos ||
        value.find('\0') != std::string::npos) {
        throw std::invalid_argument("Gmsh input path contains a newline or null character.");
    }
    std::string escaped;
    escaped.reserve(value.size() + 8);
    for (const char ch : value) {
        if (ch == '\\' || ch == '"') escaped.push_back('\\');
        escaped.push_back(ch);
    }
    return escaped;
}

std::string number(double value)
{
    std::ostringstream stream;
    stream << std::setprecision(17) << value;
    return stream.str();
}

bool hasExtension(const std::filesystem::path& file, std::initializer_list<const char*> extensions)
{
    std::string extension = file.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return std::any_of(extensions.begin(), extensions.end(), [&](const char* candidate) {
        return extension == candidate;
    });
}

void requireThreeDimensional(const GmshMeshingOptions& options, const char* operation)
{
    if (options.dimension != GmshMeshDimension::Volume3D) {
        throw std::invalid_argument(std::string(operation) + " currently supports 3D volume meshing only. Use a prepared .geo script for 2D surface meshing.");
    }
}

} // namespace

void validateGmshMeshingOptions(const GmshMeshingOptions& options)
{
    const auto finiteNonNegative = [](double value) { return std::isfinite(value) && value >= 0.0; };
    if (!finiteNonNegative(options.minimum_element_size) || !finiteNonNegative(options.maximum_element_size))
        throw std::invalid_argument("Minimum and maximum element sizes must be finite and non-negative.");
    if (options.minimum_element_size > 0.0 && options.maximum_element_size > 0.0 &&
        options.minimum_element_size > options.maximum_element_size)
        throw std::invalid_argument("Minimum element size cannot exceed maximum element size.");
    if (!std::isfinite(options.global_size_factor) || options.global_size_factor <= 0.0)
        throw std::invalid_argument("Global mesh size factor must be finite and greater than zero.");
    if (!finiteNonNegative(options.elements_per_2pi_curvature))
        throw std::invalid_argument("Curvature refinement must be zero (disabled) or a finite positive value.");
    if (options.element_order != 1 && options.element_order != 2)
        throw std::invalid_argument("Only first- and second-order Gmsh elements are supported by this workflow.");
    switch (options.algorithm_3d) {
    case GmshAlgorithm3D::Delaunay:
    case GmshAlgorithm3D::Frontal:
    case GmshAlgorithm3D::Hxt: break;
    default: throw std::invalid_argument("Unsupported 3D meshing algorithm.");
    }
    if (options.dimension != GmshMeshDimension::Surface2D && options.dimension != GmshMeshDimension::Volume3D)
        throw std::invalid_argument("Unsupported mesh dimension.");
    if (options.dimension == GmshMeshDimension::Surface2D && options.inlet_outlet_axis != GmshEndAxis::None)
        throw std::invalid_argument("Inlet/outlet axis classification is only available for 3D solid geometry.");
}

std::vector<std::string> buildGmshArguments(
    const std::filesystem::path& input,
    const std::filesystem::path& output,
    const GmshMeshingOptions& options)
{
    validateGmshMeshingOptions(options);
    if (input.empty() || output.empty()) throw std::invalid_argument("Gmsh input and output paths are required.");
    if (std::filesystem::absolute(input).lexically_normal() == std::filesystem::absolute(output).lexically_normal())
        throw std::invalid_argument("Gmsh output must not overwrite its input file.");
    if (!hasExtension(output, {".msh"}))
        throw std::invalid_argument("Gmsh output must use the .msh extension.");

    std::vector<std::string> args;
    args.emplace_back(options.dimension == GmshMeshDimension::Volume3D ? "-3" : "-2");
    args.insert(args.end(), {"-format", "msh41", "-setnumber", "Mesh.Binary", "0",
                             "-clscale", number(options.global_size_factor)});
    if (options.dimension == GmshMeshDimension::Volume3D) {
        args.insert(args.end(), {"-setnumber", "Mesh.Algorithm3D", std::to_string(static_cast<int>(options.algorithm_3d))});
    }
    args.insert(args.end(), {"-order", std::to_string(options.element_order)});
    if (options.minimum_element_size > 0.0) {
        args.insert(args.end(), {"-clmin", number(options.minimum_element_size)});
    }
    if (options.maximum_element_size > 0.0) {
        args.insert(args.end(), {"-clmax", number(options.maximum_element_size)});
    }
    if (options.elements_per_2pi_curvature > 0.0) {
        args.insert(args.end(), {"-clcurv", number(options.elements_per_2pi_curvature)});
    }
    if (options.optimize) args.emplace_back("-optimize");
    args.insert(args.end(), {"-o", output.u8string(), input.u8string()});
    return args;
}

std::string buildCadMeshingScript(const std::filesystem::path& cadFile,
                                  const GmshMeshingOptions& options)
{
    validateGmshMeshingOptions(options);
    requireThreeDimensional(options, "CAD solid meshing");
    if (!hasExtension(cadFile, {".step", ".stp", ".iges", ".igs", ".brep", ".brp"}))
        throw std::invalid_argument("CAD solid meshing accepts STEP, IGES or BREP input. Use the dedicated STL workflow for faceted surfaces.");

    std::ostringstream script;
    script << "// Generated by CFD Workbench. Edit a copy if manual Gmsh changes are needed.\n"
           << "SetFactory(\"OpenCASCADE\");\n"
           << "imported() = ShapeFromFile(\"" << gmshQuotedPath(cadFile) << "\");\n"
           << "volumes() = Volume{:};\n"
           << "surfaces() = Surface{:};\n"
           << "If (#volumes() == 0)\n"
           << "  Error(\"No closed 3D solid volume was imported. Check CAD sewing/repair and solid topology.\");\n"
           << "EndIf\n"
           << "Physical Volume(\"fluid\") = {volumes()};\n";

    if (options.inlet_outlet_axis == GmshEndAxis::None) {
        script << "Physical Surface(\"walls\") = {surfaces()};\n";
    } else {
        const int axis = options.inlet_outlet_axis == GmshEndAxis::X ? 0 :
                         options.inlet_outlet_axis == GmshEndAxis::Y ? 1 : 2;
        script << "bbox() = BoundingBox Volume{volumes()};\n"
               << "eps = 1e-7 * (bbox(3)-bbox(0) + bbox(4)-bbox(1) + bbox(5)-bbox(2) + 1);\n"
               << "inlet() = Surface In BoundingBox {";
        for (int i = 0; i < 3; ++i) {
            script << "bbox(" << i << ")-eps, ";
        }
        for (int i = 0; i < 3; ++i) {
            if (i == axis) script << "bbox(" << i << ")+eps";
            else script << "bbox(" << i + 3 << ")+eps";
            if (i != 2) script << ", ";
        }
        script << "};\n"
               << "outlet() = Surface In BoundingBox {";
        for (int i = 0; i < 3; ++i) {
            if (i == axis) script << "bbox(" << i + 3 << ")-eps";
            else script << "bbox(" << i << ")-eps";
            script << ", ";
        }
        for (int i = 0; i < 3; ++i) {
            script << "bbox(" << i + 3 << ")+eps";
            if (i != 2) script << ", ";
        }
        script << "};\n"
               << "walls() = surfaces();\n"
               << "walls() -= inlet();\n"
               << "walls() -= outlet();\n"
               << "If (#inlet() == 0 || #outlet() == 0)\n"
               << "  Error(\"Could not identify inlet and outlet surfaces with the selected bounding-box axis.\");\n"
               << "EndIf\n"
               << "Physical Surface(\"inlet\") = {inlet()};\n"
               << "Physical Surface(\"outlet\") = {outlet()};\n"
               << "If (#walls() > 0)\n"
               << "  Physical Surface(\"walls\") = {walls()};\n"
               << "EndIf\n";
    }
    return script.str();
}

std::string buildStlMeshingScript(const std::filesystem::path& stlFile,
                                  const GmshMeshingOptions& options)
{
    validateGmshMeshingOptions(options);
    requireThreeDimensional(options, "STL surface reconstruction");
    if (!hasExtension(stlFile, {".stl"}))
        throw std::invalid_argument("STL surface reconstruction requires an .stl file.");
    if (options.inlet_outlet_axis != GmshEndAxis::None)
        throw std::invalid_argument("Automatic inlet/outlet classification is not yet supported for faceted STL surfaces. Define physical groups in a prepared .geo script.");

    std::ostringstream script;
    script << "// Generated by CFD Workbench. STL must form a closed, consistently oriented surface.\n"
           << "Merge \"" << gmshQuotedPath(stlFile) << "\";\n"
           << "ClassifySurfaces{40*Pi/180, 1, 1, 180*Pi/180};\n"
           << "CreateGeometry;\n"
           << "surfaces() = Surface{:};\n"
           << "surfaceLoop = newsl;\n"
           << "Surface Loop(surfaceLoop) = {surfaces()};\n"
           << "fluidVolume = newv;\n"
           << "Volume(fluidVolume) = {surfaceLoop};\n"
           << "Physical Surface(\"walls\") = {surfaces()};\n"
           << "Physical Volume(\"fluid\") = {fluidVolume};\n";
    return script.str();
}

void validateGeneratedMesh(const MeshLoadResult& result, const GmshMeshingOptions& options)
{
    validateGmshMeshingOptions(options);
    const int expectedDimension = static_cast<int>(options.dimension);
    if (result.mesh.topological_dimension != expectedDimension) {
        throw std::runtime_error("Gmsh produced a " + std::to_string(result.mesh.topological_dimension) +
            "D mesh, but the requested dimension was " + std::to_string(expectedDimension) + "D. Existing output was not replaced.");
    }
    if (result.mesh.points.empty() || result.mesh.elements.empty() || result.mesh.cell_count == 0) {
        throw std::runtime_error("Gmsh output contains no top-dimensional cells. Existing output was not replaced.");
    }
    if (result.statistics.invalid_connectivity > 0) {
        throw std::runtime_error("Gmsh output contains invalid point connectivity. Existing output was not replaced.");
    }
    if (result.statistics.degenerate_faces > 0) {
        throw std::runtime_error("Gmsh output contains zero/near-zero area faces. Repair the geometry or change meshing controls before using this mesh.");
    }
    if (expectedDimension == 3 && result.statistics.degenerate_cells > 0) {
        throw std::runtime_error("Gmsh output contains " + std::to_string(result.statistics.degenerate_cells) +
            " zero/near-zero volume cells. Repair the geometry or change meshing controls before using this mesh.");
    }
    if (result.statistics.non_manifold_faces > 0) {
        throw std::runtime_error("Gmsh output contains non-manifold volume faces shared by more than two cells.");
    }
    if (expectedDimension == 3 && result.statistics.physical_volume_groups == 0) {
        throw std::runtime_error("Gmsh output contains no physical 3D fluid region. Define a named Physical Volume group such as fluid in the .geo script.");
    }
    if (expectedDimension == 3 && result.statistics.unassigned_volume_cells > 0) {
        throw std::runtime_error("Gmsh output contains volume cells outside all named physical volume groups. Assign every solver region to a physical volume.");
    }
    if (expectedDimension == 3 && result.statistics.boundary_patches == 0) {
        throw std::runtime_error("Gmsh output contains no physical boundary groups. Define inlet/outlet/wall physical surfaces in the generated or supplied .geo script.");
    }
    if (expectedDimension == 3 && result.statistics.ambiguous_boundary_faces > 0) {
        throw std::runtime_error("Gmsh output contains exterior faces assigned to multiple physical surface groups. OpenFOAM requires one boundary patch per face; make the physical surface groups disjoint.");
    }
    if (expectedDimension == 3 && result.statistics.unassigned_boundary_faces > 0) {
        throw std::runtime_error("Gmsh output contains " + std::to_string(result.statistics.unassigned_boundary_faces) +
            " external faces without a physical boundary group. Assign every exterior surface to a named physical group.");
    }
}

void commitGeneratedMeshFile(const std::filesystem::path& temporaryFile,
                             const std::filesystem::path& outputFile)
{
    if (temporaryFile.empty() || outputFile.empty()) throw std::invalid_argument("Temporary and output mesh paths are required.");
    if (!std::filesystem::is_regular_file(temporaryFile)) throw std::runtime_error("Generated temporary mesh file does not exist.");
    if (std::filesystem::file_size(temporaryFile) == 0) throw std::runtime_error("Generated temporary mesh file is empty.");
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(outputFile)))
        throw std::runtime_error("Refusing to replace a symbolic-link mesh output path.");
    if (std::filesystem::exists(outputFile) && !std::filesystem::is_regular_file(outputFile))
        throw std::runtime_error("Existing mesh output path is not a regular file.");
    const auto temp = std::filesystem::absolute(temporaryFile).lexically_normal();
    const auto output = std::filesystem::absolute(outputFile).lexically_normal();
    if (temp == output) throw std::invalid_argument("Temporary and final mesh paths must differ.");
    std::error_code error;
    std::filesystem::create_directories(output.parent_path(), error);
    if (error) throw std::runtime_error("Cannot create mesh output directory: " + error.message());

    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto backup = output.parent_path() /
        (output.filename().string() + "." + std::to_string(nonce) + ".cfdw-backup");
    const bool hadOutput = std::filesystem::exists(output);
    if (hadOutput) {
        std::filesystem::rename(output, backup, error);
        if (error) throw std::runtime_error("Cannot preserve existing mesh before replacement: " + error.message());
    }
    std::filesystem::rename(temp, output, error);
    if (error) {
        const auto replaceError = error.message();
        if (hadOutput) {
            std::error_code restoreError;
            std::filesystem::rename(backup, output, restoreError);
            if (restoreError) throw std::runtime_error("Mesh replacement failed (" + replaceError +
                ") and the previous mesh could not be restored (" + restoreError.message() + "). Backup retained at " + backup.string());
        }
        throw std::runtime_error("Could not commit generated mesh: " + replaceError);
    }
    if (hadOutput) std::filesystem::remove(backup, error);
}

} // namespace cfdworkbench::mesh
