#include "backends/openfoam/vof_case_generator.h"
#include "backends/openfoam/physics_configuration.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <map>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <regex>
#include <set>
#include <sstream>
#include <system_error>

namespace cfdworkbench::openfoam {
namespace {

constexpr const char* vofMarkerName = ".cfdworkbench-vof-generated";

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << std::defaultfloat << value;
    return out.str();
}

std::string vectorText(const std::array<double, 3>& value)
{
    return "(" + number(value[0]) + " " + number(value[1]) + " " + number(value[2]) + ")";
}

std::string foamHeader(const std::string& location, const std::string& object,
                       const std::string& fieldClass = "dictionary")
{
    std::ostringstream out;
    out << "/*--------------------------------*- C++ -*----------------------------------*\\\n"
        << "  =========                 |\n"
        << "  \\      /  F ield         | OpenFOAM: The Open Source CFD Toolbox\n"
        << "   \\    /   O peration     | Version:  14\n"
        << "    \\  /    A nd           | Website:  https://openfoam.org\n"
        << "     \\/     M anipulation  |\n"
        << "\\*---------------------------------------------------------------------------*/\n"
        << "FoamFile\n{\n    format      ascii;\n    class       " << fieldClass << ";\n"
        << "    location    \"" << location << "\";\n    object      " << object << ";\n}\n\n";
    return out.str();
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void writeText(const std::filesystem::path& path, const std::string& content)
{
    if (std::filesystem::is_symlink(path))
        throw VofCaseGenerationError("Refusing to replace a symbolic-link case file: " + path.string());
    std::filesystem::create_directories(path.parent_path());
    const auto temporary = path.string() + ".tmp." + std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count());
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw VofCaseGenerationError("Cannot write staged VOF dictionary: " + path.string());
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out) {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw VofCaseGenerationError("Failed writing staged VOF dictionary: " + path.string());
        }
    }
    std::error_code ec;
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(temporary, path, ec);
    }
    if (ec) {
        std::filesystem::remove(temporary, ec);
        throw VofCaseGenerationError("Cannot commit VOF dictionary: " + path.string());
    }
}

bool replaceOnce(std::string& source, const std::string& before, const std::string& after)
{
    const auto at = source.find(before);
    if (at == std::string::npos) return false;
    if (source.find(before, at + before.size()) != std::string::npos) return false;
    source.replace(at, before.size(), after);
    return true;
}

bool balanced(const std::string& text)
{
    std::vector<char> stack;
    bool line = false, block = false, single = false, quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const char n = i + 1 < text.size() ? text[i + 1] : '\0';
        if (line) { if (c == '\n') line = false; continue; }
        if (block) { if (c == '*' && n == '/') { block = false; ++i; } continue; }
        if (!single && !quoted && c == '/' && n == '/') { line = true; ++i; continue; }
        if (!single && !quoted && c == '/' && n == '*') { block = true; ++i; continue; }
        if (c == '\\' && (single || quoted)) { ++i; continue; }
        if (c == '\'' && !quoted) { single = !single; continue; }
        if (c == '"' && !single) { quoted = !quoted; continue; }
        if (single || quoted) continue;
        if (c == '{' || c == '(' || c == '[') stack.push_back(c);
        else if (c == '}' || c == ')' || c == ']') {
            if (stack.empty()) return false;
            const char o = stack.back(); stack.pop_back();
            if ((c == '}' && o != '{') || (c == ')' && o != '(') || (c == ']' && o != '[')) return false;
        }
    }
    return stack.empty() && !single && !quoted && !block;
}

std::string markerText(bool complete, bool nativePolyMeshSource)
{
    // The physics marker records mesh origin for validation/conversion UI,
    // while the rest of the VOF case contract is independent of that origin.
    return "format=1\napplication=CFDWorkbench\nphysicsModel=VOF\n"
           "template=importedMesh3DVOF\nmeshSource="
           + std::string(nativePolyMeshSource ? "OpenFOAMPolyMesh\n" : "Gmsh\n")
           + "openfoamDistribution=Foundation\nopenfoamVersion=14\n"
           "solver=incompressibleVoF\ngenerationState=" + std::string(complete ? "complete\n" : "staging\n");
}

const physics::VofPatchBoundaryCondition* alphaPatch(
    const physics::MultiphaseModelConfiguration& setup, const std::string& name)
{
    const auto it = std::find_if(setup.alphaBoundaryConditions.begin(), setup.alphaBoundaryConditions.end(),
        [&](const auto& item) { return item.patchName == name; });
    return it == setup.alphaBoundaryConditions.end() ? nullptr : &*it;
}

physics::VofAlphaPatchRole inferredAlphaRole(
    const physics::BoundaryConditionConfiguration& patch,
    const physics::VofPatchBoundaryCondition* overrideCondition)
{
    if (overrideCondition != nullptr && overrideCondition->role != physics::VofAlphaPatchRole::Automatic)
        return overrideCondition->role;

    // Infer only topology/engineering semantics. Never infer a phase-specific
    // inlet role from a patch name such as "inlet" or "waterInlet".
    if (patch.meshPatchType == "empty") return physics::VofAlphaPatchRole::Empty;
    if (patch.meshPatchType == "symmetryPlane" || patch.meshPatchType == "symmetry"
        || patch.type == physics::BoundaryConditionType::Symmetry)
        return physics::VofAlphaPatchRole::Symmetry;
    if (patch.meshPatchType == "wedge") return physics::VofAlphaPatchRole::Wedge;
    if (patch.meshPatchType == "cyclic") return physics::VofAlphaPatchRole::Cyclic;
    if (patch.meshPatchType == "wall") return physics::VofAlphaPatchRole::Wall;
    return physics::VofAlphaPatchRole::Generic;
}

std::string alphaCondition(const physics::BoundaryConditionConfiguration& patch,
                           const physics::VofPatchBoundaryCondition* overrideCondition)
{
    if (overrideCondition != nullptr && overrideCondition->type != physics::VofAlphaBoundaryType::Automatic) {
        if (overrideCondition->type == physics::VofAlphaBoundaryType::Symmetry) {
            return patch.meshPatchType == "symmetry" ? "symmetry" : "symmetryPlane";
        }
        if (overrideCondition->type == physics::VofAlphaBoundaryType::PlaneProfile) return "fixedValue";
        return physics::vofAlphaBoundaryName(overrideCondition->type);
    }

    switch (inferredAlphaRole(patch, overrideCondition)) {
    case physics::VofAlphaPatchRole::WaterInlet:
    case physics::VofAlphaPatchRole::AirInlet:
        return "fixedValue";
    case physics::VofAlphaPatchRole::MixedInlet:
        return "fixedValue"; // rendered as a mesh-derived nonuniform profile below
    case physics::VofAlphaPatchRole::Outlet:
        return "variableHeightFlowRate";
    case physics::VofAlphaPatchRole::Atmosphere:
        return "inletOutlet";
    case physics::VofAlphaPatchRole::Wall:
        return "zeroGradient";
    case physics::VofAlphaPatchRole::Symmetry:
        return patch.meshPatchType == "symmetry" ? "symmetry" : "symmetryPlane";
    case physics::VofAlphaPatchRole::Wedge:
        return "wedge";
    case physics::VofAlphaPatchRole::Empty:
        return "empty";
    case physics::VofAlphaPatchRole::Cyclic:
        return "cyclic";
    case physics::VofAlphaPatchRole::Automatic:
    case physics::VofAlphaPatchRole::Generic:
        break;
    }

    // Generic/legacy Automatic behaviour remains driven by Engineering Model
    // field settings and the actual polyPatch type.
    if (patch.meshPatchType == "empty") return "empty";
    if (patch.meshPatchType == "symmetryPlane") return "symmetryPlane";
    if (patch.meshPatchType == "symmetry") return "symmetry";
    if (patch.meshPatchType == "wedge") return "wedge";
    if (patch.meshPatchType == "cyclic") return "cyclic";
    if (patch.type == physics::BoundaryConditionType::VelocityInlet
        || patch.velocityCondition == "fixedValue") return "fixedValue";
    if (patch.type == physics::BoundaryConditionType::PressureOutlet
        || patch.velocityCondition == "pressureInletOutletVelocity") return "inletOutlet";
    return "zeroGradient";
}

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

Vec3 subtract(const Vec3& a, const Vec3& b) { return {a.x-b.x, a.y-b.y, a.z-b.z}; }
Vec3 cross(const Vec3& a, const Vec3& b)
{
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
double dot(const Vec3& a, const Vec3& b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
Vec3 asVec3(const mesh::Point3D& p) { return {p.x, p.y, p.z}; }

std::array<double, 3> effectivePlanePoint(const physics::MultiphaseModelConfiguration& setup)
{
    return setup.initialFieldMode == physics::VofInitialFieldMode::HorizontalLevel
        ? std::array<double, 3>{{0.0, 0.0, setup.freeSurfaceLevel}} : setup.planePoint;
}

std::array<double, 3> effectivePlaneNormal(const physics::MultiphaseModelConfiguration& setup)
{
    std::array<double, 3> normal = setup.initialFieldMode == physics::VofInitialFieldMode::HorizontalLevel
        ? std::array<double, 3>{{0.0, 0.0, 1.0}} : setup.planeNormal;
    const double magnitude = std::sqrt(normal[0]*normal[0] + normal[1]*normal[1] + normal[2]*normal[2]);
    for (double& component : normal) component /= magnitude;
    if (!setup.waterOnNegativePlaneSide)
        for (double& component : normal) component = -component;
    return normal;
}

double polygonArea(const std::vector<Vec3>& polygon)
{
    if (polygon.size() < 3) return 0.0;
    // Triangulate around the first vertex so large global coordinate offsets
    // do not cause cancellation in the polygon-area accumulation.
    const Vec3 origin = polygon.front();
    Vec3 areaVector{};
    for (std::size_t i = 1; i + 1 < polygon.size(); ++i) {
        const auto term = cross(subtract(polygon[i], origin), subtract(polygon[i + 1], origin));
        areaVector.x += term.x; areaVector.y += term.y; areaVector.z += term.z;
    }
    return 0.5*std::sqrt(dot(areaVector, areaVector));
}

double polygonWaterAreaFraction(const std::vector<Vec3>& polygon, const Vec3& planePoint, const Vec3& planeNormal)
{
    const double fullArea = polygonArea(polygon);
    if (fullArea <= 1.0e-30) return 0.0;
    std::vector<Vec3> clipped;
    clipped.reserve(polygon.size() + 2);
    constexpr double tolerance = 1.0e-12;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vec3& a = polygon[i];
        const Vec3& b = polygon[(i+1) % polygon.size()];
        const double da = dot(subtract(a, planePoint), planeNormal);
        const double db = dot(subtract(b, planePoint), planeNormal);
        const bool aInside = da <= tolerance;
        const bool bInside = db <= tolerance;
        if (aInside) clipped.push_back(a);
        if (aInside != bInside) {
            const double denominator = da - db;
            if (std::abs(denominator) > 1.0e-30) {
                const double t = std::clamp(da/denominator, 0.0, 1.0);
                clipped.push_back({a.x + t*(b.x-a.x), a.y + t*(b.y-a.y), a.z + t*(b.z-a.z)});
            }
        }
    }
    return std::clamp(polygonArea(clipped)/fullArea, 0.0, 1.0);
}

std::vector<double> planeProfileForPatch(const mesh::MeshData& meshData,
                                         const mesh::BoundaryPatch& patch,
                                         const physics::MultiphaseModelConfiguration& setup)
{
    if (setup.initialFieldMode != physics::VofInitialFieldMode::HorizontalLevel
        && setup.initialFieldMode != physics::VofInitialFieldMode::Plane)
        throw VofCaseGenerationError("A mixed-height alpha inlet requires horizontal-level or arbitrary-plane initialisation.");
    std::vector<std::size_t> patchFaceIndices;
    if (meshData.format == mesh::MeshFormat::OpenFoamPolyMesh) {
        if (patch.start_face > meshData.faces.size()
            || patch.face_count > meshData.faces.size() - patch.start_face)
            throw VofCaseGenerationError("The selected mesh has an invalid face range for alpha mixed inlet '" + patch.name + "'.");
        patchFaceIndices.reserve(patch.face_count);
        for (std::size_t faceIndex = patch.start_face; faceIndex < patch.start_face + patch.face_count; ++faceIndex)
            patchFaceIndices.push_back(faceIndex);
    } else {
        // Gmsh physical groups are retained as tags rather than contiguous
        // polyMesh face ranges. Reconstructed faces carry patch_indices.
        const auto patchIt = std::find_if(meshData.boundary_patches.begin(), meshData.boundary_patches.end(),
            [&](const auto& candidate) { return candidate.name == patch.name; });
        if (patchIt == meshData.boundary_patches.end())
            throw VofCaseGenerationError("The selected Gmsh mesh has no physical boundary group for mixed inlet '" + patch.name + "'.");
        const auto patchIndex = static_cast<int>(std::distance(meshData.boundary_patches.begin(), patchIt));
        for (std::size_t faceIndex = 0; faceIndex < meshData.faces.size(); ++faceIndex) {
            const auto& face = meshData.faces[faceIndex];
            if (face.patch_index == patchIndex
                || std::find(face.patch_indices.begin(), face.patch_indices.end(), patchIndex) != face.patch_indices.end())
                patchFaceIndices.push_back(faceIndex);
        }
    }
    if (patchFaceIndices.empty())
        throw VofCaseGenerationError("The selected mesh has no reconstructed boundary faces for alpha mixed inlet '" + patch.name + "'.");

    const auto pointArray = effectivePlanePoint(setup);
    const auto normalArray = effectivePlaneNormal(setup);
    const Vec3 planePoint{pointArray[0], pointArray[1], pointArray[2]};
    const Vec3 planeNormal{normalArray[0], normalArray[1], normalArray[2]};
    std::vector<double> values;
    values.reserve(patchFaceIndices.size());
    for (const std::size_t faceIndex : patchFaceIndices) {
        const auto& face = meshData.faces[faceIndex];
        std::vector<Vec3> polygon;
        polygon.reserve(face.point_indices.size());
        for (const auto pointIndex : face.point_indices) {
            if (pointIndex >= meshData.points.size())
                throw VofCaseGenerationError("The selected mesh contains an invalid point index on alpha mixed inlet '" + patch.name + "'.");
            polygon.push_back(asVec3(meshData.points[pointIndex]));
        }
        const double waterFraction = polygonWaterAreaFraction(polygon, planePoint, planeNormal);
        values.push_back(waterFraction*setup.initialAlpha + (1.0-waterFraction)*setup.backgroundAlpha);
    }
    return values;
}

std::string renderAlpha(const VofCaseConfiguration& c, const mesh::MeshData* meshData = nullptr)
{
    const auto& setup = c.multiphase;
    const auto& phase = setup.phases.front();
    std::ostringstream out;
    out << foamHeader("0", "alpha." + phase.name, "volScalarField")
        << "dimensions      [];\n";
    if (setup.initialFieldMode == physics::VofInitialFieldMode::Uniform) {
        out << "internalField   uniform " << number(setup.initialAlpha) << ";\n\n";
    } else if (setup.initialFieldMode == physics::VofInitialFieldMode::Box) {
        out << "internalField\n{\n"
            << "    type            zonal;\n"
            << "    defaultValue    " << number(setup.backgroundAlpha) << ";\n"
            << "    zones\n    {\n"
            << "        cfdwInitialRegion\n        {\n"
            << "            type            box;\n"
            << "            box             " << vectorText(setup.boxMinimum) << " " << vectorText(setup.boxMaximum) << ";\n"
            << "            value           " << number(setup.boxAlpha) << ";\n"
            << "        }\n    }\n}\n\n";
    } else {
        const auto point = effectivePlanePoint(setup);
        const auto normal = effectivePlaneNormal(setup);
        out << "internalField\n{\n"
            << "    type            surfaces;\n"
            << "    defaultValue    " << number(setup.backgroundAlpha) << ";\n"
            << "    surfaces\n    {\n"
            << "        cfdwWaterRegion\n        {\n"
            << "            type            plane;\n"
            << "            point           " << vectorText(point) << ";\n"
            << "            normal          " << vectorText(normal) << ";\n"
            << "            value           " << number(setup.initialAlpha) << ";\n"
            << "        }\n    }\n}\n\n";
    }
    out << "boundaryField\n{\n";
    for (const auto& patch : c.baseCase.engineeringModel.boundaryConditions) {
        const auto* overrideCondition = alphaPatch(setup, patch.name);
        const bool roleDriven = overrideCondition == nullptr
            || overrideCondition->type == physics::VofAlphaBoundaryType::Automatic;
        const auto role = roleDriven ? inferredAlphaRole(patch, overrideCondition)
            : (overrideCondition->type == physics::VofAlphaBoundaryType::PlaneProfile
                ? physics::VofAlphaPatchRole::MixedInlet : physics::VofAlphaPatchRole::Generic);
        const std::string condition = alphaCondition(patch, overrideCondition);
        const double value = overrideCondition ? overrideCondition->value : setup.initialAlpha;
        const double inlet = overrideCondition ? overrideCondition->inletValue : setup.backgroundAlpha;
        const double lowerBound = overrideCondition ? overrideCondition->lowerBound : 0.0;
        const double upperBound = overrideCondition ? overrideCondition->upperBound : 1.0;
        out << "    " << patch.name << "\n    {\n        type            " << condition << ";\n";
        if (condition == "fixedValue") {
            if ((roleDriven && role == physics::VofAlphaPatchRole::MixedInlet)
                || (overrideCondition != nullptr && overrideCondition->type == physics::VofAlphaBoundaryType::PlaneProfile)) {
                if (meshData == nullptr)
                    throw VofCaseGenerationError("Mesh data is required to initialise mixed-height alpha inlet '" + patch.name + "'.");
                const auto boundary = std::find_if(meshData->boundary_patches.begin(), meshData->boundary_patches.end(),
                    [&](const auto& candidate) { return candidate.name == patch.name; });
                if (boundary == meshData->boundary_patches.end())
                    throw VofCaseGenerationError("Mixed-height alpha inlet '" + patch.name + "' is not present in the selected mesh.");
                const auto faceValues = planeProfileForPatch(*meshData, *boundary, setup);
                out << "        value           nonuniform List<scalar>\n        " << faceValues.size() << "\n        (\n";
                for (const double faceValue : faceValues) out << "            " << number(faceValue) << "\n";
                out << "        );\n";
            } else {
                double fixedValue = value;
                if (roleDriven && role == physics::VofAlphaPatchRole::WaterInlet) fixedValue = 1.0;
                else if (roleDriven && role == physics::VofAlphaPatchRole::AirInlet) fixedValue = 0.0;
                out << "        value           uniform " << number(fixedValue) << ";\n";
            }
        } else if (condition == "inletOutlet") {
            double reverseFlowValue = inlet;
            if (role == physics::VofAlphaPatchRole::Atmosphere) reverseFlowValue = 0.0;
            out << "        inletValue      uniform " << number(reverseFlowValue) << ";\n"
                << "        value           uniform " << number(value) << ";\n";
        } else if (condition == "variableHeightFlowRate") {
            out << "        lowerBound      " << number(lowerBound) << ";\n"
                << "        upperBound      " << number(upperBound) << ";\n"
                << "        value           uniform " << number(value) << ";\n";
        } else if (condition != "symmetryPlane" && condition != "symmetry" && condition != "wedge"
                   && condition != "empty" && condition != "cyclic") {
            out << "        value           uniform " << number(value) << ";\n";
        }
        out << "    }\n";
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

double vofMixtureDensity(const physics::MultiphaseModelConfiguration& setup, double alpha)
{
    if (setup.phases.size() < 2) return 1.0;
    return alpha*setup.phases[0].density + (1.0 - alpha)*setup.phases[1].density;
}

std::string renderPrgh(const ThreeDCaseConfiguration& c, const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("0", "p_rgh", "volScalarField")
        << "dimensions      [1 -1 -2 0 0 0 0];\n"
        << "internalField   uniform " << number(setup.vofInitialPressure) << ";\n\n"
        << "boundaryField\n{\n";
    for (const auto& patch : c.engineeringModel.boundaryConditions) {
        const auto meshType = patch.meshPatchType;
        std::string condition = patch.pressureCondition;
        if (meshType == "empty") condition = "empty";
        else if (meshType == "symmetryPlane" || patch.type == physics::BoundaryConditionType::Symmetry
                 || condition == "symmetry") condition = "symmetryPlane";
        else if (meshType == "wedge") condition = "wedge";
        else if (condition == "totalPressure") condition = "prghTotalPressure";
        else if (condition.empty()) {
            // Match the 3D single-phase boundary-role defaults, but emit
            // p_rgh-compatible pressure values in Pa.
            switch (patch.type) {
            case physics::BoundaryConditionType::PressureOutlet: condition = "fixedValue"; break;
            case physics::BoundaryConditionType::NoSlipWall:
            case physics::BoundaryConditionType::SlipWall: condition = "fixedFluxPressure"; break;
            case physics::BoundaryConditionType::VelocityInlet:
            case physics::BoundaryConditionType::ZeroGradient: condition = "zeroGradient"; break;
            case physics::BoundaryConditionType::Symmetry: condition = "symmetryPlane"; break;
            case physics::BoundaryConditionType::Unassigned:
                condition = meshType == "wall" ? "fixedFluxPressure" : "zeroGradient";
                break;
            }
        }

        // Engineering Model pressure entries are retained as kinematic values
        // for backward compatibility. Convert them to dynamic pressure using
        // the phase fraction written on this alpha boundary.
        const auto* alphaOverride = alphaPatch(setup, patch.name);
        const double valueAlpha = alphaOverride != nullptr ? alphaOverride->value : setup.initialAlpha;
        const double inletAlpha = alphaOverride != nullptr ? alphaOverride->inletValue : setup.initialAlpha;
        const double valueDensity = vofMixtureDensity(setup, valueAlpha);
        const double inletDensity = vofMixtureDensity(setup, inletAlpha);

        out << "    " << patch.name << "\n    {\n        type            " << condition << ";\n";
        if (condition == "fixedFluxPressure") {
            out << "        value           uniform "
                << number(c.engineeringModel.initialKinematicPressure*valueDensity) << ";\n";
        } else if (condition == "fixedValue") {
            out << "        value           uniform " << number(patch.kinematicPressure*valueDensity) << ";\n";
        } else if (condition == "prghTotalPressure") {
            out << "        p0              uniform " << number(patch.kinematicPressure*valueDensity) << ";\n";
        } else if (condition == "prghPressure") {
            out << "        p               uniform " << number(patch.kinematicPressure*valueDensity) << ";\n";
        } else if (condition == "inletOutlet") {
            out << "        inletValue      uniform " << number(patch.kinematicPressure*inletDensity) << ";\n"
                << "        value           uniform " << number(patch.kinematicPressure*valueDensity) << ";\n";
        } else if (condition != "symmetryPlane" && condition != "wedge" && condition != "empty" && condition != "zeroGradient") {
            throw VofCaseGenerationError("Unsupported Foundation 14 p_rgh boundary condition '" + condition + "' on patch '" + patch.name + "'.");
        }
        out << "    }\n";
    }
    out << "}\n\n// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhaseProperties(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    out << foamHeader("constant", "phaseProperties")
        << "phases          (" << setup.phases[0].name << " " << setup.phases[1].name << ");\n\n"
        << "sigma           " << number(setup.surfaceTension) << ";\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderPhysicalProperties(const physics::PhaseMaterialProperties& phase)
{
    const double nu = phase.dynamicViscosity / phase.density;
    std::ostringstream out;
    out << foamHeader("constant", "physicalProperties." + phase.name)
        << "viscosityModel  constant;\n\n"
        << "nu              " << number(nu) << ";\n"
        << "rho             " << number(phase.density) << ";\n\n"
        << "// Dynamic viscosity supplied by CFD Workbench: " << number(phase.dynamicViscosity) << " Pa.s\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderGravity(const std::array<double, 3>& gravity)
{
    std::ostringstream out;
    out << foamHeader("constant", "g", "uniformDimensionedVectorField")
        << "dimensions      [0 1 -2 0 0 0 0];\n"
        << "value           " << vectorText(gravity) << ";\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSchemes(const ThreeDCaseConfiguration& c, const physics::MultiphaseModelConfiguration& setup)
{
    const std::string momentumScheme = c.convectionScheme.empty()
        ? "Gauss linearUpwind grad(U)" : c.convectionScheme;
    const std::string ddt = c.ddtScheme.empty() ? "Euler" : c.ddtScheme;
    const std::string gradient = c.gradientScheme.empty() ? "Gauss linear" : c.gradientScheme;
    const std::string laplacian = c.laplacianScheme.empty() ? "Gauss linear uncorrected" : c.laplacianScheme;
    const std::string interpolation = c.interpolationScheme.empty() ? "linear" : c.interpolationScheme;
    const std::string snGrad = c.surfaceNormalGradientScheme.empty() ? "uncorrected" : c.surfaceNormalGradientScheme;
    const std::string wallDistance = c.wallDistanceMethod.empty() ? "meshWave" : c.wallDistanceMethod;
    std::ostringstream out;
    out << foamHeader("system", "fvSchemes")
        << "ddtSchemes\n{\n    default         " << ddt << ";\n}\n\n"
        << "d2dt2Schemes\n{\n    default         Euler;\n}\n\n"
        << "gradSchemes\n{\n    default         " << gradient << ";\n}\n\n"
        << "divSchemes\n{\n"
        << "    default         none;\n"
        << "    div(phi,alpha)  Gauss interfaceCompression vanLeer " << number(setup.interfaceCompressionCoefficient) << ";\n"
        << "    div(rhoPhi,U)   " << momentumScheme << ";\n";
    const auto turbulence = c.engineeringModel.turbulenceModel;
    const auto scalarScheme = c.turbulenceConvectionScheme.empty()
        ? "Gauss limitedLinear 1" : c.turbulenceConvectionScheme;
    if (isTwoEquationRasModel(turbulence) || isLESKEqnModel(turbulence)) {
        out << "    div(phi,k)      " << scalarScheme << ";\n";
        if (isKEpsilonFamily(turbulence)) out << "    div(phi,epsilon) " << scalarScheme << ";\n";
        else if (isKOmegaFamily(turbulence)) out << "    div(phi,omega)  " << scalarScheme << ";\n";
    } else if (isSpalartAllmaras(turbulence)) {
        out << "    div(phi,nuTilda) " << scalarScheme << ";\n";
    }
    out << "    div(((rho*nuEff)*dev2(T(grad(U))))) Gauss linear;\n"
        << "}\n\n"
        << "laplacianSchemes\n{\n    default         " << laplacian << ";\n}\n\n"
        << "interpolationSchemes\n{\n    default         " << interpolation << ";\n}\n\n"
        << "snGradSchemes\n{\n    default         " << snGrad << ";\n}\n\n"
        << "wallDist\n{\n    method          " << wallDistance << ";\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

std::string renderFvSolution(const VofCaseConfiguration& c)
{
    const auto& s = c.multiphase;
    const auto& b = c.baseCase;
    const auto& model = b.engineeringModel;
    const auto alphaName = "alpha." + s.phases.front().name;
    std::string transported = "U";
    if (isKEpsilonFamily(model.turbulenceModel)) transported = "U|k|epsilon";
    else if (isKOmegaFamily(model.turbulenceModel)) transported = "U|k|omega";
    else if (isSpalartAllmaras(model.turbulenceModel)) transported = "U|nuTilda";
    else if (isLESKEqnModel(model.turbulenceModel)) transported = "U|k";

    std::ostringstream out;
    out << foamHeader("system", "fvSolution")
        << "solvers\n{\n"
        << "    \"" << alphaName << ".*\"\n    {\n"
        << "        nCorrectors     " << s.alphaCorrectors << ";\n"
        << "        nSubCycles      " << s.alphaSubCycles << ";\n"
        << "        MULESCorr       " << (s.mulesCorrection ? "yes" : "no") << ";\n"
        << "        alphaApplyPrevCorr " << (s.alphaApplyPrevCorr ? "yes" : "no") << ";\n"
        << "        MULES\n        {\n"
        << "            nIter           " << s.mulesIterations << ";\n"
        << "            tol             " << number(s.mulesTolerance) << ";\n"
        << "            globalBounds    " << (s.mulesGlobalBounds ? "yes" : "no") << ";\n"
        << "            extremaCoeff    " << number(s.mulesExtremaCoeff) << ";\n"
        << "            boundaryExtremaCoeff " << number(s.mulesBoundaryExtremaCoeff) << ";\n"
        << "            smoothingCoeff  " << number(s.mulesSmoothingCoeff) << ";\n        }\n"
        << "        solver          " << s.vofAlphaSolver << ";\n"
        << ((s.vofAlphaSolver == "smoothSolver" || s.vofAlphaSolver == "GAMG")
            ? "        smoother        " + s.vofAlphaSmoother + ";\n" : "")
        << "        tolerance       " << number(s.vofAlphaTolerance) << ";\n"
        << "        relTol          " << number(s.vofAlphaRelTol) << ";\n    }\n\n"
        << "    \"pcorr.*\"\n    {\n        solver          PCG;\n        preconditioner  DIC;\n"
        << "        tolerance       1e-5;\n        relTol          0;\n    }\n\n"
        << "    p_rgh\n    {\n        solver          " << b.pSolver << ";\n";
    if (b.pSolver == "GAMG") out << "        smoother        " << b.pSmoother << ";\n";
    out << "        tolerance       " << number(b.pTolerance) << ";\n"
        << "        relTol          " << number(b.pRelTol) << ";\n    }\n\n"
        << "    p_rghFinal\n    {\n        $p_rgh;\n        relTol          0;\n    }\n\n"
        << "    U\n    {\n        solver          " << b.uSolver << ";\n";
    if (b.uSolver == "smoothSolver") out << "        smoother        " << b.uSmoother << ";\n";
    out << "        tolerance       " << number(b.uTolerance) << ";\n"
        << "        relTol          " << number(b.uRelTol) << ";\n    }\n";

    if (transported != "U") {
        out << "\n    \"(" << transported.substr(2) << ").*\"\n    {\n"
            << "        solver          " << b.uSolver << ";\n";
        if (b.uSolver == "smoothSolver") out << "        smoother        " << b.uSmoother << ";\n";
        out << "        tolerance       " << number(b.uTolerance) << ";\n"
            << "        relTol          " << number(b.uRelTol) << ";\n    }\n";
    }
    // OpenFOAM Foundation 14 performs dedicated final-iteration solves for
    // transported fields. This pattern covers omegaFinal (and the equivalent
    // k/epsilon/nuTilda final fields) while reusing the configured U solver.
    out << "\n    \"(" << transported << ")Final\"\n    {\n"
        << "        $U;\n"
        << "        tolerance       " << number(b.uFinalTolerance) << ";\n"
        << "        relTol          " << number(b.uFinalRelTol) << ";\n    }\n";
    out << "\n}\n\nPIMPLE\n{\n"
        << "    momentumPredictor no;\n"
        << "    nOuterCorrectors  " << std::max(1U, b.nOuterCorrectors) << ";\n"
        << "    nCorrectors      " << std::max(1U, b.nCorrectors) << ";\n"
        << "    nNonOrthogonalCorrectors " << b.nNonOrthogonalCorrectors << ";\n"
        << "    pRefCell         " << model.pressureReferenceCell << ";\n"
        << "    pRefValue        " << number(model.pressureReferenceValue) << ";\n"
        << "}\n\nrelaxationFactors\n{\n    equations\n    {\n        \".*\" 1;\n    }\n}\n\n"
        << "// ************************************************************************* //\n";
    return out.str();
}

void preserveUnownedEntries(const std::filesystem::path& oldCase,
                            const std::filesystem::path& newCase)
{
    if (!std::filesystem::is_directory(oldCase)) return;
    std::error_code ec;
    for (std::filesystem::recursive_directory_iterator it(oldCase, ec), end; it != end && !ec; it.increment(ec)) {
        if (it->is_symlink(ec)) continue;
        const auto relative = std::filesystem::relative(it->path(), oldCase, ec);
        if (ec) break;
        const auto destination = newCase / relative;
        if (it->is_directory(ec)) {
            if (!std::filesystem::exists(destination, ec)) std::filesystem::create_directories(destination, ec);
        } else if (it->is_regular_file(ec) && !std::filesystem::exists(destination, ec)) {
            std::filesystem::create_directories(destination.parent_path(), ec);
            std::filesystem::copy_file(it->path(), destination, std::filesystem::copy_options::none, ec);
        }
        if (ec) throw VofCaseGenerationError("Unable to preserve a user case entry: " + ec.message());
    }
    if (ec) throw VofCaseGenerationError("Unable to inspect the previous VOF case: " + ec.message());
}

bool validCaseWord(const std::string& value)
{
    static const std::regex pattern("^[A-Za-z0-9_-]{1,64}$");
    return std::regex_match(value, pattern);
}


std::string propertyValue(const std::string& source, const std::string& key)
{
    const std::regex pattern("(?:^|\\n)" + key + "=([^\\r\\n]*)");
    std::smatch match;
    return std::regex_search(source, match, pattern) ? match[1].str() : std::string{};
}

std::string regexEscape(const std::string& value)
{
    std::string result;
    for (const char c : value) {
        if (std::string("\\.^$|()[]{}*+?-").find(c) != std::string::npos) result.push_back('\\');
        result.push_back(c);
    }
    return result;
}

struct DictionaryBlockRange {
    std::size_t start = std::string::npos;
    std::size_t open = std::string::npos;
    std::size_t close = std::string::npos;
};

std::size_t matchingBrace(const std::string& source, std::size_t open, std::size_t limit)
{
    int depth = 0;
    bool lineComment = false, blockComment = false, quoted = false;
    for (std::size_t i = open; i < limit; ++i) {
        const char c = source[i];
        const char next = i + 1 < limit ? source[i + 1] : '\0';
        if (lineComment) { if (c == '\n') lineComment = false; continue; }
        if (blockComment) { if (c == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (quoted) { if (c == '"' && (i == 0 || source[i - 1] != '\\')) quoted = false; continue; }
        if (c == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (c == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (c == '"') { quoted = true; continue; }
        if (c == '{') ++depth;
        else if (c == '}' && --depth == 0) return i;
    }
    return std::string::npos;
}

bool findDictionaryBlock(const std::string& source, const std::string& name,
                         std::size_t begin, std::size_t end, DictionaryBlockRange& result)
{
    if (begin >= source.size() || begin >= end) return false;
    end = std::min(end, source.size());
    const std::string section = source.substr(begin, end - begin);
    const std::regex pattern("(^|\\n)[\\t ]*" + regexEscape(name) + "[\\t \\r\\n]*\\{");
    std::smatch match;
    if (!std::regex_search(section, match, pattern)) return false;
    const std::size_t matchedStart = begin + static_cast<std::size_t>(match.position(0));
    const std::size_t open = begin + static_cast<std::size_t>(match.position(0) + match.length(0) - 1);
    const std::size_t close = matchingBrace(source, open, end);
    if (close == std::string::npos) return false;
    result = {matchedStart, open, close};
    return true;
}

void setDictionaryLine(std::string& source, const std::string& parent,
                       const std::string& key, const std::string& value)
{
    DictionaryBlockRange parentRange;
    std::size_t begin = 0, end = source.size();
    if (!parent.empty()) {
        if (!findDictionaryBlock(source, parent, 0, source.size(), parentRange))
            throw VofCaseGenerationError("Cannot find OpenFOAM dictionary block '" + parent + "' while updating VOF settings.");
        begin = parentRange.open + 1;
        end = parentRange.close;
    }
    std::size_t lineStart = begin;
    while (lineStart < end) {
        const std::size_t lineEnd = source.find('\n', lineStart);
        const std::size_t boundedEnd = lineEnd == std::string::npos || lineEnd > end ? end : lineEnd;
        const std::string line = source.substr(lineStart, boundedEnd - lineStart);
        const auto first = line.find_first_not_of(" \t\r");
        if (first != std::string::npos && line.compare(first, key.size(), key) == 0
            && (first + key.size() == line.size() || std::isspace(static_cast<unsigned char>(line[first + key.size()])))) {
            const auto semicolon = line.find(';', first + key.size());
            if (semicolon == std::string::npos)
                throw VofCaseGenerationError("Malformed OpenFOAM entry '" + key + "' in " + parent + ".");
            const std::string replacement = line.substr(0, first + key.size()) + " " + value + line.substr(semicolon);
            source.replace(lineStart, line.size(), replacement);
            return;
        }
        if (lineEnd == std::string::npos || lineEnd >= end) break;
        lineStart = lineEnd + 1;
    }
    const std::string entry = "\n    " + key + " " + value + ";\n";
    if (parent.empty()) {
        const auto footer = source.rfind("// ************************************************************************* //");
        source.insert(footer == std::string::npos ? source.size() : footer, entry);
    } else {
        source.insert(parentRange.close, entry);
    }
}

void replaceOrInsertDictionaryBlock(std::string& source, const std::string& parent,
                                    const std::string& child, const std::string& replacement)
{
    DictionaryBlockRange parentRange;
    if (!findDictionaryBlock(source, parent, 0, source.size(), parentRange))
        throw VofCaseGenerationError("Cannot find OpenFOAM dictionary block '" + parent + "' while updating VOF settings.");
    DictionaryBlockRange childRange;
    if (findDictionaryBlock(source, child, parentRange.open + 1, parentRange.close, childRange)) {
        source.replace(childRange.start, childRange.close - childRange.start + 1, replacement);
    } else {
        source.insert(parentRange.open + 1, "\n" + replacement + "\n");
    }
}

std::string renderAlphaSolverBlock(const physics::MultiphaseModelConfiguration& setup)
{
    std::ostringstream out;
    const std::string alphaName = "alpha." + setup.phases.front().name + ".*";
    out << "    \"" << alphaName << "\"\n    {\n"
        << "        nCorrectors     " << setup.alphaCorrectors << ";\n"
        << "        nSubCycles      " << setup.alphaSubCycles << ";\n"
        << "        MULESCorr       " << (setup.mulesCorrection ? "yes" : "no") << ";\n"
        << "        alphaApplyPrevCorr " << (setup.alphaApplyPrevCorr ? "yes" : "no") << ";\n"
        << "        MULES\n        {\n"
        << "            nIter           " << setup.mulesIterations << ";\n"
        << "            tol             " << number(setup.mulesTolerance) << ";\n"
        << "            globalBounds    " << (setup.mulesGlobalBounds ? "yes" : "no") << ";\n"
        << "            extremaCoeff    " << number(setup.mulesExtremaCoeff) << ";\n"
        << "            boundaryExtremaCoeff " << number(setup.mulesBoundaryExtremaCoeff) << ";\n"
        << "            smoothingCoeff  " << number(setup.mulesSmoothingCoeff) << ";\n        }\n"
        << "        solver          " << setup.vofAlphaSolver << ";\n";
    if (setup.vofAlphaSolver == "smoothSolver" || setup.vofAlphaSolver == "GAMG")
        out << "        smoother        " << setup.vofAlphaSmoother << ";\n";
    out << "        tolerance       " << number(setup.vofAlphaTolerance) << ";\n"
        << "        relTol          " << number(setup.vofAlphaRelTol) << ";\n    }";
    return out.str();
}

bool setUniformInternalField(std::string& field, const std::string& value)
{
    const std::regex pattern(R"((^|\n)([ \t]*internalField[ \t]+uniform[ \t]+)[^;]+;)");
    std::smatch match;
    if (!std::regex_search(field, match, pattern)) return false;
    const std::string replacement = match[1].str() + match[2].str() + value + ";";
    field.replace(static_cast<std::size_t>(match.position(0)), static_cast<std::size_t>(match.length(0)), replacement);
    return true;
}

void setMetadataProperty(std::string& metadata, const std::string& key, const std::string& value)
{
    const std::regex pattern("(^|\\n)" + regexEscape(key) + "=[^\\r\\n]*");
    std::smatch match;
    if (std::regex_search(metadata, match, pattern)) {
        const std::string replacement = match[1].str() + key + "=" + value;
        metadata.replace(static_cast<std::size_t>(match.position(0)), static_cast<std::size_t>(match.length(0)), replacement);
    } else {
        if (!metadata.empty() && metadata.back() != '\n') metadata.push_back('\n');
        metadata += key + "=" + value + "\n";
    }
}

} // namespace

std::vector<std::string> VofCaseGenerator::validateConfiguration(
    const mesh::MeshData& meshData, const VofCaseConfiguration& c)
{
    std::vector<std::string> errors;
    const auto modelIssues = physics::validateMultiphaseModelConfiguration(c.multiphase);
    errors.insert(errors.end(), modelIssues.begin(), modelIssues.end());
    if (c.multiphase.model != physics::PhysicsModelKind::VOF)
        errors.emplace_back("The selected physics model is not VOF.");
    if (isEulerianOnlyTurbulenceModel(c.baseCase.engineeringModel.turbulenceModel))
        errors.emplace_back("The selected turbulence model is registered only for multiphaseEuler; incompressibleVoF uses the mixture incompressible momentum-transport model table.");
    if (c.baseCase.timeMode != CaseTimeMode::Transient)
        errors.emplace_back("Foundation 14 incompressibleVoF case generation requires transient time controls in this milestone.");
    if (!validCaseWord(c.baseCase.caseName)) errors.emplace_back("The VOF case name must contain only letters, digits, underscore or hyphen.");
    const auto baseIssues = ThreeDCaseGenerator::validateConfiguration(meshData, c.baseCase);
    errors.insert(errors.end(), baseIssues.begin(), baseIssues.end());
    if (meshData.topological_dimension != 3)
        errors.emplace_back("This VOF generator currently requires a 3D imported mesh (including an explicitly extruded 2D mesh).");
    std::set<std::string> patchNames;
    for (const auto& patch : c.baseCase.engineeringModel.boundaryConditions) patchNames.insert(patch.name);
    std::set<std::string> alphaNames;
    for (const auto& patch : c.multiphase.alphaBoundaryConditions) {
        if (!alphaNames.insert(patch.patchName).second)
            errors.emplace_back("VOF alpha boundary configuration contains a duplicate patch name.");
        if (patchNames.count(patch.patchName) == 0) {
            errors.emplace_back("VOF alpha boundary configuration references an unknown mesh patch: " + patch.patchName);
            continue;
        }
        const auto meshPatch = std::find_if(meshData.boundary_patches.begin(), meshData.boundary_patches.end(),
            [&](const auto& candidate) { return candidate.name == patch.patchName; });
        if (meshPatch == meshData.boundary_patches.end()) continue;
        const auto role = patch.role;
        const auto requestedConstraint = patch.type == physics::VofAlphaBoundaryType::Automatic ? role
            : patch.type == physics::VofAlphaBoundaryType::Empty ? physics::VofAlphaPatchRole::Empty
            : patch.type == physics::VofAlphaBoundaryType::Wedge ? physics::VofAlphaPatchRole::Wedge
            : patch.type == physics::VofAlphaBoundaryType::Cyclic ? physics::VofAlphaPatchRole::Cyclic
            : patch.type == physics::VofAlphaBoundaryType::Symmetry ? physics::VofAlphaPatchRole::Symmetry
            : physics::VofAlphaPatchRole::Generic;
        if (requestedConstraint == physics::VofAlphaPatchRole::Empty && meshPatch->type != "empty")
            errors.emplace_back("VOF alpha patch '" + patch.patchName + "' is configured as empty but its mesh polyPatch type is '" + meshPatch->type + "'.");
        if (requestedConstraint == physics::VofAlphaPatchRole::Wedge && meshPatch->type != "wedge")
            errors.emplace_back("VOF alpha patch '" + patch.patchName + "' is configured as wedge but its mesh polyPatch type is '" + meshPatch->type + "'.");
        if (requestedConstraint == physics::VofAlphaPatchRole::Cyclic && meshPatch->type != "cyclic")
            errors.emplace_back("VOF alpha patch '" + patch.patchName + "' is configured as cyclic but its mesh polyPatch type is '" + meshPatch->type + "'.");
        if (requestedConstraint == physics::VofAlphaPatchRole::Symmetry
            && meshPatch->type != "symmetry" && meshPatch->type != "symmetryPlane")
            errors.emplace_back("VOF alpha patch '" + patch.patchName + "' is configured as symmetry but its mesh polyPatch type is '" + meshPatch->type + "'.");
    }
    return errors;
}

VofCaseGenerationResult VofCaseGenerator::generate(
    const mesh::MeshData& meshData, const VofCaseConfiguration& configuration) const
{
    const auto issues = validateConfiguration(meshData, configuration);
    if (!issues.empty()) {
        std::ostringstream message;
        message << "VOF case configuration is invalid:";
        for (const auto& issue : issues) message << "\n - " << issue;
        throw VofCaseGenerationError(message.str());
    }

    const auto target = std::filesystem::absolute(configuration.baseCase.targetDirectory).lexically_normal();
    if (target.empty() || target == target.root_path() || target.filename().empty())
        throw VofCaseGenerationError("The VOF target must be a safe case directory.");
    std::filesystem::create_directories(target.parent_path());
    if (std::filesystem::is_symlink(target))
        throw VofCaseGenerationError("Refusing to generate through a symbolic-link VOF target.");

    const bool targetExists = std::filesystem::exists(target);
    if (targetExists && !std::filesystem::is_directory(target))
        throw VofCaseGenerationError("The VOF target exists but is not a directory.");
    if (targetExists) {
        const auto marker = target / vofMarkerName;
        if (std::filesystem::exists(marker)) {
            const auto contents = readText(marker);
            if (std::filesystem::is_symlink(marker) || !std::filesystem::is_regular_file(marker)
                || contents.find("template=importedMesh3DVOF\n") == std::string::npos
                || contents.find("generationState=complete\n") == std::string::npos) {
                throw VofCaseGenerationError("The existing target is not a complete CFD Workbench VOF case. It was not modified.");
            }
        } else if (!std::filesystem::is_empty(target)) {
            throw VofCaseGenerationError("The VOF target is non-empty and is not a recognised Workbench VOF case. Existing files were not modified.");
        }
    }

    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto stage = std::filesystem::path(target.string() + ".cfdw-vof-stage-" + std::to_string(stamp));
    const auto backup = std::filesystem::path(target.string() + ".cfdw-vof-backup-" + std::to_string(stamp));
    auto baseConfig = configuration.baseCase;
    baseConfig.targetDirectory = stage;
    baseConfig.timeMode = CaseTimeMode::Transient;
    const auto baseResult = ThreeDCaseGenerator{}.generate(meshData, baseConfig);
    try {
        // The base generator is reused for shared mesh/transport scaffolding,
        // but the committed VOF case deliberately removes the single-phase
        // p/physicalProperties files. Do not report those removed files as
        // deliverables in the VOF generation summary.
        std::vector<std::filesystem::path> written;
        written.reserve(baseResult.filesWritten.size() + 10);
        for (const auto& relative : baseResult.filesWritten) {
            const auto generic = relative.generic_string();
            if (generic == "0/p" || generic == "constant/physicalProperties") continue;
            written.push_back(relative);
        }
        std::string control = readText(stage / "system/controlDict");
        if (!replaceOnce(control, "solver          incompressibleFluid;", "solver          incompressibleVoF;"))
            throw VofCaseGenerationError("The base case did not contain the expected Foundation 14 solver selector.");
        const std::string alphaCo = "\nmaxAlphaCo      " + number(configuration.multiphase.maxAlphaCo) + ";\n";
        const auto footer = control.rfind("// ************************************************************************* //");
        const std::string diagnosticsInclude =
            "\nfunctions\n{\n    #include \"cfdworkbenchVofDiagnostics\"\n}\n";
        if (footer == std::string::npos) control += alphaCo + diagnosticsInclude;
        else control.insert(footer, alphaCo + diagnosticsInclude + "\n");
        writeText(stage / "system/controlDict", control);
        const std::string alphaField = "alpha." + configuration.multiphase.phases.front().name;
        std::ostringstream diagnostics;
        diagnostics << foamHeader("system", "cfdworkbenchVofDiagnostics")
            << "alphaVolume\n{\n"
            << "    type            volFieldValue;\n"
            << "    libs            (\"libfieldFunctionObjects.so\");\n"
            << "    log             yes;\n"
            << "    writeControl    writeTime;\n"
            << "    writeInterval   1;\n"
            << "    writeFields     no;\n"
            << "    cellZone        all;\n"
            << "    operation       volIntegrate;\n"
            << "    fields          (" << alphaField << ");\n"
            << "}\n\n// ************************************************************************* //\n";
        writeText(stage / "system/cfdworkbenchVofDiagnostics", diagnostics.str());
        writeText(stage / "system/fvSchemes", renderFvSchemes(baseConfig, configuration.multiphase));
        writeText(stage / "system/fvSolution", renderFvSolution(configuration));
        writeText(stage / ("0/alpha." + configuration.multiphase.phases.front().name), renderAlpha(configuration, &meshData));
        writeText(stage / "0/p_rgh", renderPrgh(baseConfig, configuration.multiphase));
        std::error_code ec;
        std::filesystem::remove(stage / "0/p", ec);
        std::filesystem::remove(stage / "constant/physicalProperties", ec);
        writeText(stage / "constant/phaseProperties", renderPhaseProperties(configuration.multiphase));
        writeText(stage / ("constant/physicalProperties." + configuration.multiphase.phases[0].name),
                  renderPhysicalProperties(configuration.multiphase.phases[0]));
        writeText(stage / ("constant/physicalProperties." + configuration.multiphase.phases[1].name),
                  renderPhysicalProperties(configuration.multiphase.phases[1]));
        writeText(stage / "constant/g", renderGravity(configuration.multiphase.gravity));
        writeText(stage / "system/cfdw-engineering-model.cfg",
                  physics::serializeEngineeringModelConfiguration(configuration.baseCase.engineeringModel));
        std::string vofMetadata =
            "schema=2\nphysics_model=vof\nsolver=incompressibleVoF\nphase_count=2\nphase1="
            + configuration.multiphase.phases[0].name + "\nphase2="
            + configuration.multiphase.phases[1].name + "\nalpha_field=alpha."
            + configuration.multiphase.phases[0].name + "\ninitial_mode="
            + (configuration.multiphase.initialFieldMode == physics::VofInitialFieldMode::Box ? "box\n" :
               configuration.multiphase.initialFieldMode == physics::VofInitialFieldMode::HorizontalLevel ? "horizontalLevel\n" :
               configuration.multiphase.initialFieldMode == physics::VofInitialFieldMode::Plane ? "plane\n" : "uniform\n");
        setMetadataProperty(vofMetadata, "initial_alpha", number(configuration.multiphase.initialAlpha));
        setMetadataProperty(vofMetadata, "background_alpha", number(configuration.multiphase.backgroundAlpha));
        setMetadataProperty(vofMetadata, "free_surface_level", number(configuration.multiphase.freeSurfaceLevel));
        setMetadataProperty(vofMetadata, "plane_point", vectorText(configuration.multiphase.planePoint));
        setMetadataProperty(vofMetadata, "plane_normal", vectorText(configuration.multiphase.planeNormal));
        setMetadataProperty(vofMetadata, "water_side",
            configuration.multiphase.waterOnNegativePlaneSide ? "negative" : "positive");
        writeText(stage / "system/cfdw-vof.properties", vofMetadata);
        std::filesystem::remove(stage / ".cfdworkbench-generated", ec);
        writeText(stage / vofMarkerName, markerText(true,
            meshData.format == mesh::MeshFormat::OpenFoamPolyMesh));
        preserveUnownedEntries(targetExists ? target : std::filesystem::path{}, stage);
        // The shared 3D scaffold is single-phase by design. A previous VOF
        // generation (or an earlier candidate) may contain its p and
        // physicalProperties files; do not let preservation reintroduce them
        // into the active VOF case. The complete previous case is retained in
        // the timestamped backup before commit.
        for (const auto& obsolete : {stage / "0/p", stage / "constant/physicalProperties"}) {
            ec.clear();
            std::filesystem::remove(obsolete, ec);
            if (ec) throw VofCaseGenerationError("Unable to remove an incompatible single-phase field from the staged VOF case: " + obsolete.string() + ": " + ec.message());
        }

        const auto stagedIssues = validateGeneratedCase(stage);
        if (!stagedIssues.empty()) {
            std::ostringstream message;
            message << "Staged VOF case failed structural validation:";
            for (const auto& issue : stagedIssues) message << "\n - " << issue;
            throw VofCaseGenerationError(message.str());
        }

        bool backedUp = false;
        if (targetExists) {
            std::filesystem::rename(target, backup, ec);
            if (ec) throw VofCaseGenerationError("Cannot preserve the previous VOF case: " + ec.message());
            backedUp = true;
        }
        std::filesystem::rename(stage, target, ec);
        if (ec) {
            if (backedUp) { std::error_code restore; std::filesystem::rename(backup, target, restore); }
            throw VofCaseGenerationError("Cannot commit the generated VOF case: " + ec.message());
        }
        const auto committedIssues = validateGeneratedCase(target);
        if (!committedIssues.empty()) {
            std::filesystem::remove_all(target, ec);
            if (backedUp) { std::error_code restore; std::filesystem::rename(backup, target, restore); }
            std::ostringstream message;
            message << "Committed VOF case failed final structural validation:";
            for (const auto& issue : committedIssues) message << "\n - " << issue;
            throw VofCaseGenerationError(message.str());
        }
        written.emplace_back(vofMarkerName);
        written.emplace_back("0/alpha." + configuration.multiphase.phases.front().name);
        written.emplace_back("0/p_rgh");
        written.emplace_back("constant/phaseProperties");
        written.emplace_back("constant/physicalProperties." + configuration.multiphase.phases[0].name);
        written.emplace_back("constant/physicalProperties." + configuration.multiphase.phases[1].name);
        written.emplace_back("constant/g");
        written.emplace_back("system/cfdw-vof.properties");
        written.emplace_back("system/cfdworkbenchVofDiagnostics");
        written.emplace_back("system/cfdw-engineering-model.cfg");
        return {target, backedUp ? backup : std::filesystem::path{}, std::move(written)};
    } catch (...) {
        std::error_code ignored;
        std::filesystem::remove_all(stage, ignored);
        throw;
    }
}

VofCaseUpdateResult VofCaseGenerator::updateExistingCase(
    const std::filesystem::path& caseDirectory,
    const physics::MultiphaseModelConfiguration& configuration)
{
    const auto issues = physics::validateMultiphaseModelConfiguration(configuration);
    if (!issues.empty() || configuration.model != physics::PhysicsModelKind::VOF) {
        std::ostringstream message;
        message << "Cannot update an existing VOF case from the selected physics configuration:";
        if (configuration.model != physics::PhysicsModelKind::VOF)
            message << "\n - The selected physics model is not VOF.";
        for (const auto& issue : issues) message << "\n - " << issue;
        throw VofCaseGenerationError(message.str());
    }

    std::error_code ec;
    const auto root = std::filesystem::absolute(caseDirectory, ec).lexically_normal();
    if (ec || root.empty() || root == root.root_path() || !std::filesystem::is_directory(root)
        || std::filesystem::is_symlink(root))
        throw VofCaseGenerationError("The selected VOF case directory is missing or unsafe.");
    const auto marker = readText(root / vofMarkerName);
    if (marker.find("template=importedMesh3DVOF\n") == std::string::npos
        || marker.find("generationState=complete\n") == std::string::npos)
        throw VofCaseGenerationError("The selected directory is not a complete CFD Workbench VOF case. It was not modified.");

    const auto engineeringModelPath = root / "system/cfdw-engineering-model.cfg";
    const auto engineeringModelText = readText(engineeringModelPath);
    if (engineeringModelText.empty() || std::filesystem::is_symlink(engineeringModelPath))
        throw VofCaseGenerationError("The VOF case is missing its saved engineering-model patch definitions. Regeneration is not attempted; native files were not changed.");

    VofCaseConfiguration renderConfiguration;
    try {
        renderConfiguration.baseCase.engineeringModel =
            physics::deserializeEngineeringModelConfiguration(engineeringModelText);
    } catch (const std::exception& error) {
        throw VofCaseGenerationError(std::string("Cannot read the VOF case patch configuration: ") + error.what());
    }
    renderConfiguration.multiphase = configuration;

    std::set<std::string> savedEngineeringPatches;
    for (const auto& patch : renderConfiguration.baseCase.engineeringModel.boundaryConditions)
        savedEngineeringPatches.insert(patch.name);
    for (const auto& patch : configuration.alphaBoundaryConditions) {
        if (savedEngineeringPatches.count(patch.patchName) == 0) {
            throw VofCaseGenerationError(
                "Cannot update VOF alpha boundary settings: patch '" + patch.patchName
                + "' is not present in the case's saved Engineering Model. No files were modified.");
        }
    }

    mesh::MeshData nativeMesh;
    const mesh::MeshData* alphaMesh = nullptr;
    const bool needsMixedInlet = std::any_of(configuration.alphaBoundaryConditions.begin(),
        configuration.alphaBoundaryConditions.end(), [](const auto& boundary) {
            return boundary.role == physics::VofAlphaPatchRole::MixedInlet
                || boundary.type == physics::VofAlphaBoundaryType::PlaneProfile;
        });
    try {
        const auto nativePolyMesh = root / "constant/polyMesh";
        if (std::filesystem::is_directory(nativePolyMesh)) {
            nativeMesh = mesh::readOpenFoamPolyMesh(nativePolyMesh).mesh;
        } else {
            // Before gmshToFoam/snappyHexMesh has produced a native polyMesh,
            // use the immutable source MSH retained in the case scaffold.
            const auto sourceMesh = root / "constant/geometry/source.msh";
            if (!std::filesystem::is_regular_file(sourceMesh))
                throw VofCaseGenerationError("The case contains neither constant/polyMesh nor the retained source.msh geometry.");
            nativeMesh = mesh::readGmsh(sourceMesh).mesh;
        }
        alphaMesh = &nativeMesh;
    } catch (const std::exception& error) {
        if (needsMixedInlet)
            throw VofCaseGenerationError(std::string("Cannot build mixed-height alpha inlet profile from the saved case mesh: ") + error.what());
    }

    const auto vofMetadataPath = root / "system/cfdw-vof.properties";
    const auto oldMetadata = readText(vofMetadataPath);
    const std::string oldPhase1 = propertyValue(oldMetadata, "phase1");
    const std::string oldPhase2 = propertyValue(oldMetadata, "phase2");
    const std::string oldAlphaField = propertyValue(oldMetadata, "alpha_field");
    const std::string newAlphaField = "alpha." + configuration.phases.front().name;

    std::map<std::filesystem::path, std::string> updates;
    updates[std::filesystem::path("0") / newAlphaField] = renderAlpha(renderConfiguration, alphaMesh);

    auto pressure = readText(root / "0/p_rgh");
    if (pressure.empty())
        throw VofCaseGenerationError("The VOF case is missing 0/p_rgh. No files were modified.");
    if (setUniformInternalField(pressure, number(configuration.vofInitialPressure)))
        updates["0/p_rgh"] = std::move(pressure);

    auto control = readText(root / "system/controlDict");
    auto schemes = readText(root / "system/fvSchemes");
    auto solution = readText(root / "system/fvSolution");
    auto diagnostics = readText(root / "system/cfdworkbenchVofDiagnostics");
    if (control.empty() || schemes.empty() || solution.empty() || diagnostics.empty())
        throw VofCaseGenerationError("The VOF case is missing controlDict, fvSchemes, fvSolution or VOF diagnostics. No files were modified.");
    setDictionaryLine(control, {}, "maxAlphaCo", number(configuration.maxAlphaCo));
    setDictionaryLine(schemes, "divSchemes", "div(phi,alpha)",
        "Gauss interfaceCompression vanLeer " + number(configuration.interfaceCompressionCoefficient));
    replaceOrInsertDictionaryBlock(solution, "solvers", "\"" + newAlphaField + ".*\"",
                                    renderAlphaSolverBlock(configuration));
    if (!oldAlphaField.empty() && oldAlphaField != newAlphaField) {
        std::size_t position = 0;
        while ((position = diagnostics.find(oldAlphaField, position)) != std::string::npos) {
            diagnostics.replace(position, oldAlphaField.size(), newAlphaField);
            position += newAlphaField.size();
        }
    }
    updates["system/controlDict"] = std::move(control);
    updates["system/fvSchemes"] = std::move(schemes);
    updates["system/fvSolution"] = std::move(solution);
    updates["system/cfdworkbenchVofDiagnostics"] = std::move(diagnostics);
    updates["constant/phaseProperties"] = renderPhaseProperties(configuration);
    updates[std::filesystem::path("constant") / ("physicalProperties." + configuration.phases[0].name)] =
        renderPhysicalProperties(configuration.phases[0]);
    updates[std::filesystem::path("constant") / ("physicalProperties." + configuration.phases[1].name)] =
        renderPhysicalProperties(configuration.phases[1]);
    updates["constant/g"] = renderGravity(configuration.gravity);

    auto vofMetadata = oldMetadata;
    setMetadataProperty(vofMetadata, "schema", "2");
    setMetadataProperty(vofMetadata, "physics_model", "vof");
    setMetadataProperty(vofMetadata, "solver", "incompressibleVoF");
    setMetadataProperty(vofMetadata, "phase_count", "2");
    setMetadataProperty(vofMetadata, "phase1", configuration.phases[0].name);
    setMetadataProperty(vofMetadata, "phase2", configuration.phases[1].name);
    setMetadataProperty(vofMetadata, "alpha_field", newAlphaField);
    setMetadataProperty(vofMetadata, "initial_mode",
        configuration.initialFieldMode == physics::VofInitialFieldMode::Box ? "box" :
        configuration.initialFieldMode == physics::VofInitialFieldMode::HorizontalLevel ? "horizontalLevel" :
        configuration.initialFieldMode == physics::VofInitialFieldMode::Plane ? "plane" : "uniform");
    setMetadataProperty(vofMetadata, "initial_alpha", number(configuration.initialAlpha));
    setMetadataProperty(vofMetadata, "background_alpha", number(configuration.backgroundAlpha));
    setMetadataProperty(vofMetadata, "free_surface_level", number(configuration.freeSurfaceLevel));
    setMetadataProperty(vofMetadata, "plane_point", vectorText(configuration.planePoint));
    setMetadataProperty(vofMetadata, "plane_normal", vectorText(configuration.planeNormal));
    setMetadataProperty(vofMetadata, "water_side",
        configuration.waterOnNegativePlaneSide ? "negative" : "positive");
    updates["system/cfdw-vof.properties"] = std::move(vofMetadata);

    std::set<std::filesystem::path> removals;
    if (!oldAlphaField.empty() && oldAlphaField != newAlphaField)
        removals.insert(std::filesystem::path("0") / oldAlphaField);
    for (const auto& oldName : {oldPhase1, oldPhase2}) {
        if (!oldName.empty() && oldName != configuration.phases[0].name
            && oldName != configuration.phases[1].name)
            removals.insert(std::filesystem::path("constant") / ("physicalProperties." + oldName));
    }

    const auto stamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    const auto backupDirectory = root / ".cfdworkbench-backups" / ("vof-model-" + std::to_string(stamp));
    std::set<std::filesystem::path> existed;
    std::set<std::filesystem::path> touched;
    for (const auto& item : updates) touched.insert(item.first);
    touched.insert(removals.begin(), removals.end());
    std::filesystem::create_directories(backupDirectory, ec);
    if (ec) throw VofCaseGenerationError("Cannot create a VOF settings backup directory: " + ec.message());
    for (const auto& relative : touched) {
        const auto destination = root / relative;
        if (std::filesystem::is_symlink(destination))
            throw VofCaseGenerationError("Refusing to update a symbolic-link VOF case file: " + relative.string());
        if (!std::filesystem::exists(destination)) continue;
        if (!std::filesystem::is_regular_file(destination))
            throw VofCaseGenerationError("A VOF settings target is not a regular file: " + relative.string());
        const auto backup = backupDirectory / relative;
        std::filesystem::create_directories(backup.parent_path(), ec);
        if (ec) throw VofCaseGenerationError("Cannot create a VOF backup subdirectory: " + ec.message());
        std::filesystem::copy_file(destination, backup, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) throw VofCaseGenerationError("Cannot back up VOF case file: " + relative.string() + ": " + ec.message());
        existed.insert(relative);
    }

    try {
        for (const auto& item : updates) writeText(root / item.first, item.second);
        for (const auto& relative : removals) {
            if (existed.count(relative) != 0) {
                std::filesystem::remove(root / relative, ec);
                if (ec) throw VofCaseGenerationError("Cannot remove the obsolete VOF field " + relative.string() + ": " + ec.message());
            }
        }
    } catch (...) {
        for (const auto& relative : touched) {
            const auto destination = root / relative;
            std::error_code rollbackError;
            if (existed.count(relative) != 0) {
                std::filesystem::create_directories(destination.parent_path(), rollbackError);
                rollbackError.clear();
                std::filesystem::copy_file(backupDirectory / relative, destination,
                    std::filesystem::copy_options::overwrite_existing, rollbackError);
            } else {
                std::filesystem::remove(destination, rollbackError);
            }
        }
        throw;
    }

    VofCaseUpdateResult result;
    result.caseDirectory = root;
    result.backupDirectory = backupDirectory;
    for (const auto& item : updates) result.filesWritten.push_back(root / item.first);
    return result;
}

std::vector<std::string> VofCaseGenerator::validateGeneratedCase(
    const std::filesystem::path& caseDirectory)
{
    std::vector<std::string> errors;
    const auto root = std::filesystem::absolute(caseDirectory).lexically_normal();
    const auto marker = root / vofMarkerName;
    const auto markerTextValue = readText(marker);
    if (!std::filesystem::is_regular_file(marker)
        || markerTextValue.find("template=importedMesh3DVOF\n") == std::string::npos) {
        errors.emplace_back("The directory is not a CFD Workbench Foundation 14 VOF case.");
        return errors;
    }
    if (markerTextValue.find("generationState=complete\n") == std::string::npos)
        errors.emplace_back("The VOF generation marker does not indicate complete generation.");
    const auto metadata = readText(root / "system/cfdw-vof.properties");
    const std::regex phase1Pattern(R"((?:^|\n)phase1=([A-Za-z_][A-Za-z0-9_.-]*)(?:\n|$))");
    const std::regex phase2Pattern(R"((?:^|\n)phase2=([A-Za-z_][A-Za-z0-9_.-]*)(?:\n|$))");
    std::smatch first, second;
    const bool hasPhaseNames = std::regex_search(metadata, first, phase1Pattern)
        && std::regex_search(metadata, second, phase2Pattern);
    if (!hasPhaseNames) errors.emplace_back("The VOF model metadata does not contain two valid phase names.");
    const std::string alphaField = hasPhaseNames ? "alpha." + first[1].str() : std::string{};
    const bool nativePolyMeshSource = markerTextValue.find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos;
    std::vector<std::string> required = {
        "constant/phaseProperties", "constant/g", "constant/momentumTransport",
        "system/controlDict", "system/fvSchemes", "system/fvSolution",
        "system/cfdworkbenchVofDiagnostics", "system/cfdw-patch-types.tsv",
        "system/cfdw-cell-zones.tsv", "system/cfdw-check-mesh.sh",
        "system/cfdw-model.properties", "system/cfdw-vof.properties", "system/cfdw-engineering-model.cfg",
        "0/U", "0/p_rgh"
    };
    if (nativePolyMeshSource) {
        for (const char* name : {"points", "faces", "owner", "neighbour", "boundary"})
            // Store OpenFOAM-relative paths as generic strings so they use '/' on every host OS.
            required.emplace_back((std::filesystem::path("constant/polyMesh") / name).generic_string());
    } else {
        required.emplace_back("constant/geometry/source.msh");
        required.emplace_back("system/cfdw-convert-gmsh-to-foam.sh");
    }
    for (const auto& relative : required) {
        const auto path = root / relative;
        std::error_code ec;
        if (std::filesystem::is_symlink(path) || !std::filesystem::is_regular_file(path, ec)
            || ec || std::filesystem::file_size(path, ec) == 0 || ec)
            errors.emplace_back("Required VOF case file is missing, empty or unsafe: " + relative);
    }
    if (!alphaField.empty()) {
        const auto alphaPath = root / "0" / alphaField;
        if (!std::filesystem::is_regular_file(alphaPath) || std::filesystem::file_size(alphaPath) == 0)
            errors.emplace_back("Required VOF phase-fraction field is missing: 0/" + alphaField);
    }
    const auto control = readText(root / "system/controlDict");
    if (control.find("solver          incompressibleVoF;") == std::string::npos
        || control.find("application") != std::string::npos)
        errors.emplace_back("Foundation 14 controlDict must select solver incompressibleVoF without a legacy application entry.");
    if (control.find("#include \"cfdworkbenchVofDiagnostics\"") == std::string::npos)
        errors.emplace_back("system/controlDict does not include the native VOF diagnostics dictionary.");
    const auto diagnostics = readText(root / "system/cfdworkbenchVofDiagnostics");
    if (diagnostics.find("type            fieldMinMax;") != std::string::npos
        || diagnostics.find("type            volFieldValue;") == std::string::npos
        || diagnostics.find("operation       volIntegrate;") == std::string::npos
        || diagnostics.find(alphaField) == std::string::npos)
        errors.emplace_back("VOF diagnostics must monitor integrated phase volume for the selected alpha field and omit unsupported fieldMinMax.");
    const auto fvSchemes = readText(root / "system/fvSchemes");
    const std::regex d2dt2Euler(R"(d2dt2Schemes\s*\{\s*default\s+Euler\s*;\s*\})");
    if (!std::regex_search(fvSchemes, d2dt2Euler))
        errors.emplace_back("VOF fvSchemes must contain d2dt2Schemes/default Euler for OpenFOAM Foundation 14.");
    const std::regex wallDistance(R"(wallDist\s*\{\s*method\s+(meshWave|Poisson|advectionDiffusion)\s*;\s*\})");
    if (!std::regex_search(fvSchemes, wallDistance))
        errors.emplace_back("VOF fvSchemes is missing a valid Foundation 14 wallDist method for RAS/LES turbulence models.");
    const auto phaseProperties = readText(root / "constant/phaseProperties");
    if (!hasPhaseNames || phaseProperties.find("phases          (" + first[1].str() + " " + second[1].str() + ");") == std::string::npos
        || phaseProperties.find("sigma") == std::string::npos)
        errors.emplace_back("constant/phaseProperties does not declare the two VOF phases and surface tension.");
    const auto modelMetadata = readText(root / "system/cfdw-model.properties");
    if (modelMetadata.find("turbulence_model=laminar") == std::string::npos
        && modelMetadata.find("turbulence_model=") != std::string::npos) {
        const auto requiredModel = modelMetadata.substr(modelMetadata.find("turbulence_model=") + 16);
        const auto lineEnd = requiredModel.find_first_of("\r\n");
        const auto modelName = requiredModel.substr(0, lineEnd);
        const auto requireField = [&](const std::string& field) {
            const auto path = root / ("0/" + field);
            if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) == 0)
                errors.emplace_back("VOF turbulence model " + modelName + " requires missing initial field 0/" + field + ".");
        };
        if (modelName == "kEpsilon" || modelName == "RNGkEpsilon" || modelName == "realizableKE") {
            requireField("k"); requireField("epsilon"); requireField("nut");
        } else if (modelName == "kOmega" || modelName == "kOmega2006" || modelName == "kOmegaSST" || modelName == "kOmegaSSTSAS") {
            requireField("k"); requireField("omega"); requireField("nut");
        } else if (modelName == "SpalartAllmaras") {
            requireField("nuTilda"); requireField("nut");
        } else if (modelName == "kEqn" || modelName == "dynamicKEqn") {
            requireField("k"); requireField("nut");
        } else if (modelName == "Smagorinsky" || modelName == "WALE") {
            requireField("nut");
        }
    }
    const auto pressureField = readText(root / "0/p_rgh");
    if (pressureField.find("dimensions      [1 -1 -2 0 0 0 0];") == std::string::npos
        || pressureField.find("dimensions      [0 2 -2 0 0 0 0];") != std::string::npos)
        errors.emplace_back("VOF 0/p_rgh must use Foundation 14 incompressibleVoF pressure dimensions [1 -1 -2 0 0 0 0] (Pa).");
    const auto schemes = readText(root / "system/fvSchemes");
    if (schemes.find("div(phi,alpha)  Gauss interfaceCompression vanLeer ") == std::string::npos
        || schemes.find("div(rhoPhi,U)") == std::string::npos)
        errors.emplace_back("system/fvSchemes is missing the Foundation 14 VOF interface-compression or momentum convection scheme.");
    const auto solution = readText(root / "system/fvSolution");
    if (solution.find("nCorrectors") == std::string::npos
        || solution.find("nSubCycles") == std::string::npos
        || (solution.find("MULESCorr       yes;") == std::string::npos
            && solution.find("MULESCorr       no;") == std::string::npos)
        || solution.find("MULES") == std::string::npos || solution.find("PIMPLE") == std::string::npos
        || solution.find("p_rgh") == std::string::npos)
        errors.emplace_back("system/fvSolution is missing the VOF MULES, p_rgh or PIMPLE controls.");
    if (solution.find(")Final\"") == std::string::npos)
        errors.emplace_back("VOF fvSolution is missing a final-iteration solver pattern for transported fields (for example omegaFinal).");
    for (const auto& relative : {std::filesystem::path("0/U"), std::filesystem::path("0/p_rgh"),
                                 std::filesystem::path("system/controlDict"), std::filesystem::path("system/fvSchemes"),
                                 std::filesystem::path("system/fvSolution"), std::filesystem::path("constant/phaseProperties"),
                                 std::filesystem::path("constant/g")}) {
        const auto content = readText(root / relative);
        if (!content.empty() && !balanced(content)) errors.emplace_back("OpenFOAM dictionary delimiters are unbalanced: " + relative.string());
    }
    return errors;
}

} // namespace cfdworkbench::openfoam
