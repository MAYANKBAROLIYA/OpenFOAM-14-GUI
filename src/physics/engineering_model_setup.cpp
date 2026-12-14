#include "physics/engineering_model_setup.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <limits>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <locale>
#include <map>
#include <regex>
#include <set>
#include <sstream>
#include <string_view>

namespace cfdworkbench::physics {
namespace {

constexpr std::uint64_t fnvOffset = 14695981039346656037ull;
constexpr std::uint64_t fnvPrime = 1099511628211ull;

bool finite(double value) { return std::isfinite(value); }
bool finitePositive(double value) { return finite(value) && value > 0.0; }

bool validWord(const std::string& value)
{
    static const std::regex pattern(R"(^[A-Za-z_][A-Za-z0-9_.-]*$)");
    return std::regex_match(value, pattern);
}

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << std::defaultfloat << value;
    return out.str();
}

void hashByte(std::uint64_t& hash, unsigned char value)
{
    hash ^= static_cast<std::uint64_t>(value);
    hash *= fnvPrime;
}

void hashU64(std::uint64_t& hash, std::uint64_t value)
{
    for (unsigned int i = 0; i < 8; ++i) {
        hashByte(hash, static_cast<unsigned char>((value >> (i * 8)) & 0xffu));
    }
}

void hashString(std::uint64_t& hash, const std::string& value)
{
    hashU64(hash, static_cast<std::uint64_t>(value.size()));
    for (unsigned char ch : value) hashByte(hash, ch);
}

void hashDouble(std::uint64_t& hash, double value)
{
    std::uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "Unexpected IEEE double size");
    std::memcpy(&bits, &value, sizeof(bits));
    hashU64(hash, bits);
}

std::vector<int> tagsOf(const mesh::MeshElement& element)
{
    if (!element.physical_tags.empty()) return element.physical_tags;
    return element.physical_tag > 0 ? std::vector<int>{element.physical_tag} : std::vector<int>{};
}

std::string physicalNameOf(const mesh::MeshElement& element, int tag, std::size_t index)
{
    if (element.physical_names.size() == tagsOf(element).size()
        && index < element.physical_names.size() && !element.physical_names[index].empty()) {
        return element.physical_names[index];
    }
    if (element.physical_tag == tag && !element.physical_name.empty()) return element.physical_name;
    return "PhysicalGroup_" + std::to_string(tag);
}

BoundaryConditionType suggestBoundaryCondition(const std::string& name)
{
    const auto value = lower(name);
    if (value.find("inlet") != std::string::npos) return BoundaryConditionType::VelocityInlet;
    if (value.find("outlet") != std::string::npos) return BoundaryConditionType::PressureOutlet;
    if (value.find("wall") != std::string::npos) return BoundaryConditionType::NoSlipWall;
    if (value.find("symmetry") != std::string::npos) return BoundaryConditionType::Symmetry;
    return BoundaryConditionType::Unassigned;
}

std::map<std::string, std::string> parseRecords(const std::string& source)
{
    std::map<std::string, std::string> records;
    std::istringstream input(source);
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(input, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const auto separator = line.find('=');
        if (separator == std::string::npos || separator == 0) {
            throw EngineeringModelSetupError("Malformed engineering-model record at line " + std::to_string(lineNumber) + ".");
        }
        const auto key = line.substr(0, separator);
        const auto value = line.substr(separator + 1);
        if (!records.emplace(key, value).second) {
            throw EngineeringModelSetupError("Duplicate engineering-model key: " + key);
        }
    }
    return records;
}

std::string take(std::map<std::string, std::string>& records, const std::string& key)
{
    const auto found = records.find(key);
    if (found == records.end()) throw EngineeringModelSetupError("Engineering-model data is missing key: " + key);
    auto value = found->second;
    records.erase(found);
    return value;
}

double parseDouble(const std::string& value, const std::string& key)
{
    try {
        std::size_t consumed = 0;
        const double result = std::stod(value, &consumed);
        if (consumed != value.size() || !finite(result)) throw std::invalid_argument("invalid");
        return result;
    } catch (...) {
        throw EngineeringModelSetupError("Invalid numeric value for engineering-model key: " + key);
    }
}

long long parseInteger(const std::string& value, const std::string& key)
{
    try {
        std::size_t consumed = 0;
        const auto result = std::stoll(value, &consumed);
        if (consumed != value.size()) throw std::invalid_argument("trailing");
        return result;
    } catch (...) {
        throw EngineeringModelSetupError("Invalid integer value for engineering-model key: " + key);
    }
}

std::size_t parseSize(const std::string& value, const std::string& key)
{
    const auto parsed = parseInteger(value, key);
    if (parsed < 0) throw EngineeringModelSetupError("Negative count in engineering-model key: " + key);
    return static_cast<std::size_t>(parsed);
}

std::array<double, 3> parseVector(const std::string& value, const std::string& key)
{
    std::array<double, 3> result{};
    std::istringstream input(value);
    std::string item;
    for (std::size_t i = 0; i < result.size(); ++i) {
        if (!std::getline(input, item, ',')) throw EngineeringModelSetupError("Invalid vector for engineering-model key: " + key);
        result[i] = parseDouble(item, key);
    }
    if (std::getline(input, item, ',')) throw EngineeringModelSetupError("Invalid vector component count for engineering-model key: " + key);
    return result;
}

const char* turbulenceToken(openfoam::TurbulenceModel model)
{
    switch (model) {
    case openfoam::TurbulenceModel::Laminar: return "laminar";
    case openfoam::TurbulenceModel::KEpsilon: return "kEpsilon";
    case openfoam::TurbulenceModel::RNGkEpsilon: return "RNGkEpsilon";
    case openfoam::TurbulenceModel::RealizableKE: return "realizableKE";
    case openfoam::TurbulenceModel::KOmegaSST: return "kOmegaSST";
    case openfoam::TurbulenceModel::KOmega: return "kOmega";
    case openfoam::TurbulenceModel::KOmega2006: return "kOmega2006";
    case openfoam::TurbulenceModel::KOmegaSSTSAS: return "kOmegaSSTSAS";
    case openfoam::TurbulenceModel::SpalartAllmaras: return "SpalartAllmaras";
    case openfoam::TurbulenceModel::LESSmagorinsky: return "Smagorinsky";
    case openfoam::TurbulenceModel::LESWALE: return "WALE";
    case openfoam::TurbulenceModel::LESkEqn: return "kEqn";
    case openfoam::TurbulenceModel::LESdynamicKEqn: return "dynamicKEqn";
    case openfoam::TurbulenceModel::LaheyKEpsilon: return "LaheyKEpsilon";
    case openfoam::TurbulenceModel::KOmegaSSTSato: return "kOmegaSSTSato";
    case openfoam::TurbulenceModel::ContinuousGasKEpsilon: return "continuousGasKEpsilon";
    case openfoam::TurbulenceModel::MixtureKEpsilon: return "mixtureKEpsilon";
    case openfoam::TurbulenceModel::LESSmagorinskyZhang: return "SmagorinskyZhang";
    case openfoam::TurbulenceModel::LESNicenoKEqn: return "NicenoKEqn";
    case openfoam::TurbulenceModel::LESContinuousGasKEqn: return "continuousGasKEqn";
    }
    return "invalid";
}

openfoam::TurbulenceModel parseTurbulence(const std::string& value)
{
    if (value == "laminar") return openfoam::TurbulenceModel::Laminar;
    if (value == "kEpsilon") return openfoam::TurbulenceModel::KEpsilon;
    if (value == "RNGkEpsilon") return openfoam::TurbulenceModel::RNGkEpsilon;
    if (value == "realizableKE") return openfoam::TurbulenceModel::RealizableKE;
    if (value == "kOmegaSST") return openfoam::TurbulenceModel::KOmegaSST;
    if (value == "kOmega") return openfoam::TurbulenceModel::KOmega;
    if (value == "kOmega2006") return openfoam::TurbulenceModel::KOmega2006;
    if (value == "kOmegaSSTSAS") return openfoam::TurbulenceModel::KOmegaSSTSAS;
    if (value == "SpalartAllmaras") return openfoam::TurbulenceModel::SpalartAllmaras;
    if (value == "Smagorinsky") return openfoam::TurbulenceModel::LESSmagorinsky;
    if (value == "WALE") return openfoam::TurbulenceModel::LESWALE;
    if (value == "kEqn") return openfoam::TurbulenceModel::LESkEqn;
    if (value == "dynamicKEqn") return openfoam::TurbulenceModel::LESdynamicKEqn;
    if (value == "LaheyKEpsilon") return openfoam::TurbulenceModel::LaheyKEpsilon;
    if (value == "kOmegaSSTSato") return openfoam::TurbulenceModel::KOmegaSSTSato;
    if (value == "continuousGasKEpsilon") return openfoam::TurbulenceModel::ContinuousGasKEpsilon;
    if (value == "mixtureKEpsilon") return openfoam::TurbulenceModel::MixtureKEpsilon;
    if (value == "SmagorinskyZhang") return openfoam::TurbulenceModel::LESSmagorinskyZhang;
    if (value == "NicenoKEqn") return openfoam::TurbulenceModel::LESNicenoKEqn;
    if (value == "continuousGasKEqn") return openfoam::TurbulenceModel::LESContinuousGasKEqn;
    throw EngineeringModelSetupError("Unsupported turbulence model in saved engineering-model data: " + value);
}

const char* wallTreatmentToken(openfoam::TurbulenceWallTreatment treatment)
{
    switch (treatment) {
    case openfoam::TurbulenceWallTreatment::StandardWallFunctions: return "standardWallFunctions";
    case openfoam::TurbulenceWallTreatment::ContinuousSpalding: return "continuousSpalding";
    }
    return "invalid";
}

openfoam::TurbulenceWallTreatment parseWallTreatment(const std::string& value)
{
    if (value == "standardWallFunctions") return openfoam::TurbulenceWallTreatment::StandardWallFunctions;
    if (value == "continuousSpalding") return openfoam::TurbulenceWallTreatment::ContinuousSpalding;
    throw EngineeringModelSetupError("Unsupported turbulence wall treatment in saved engineering-model data: " + value);
}

const char* zoneToken(CellZoneRole role)
{
    switch (role) {
    case CellZoneRole::Unassigned: return "unassigned";
    case CellZoneRole::Fluid: return "fluid";
    }
    return "invalid";
}

CellZoneRole parseZoneRole(const std::string& value)
{
    if (value == "fluid") return CellZoneRole::Fluid;
    if (value == "unassigned") return CellZoneRole::Unassigned;
    throw EngineeringModelSetupError("Unsupported cell-zone role in saved engineering-model data: " + value);
}

const char* boundaryToken(BoundaryConditionType type)
{
    switch (type) {
    case BoundaryConditionType::Unassigned: return "unassigned";
    case BoundaryConditionType::VelocityInlet: return "velocityInlet";
    case BoundaryConditionType::PressureOutlet: return "pressureOutlet";
    case BoundaryConditionType::NoSlipWall: return "noSlipWall";
    case BoundaryConditionType::SlipWall: return "slipWall";
    case BoundaryConditionType::Symmetry: return "symmetry";
    case BoundaryConditionType::ZeroGradient: return "zeroGradient";
    }
    return "invalid";
}

BoundaryConditionType parseBoundary(const std::string& value)
{
    if (value == "unassigned") return BoundaryConditionType::Unassigned;
    if (value == "velocityInlet") return BoundaryConditionType::VelocityInlet;
    if (value == "pressureOutlet") return BoundaryConditionType::PressureOutlet;
    if (value == "noSlipWall") return BoundaryConditionType::NoSlipWall;
    if (value == "slipWall") return BoundaryConditionType::SlipWall;
    if (value == "symmetry") return BoundaryConditionType::Symmetry;
    if (value == "zeroGradient") return BoundaryConditionType::ZeroGradient;
    throw EngineeringModelSetupError("Unsupported boundary condition in saved engineering-model data: " + value);
}

std::string defaultMeshPatchType(BoundaryConditionType type)
{
    switch (type) {
    case BoundaryConditionType::NoSlipWall:
    case BoundaryConditionType::SlipWall: return "wall";
    case BoundaryConditionType::Symmetry: return "symmetryPlane";
    case BoundaryConditionType::VelocityInlet:
    case BoundaryConditionType::PressureOutlet:
    case BoundaryConditionType::ZeroGradient: return "patch";
    case BoundaryConditionType::Unassigned: return "patch";
    }
    return "patch";
}

std::string defaultVelocityCondition(BoundaryConditionType type)
{
    switch (type) {
    case BoundaryConditionType::VelocityInlet: return "fixedValue";
    case BoundaryConditionType::PressureOutlet: return "pressureInletOutletVelocity";
    case BoundaryConditionType::NoSlipWall: return "noSlip";
    case BoundaryConditionType::SlipWall: return "slip";
    case BoundaryConditionType::Symmetry: return "symmetry";
    case BoundaryConditionType::ZeroGradient: return "zeroGradient";
    case BoundaryConditionType::Unassigned: return {};
    }
    return {};
}

std::string defaultPressureCondition(BoundaryConditionType type)
{
    switch (type) {
    case BoundaryConditionType::PressureOutlet: return "fixedValue";
    case BoundaryConditionType::Symmetry: return "symmetry";
    case BoundaryConditionType::SlipWall: return "fixedFluxPressure";
    case BoundaryConditionType::NoSlipWall:
    case BoundaryConditionType::VelocityInlet:
    case BoundaryConditionType::ZeroGradient: return "zeroGradient";
    case BoundaryConditionType::Unassigned: return {};
    }
    return {};
}


} // namespace

const char* cellZoneRoleName(CellZoneRole role) noexcept
{
    switch (role) {
    case CellZoneRole::Unassigned: return "Unassigned";
    case CellZoneRole::Fluid: return "Fluid region";
    }
    return "Unknown";
}

const char* boundaryConditionTypeName(BoundaryConditionType type) noexcept
{
    switch (type) {
    case BoundaryConditionType::Unassigned: return "Unassigned";
    case BoundaryConditionType::VelocityInlet: return "Velocity inlet";
    case BoundaryConditionType::PressureOutlet: return "Pressure outlet";
    case BoundaryConditionType::NoSlipWall: return "No-slip wall";
    case BoundaryConditionType::SlipWall: return "Slip wall";
    case BoundaryConditionType::Symmetry: return "Symmetry";
    case BoundaryConditionType::ZeroGradient: return "Open / zero-gradient";
    }
    return "Unknown";
}

const char* engineeringTurbulenceModelName(openfoam::TurbulenceModel model) noexcept
{
    return openfoam::turbulenceModelName(model);
}

std::string meshModelSignature(const mesh::MeshData& source)
{
    std::uint64_t hash = fnvOffset;
    hashU64(hash, static_cast<std::uint64_t>(source.format));
    hashU64(hash, static_cast<std::uint64_t>(source.topological_dimension));
    hashU64(hash, static_cast<std::uint64_t>(source.points.size()));
    hashU64(hash, static_cast<std::uint64_t>(source.elements.size()));
    for (const auto& point : source.points) {
        hashDouble(hash, point.x); hashDouble(hash, point.y); hashDouble(hash, point.z);
    }
    for (const auto& element : source.elements) {
        hashU64(hash, static_cast<std::uint64_t>(element.gmsh_type));
        hashU64(hash, static_cast<std::uint64_t>(element.dimension));
        hashU64(hash, static_cast<std::uint64_t>(element.point_indices.size()));
        for (const auto index : element.point_indices) hashU64(hash, static_cast<std::uint64_t>(index));
        const auto tags = tagsOf(element);
        hashU64(hash, static_cast<std::uint64_t>(tags.size()));
        for (std::size_t i = 0; i < tags.size(); ++i) {
            hashU64(hash, static_cast<std::uint64_t>(tags[i]));
            hashString(hash, physicalNameOf(element, tags[i], i));
        }
    }
    hashU64(hash, static_cast<std::uint64_t>(source.faces.size()));
    for (const auto& face : source.faces) {
        hashU64(hash, static_cast<std::uint64_t>(face.owner + 1));
        hashU64(hash, static_cast<std::uint64_t>(face.neighbour + 1));
        hashU64(hash, static_cast<std::uint64_t>(face.point_indices.size()));
        for (const auto point : face.point_indices) hashU64(hash, static_cast<std::uint64_t>(point));
    }
    hashU64(hash, static_cast<std::uint64_t>(source.boundary_patches.size()));
    for (const auto& patch : source.boundary_patches) {
        hashString(hash, patch.name);
        hashString(hash, patch.type);
        hashU64(hash, static_cast<std::uint64_t>(patch.physical_tag));
        hashU64(hash, static_cast<std::uint64_t>(patch.start_face));
        hashU64(hash, static_cast<std::uint64_t>(patch.face_count));
    }
    return [&]() {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::hex << std::setfill('0') << std::setw(16) << hash;
        return out.str();
    }();
}

MeshModelDefinitions discoverMeshModelDefinitions(const mesh::MeshData& source)
{
    if (source.cell_count == 0) {
        throw EngineeringModelSetupError("The selected mesh has no volume cells.");
    }

    // A native OpenFOAM polyMesh is already the solver's mesh representation.
    // It has named boundary patches but normally no Gmsh-style physical volume
    // groups. Do not reject it for metadata it cannot contain: expose each
    // native polyPatch directly and let the common case generator consume it.
    if (source.format == mesh::MeshFormat::OpenFoamPolyMesh) {
        if (source.topological_dimension != 3)
            throw EngineeringModelSetupError("OpenFOAM polyMesh case generation requires a three-dimensional volume mesh.");
        if (source.faces.empty() || source.boundary_patches.empty())
            throw EngineeringModelSetupError("The imported OpenFOAM polyMesh must contain faces and named boundary patches.");
        const auto stats = mesh::analyse(source);
        if (stats.invalid_connectivity != 0 || stats.degenerate_faces != 0 || stats.non_manifold_faces != 0
            || stats.unassigned_boundary_faces != 0 || stats.ambiguous_boundary_faces != 0) {
            throw EngineeringModelSetupError("The imported OpenFOAM polyMesh failed local topology checks. Correct invalid connectivity, degenerate/non-manifold faces and unassigned boundary faces before configuring physics; run checkMesh for authoritative OpenFOAM validation.");
        }

        MeshModelDefinitions definitions;
        definitions.totalCells = source.cell_count;
        definitions.totalBoundaryFaces = stats.boundary_faces;
        std::set<std::string> uniqueNames;
        for (const auto& patch : source.boundary_patches) {
            if (!validWord(patch.name) || patch.face_count == 0 || !uniqueNames.insert(patch.name).second)
                throw EngineeringModelSetupError("The OpenFOAM polyMesh contains an invalid, empty or duplicate boundary patch.");
            if (patch.type != "patch" && patch.type != "wall" && patch.type != "symmetryPlane"
                && patch.type != "wedge" && patch.type != "empty") {
                throw EngineeringModelSetupError("Native patch '" + patch.name + "' has unsupported polyPatch type '" + patch.type + "'. The current guided BC editor supports patch, wall, symmetryPlane, wedge and empty; use Native OpenFOAM Directories for other OpenFOAM patch types.");
            }
            auto suggested = suggestBoundaryCondition(patch.name);
            if (patch.type == "wall") suggested = BoundaryConditionType::NoSlipWall;
            else if (patch.type == "symmetryPlane") suggested = BoundaryConditionType::Symmetry;
            else if (patch.type == "empty") suggested = BoundaryConditionType::ZeroGradient;
            definitions.boundaryPatches.push_back({patch.name, 0, patch.face_count, suggested});
        }
        return definitions;
    }

    if (source.format != mesh::MeshFormat::Gmsh22 && source.format != mesh::MeshFormat::Gmsh41) {
        throw EngineeringModelSetupError("Unsupported mesh source. Import a Gmsh MSH 2.2/4.1 mesh or an ASCII OpenFOAM constant/polyMesh directory.");
    }

    // A 2D Gmsh surface mesh has physical surface groups (dimension 2)
    // for fluid regions and physical curve groups (dimension 1) for boundary
    // patches. Unlike the 3D reader, it does not construct MeshFace objects;
    // validate the planar cell-edge topology directly here.
    if (source.topological_dimension == 2) {
        MeshModelDefinitions definitions;
        definitions.totalCells = source.cell_count;
        std::map<int, CellZoneDefinition> zones;
        std::map<std::pair<std::size_t, std::size_t>, std::size_t> edgeUse;
        std::map<std::pair<std::size_t, std::size_t>, int> boundaryEdgeTags;
        std::map<int, std::size_t> patchElementCounts;

        double zMin = std::numeric_limits<double>::infinity();
        double zMax = -std::numeric_limits<double>::infinity();
        for (const auto& point : source.points) {
            if (!finite(point.x) || !finite(point.y) || !finite(point.z))
                throw EngineeringModelSetupError("The 2D mesh contains non-finite point coordinates.");
            zMin = std::min(zMin, point.z);
            zMax = std::max(zMax, point.z);
        }
        const double span = std::max({1.0, std::abs(zMin), std::abs(zMax)});
        if (zMax - zMin > span * 1.0e-10)
            throw EngineeringModelSetupError("The imported 2D mesh must be planar and parallel to the XY plane; rotate/project it before case generation.");

        for (const auto& element : source.elements) {
            if (element.dimension != 2) continue;
            if ((element.gmsh_type != 2 && element.gmsh_type != 3)
                || element.point_indices.size() != (element.gmsh_type == 2 ? 3U : 4U))
                throw EngineeringModelSetupError("2D imported-mesh case generation currently requires linear Gmsh triangles (type 2) or quadrilaterals (type 3).");
            const auto tags = tagsOf(element);
            if (tags.size() != 1 || tags.front() <= 0)
                throw EngineeringModelSetupError("Every 2D domain cell must belong to exactly one named physical surface region.");
            const int tag = tags.front();
            const auto name = physicalNameOf(element, tag, 0);
            if (!validWord(name)) throw EngineeringModelSetupError("Invalid physical surface-region name: " + name);
            auto [it, inserted] = zones.emplace(tag, CellZoneDefinition{name, tag, 0});
            if (!inserted && it->second.name != name)
                throw EngineeringModelSetupError("A physical surface tag maps to more than one region name.");
            ++it->second.cellCount;

            const auto& nodes = element.point_indices;
            double twiceArea = 0.0;
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                const auto a = nodes[i], b = nodes[(i + 1) % nodes.size()];
                if (a >= source.points.size() || b >= source.points.size() || a == b)
                    throw EngineeringModelSetupError("The 2D mesh contains invalid cell connectivity.");
                const auto& pa = source.points[a];
                const auto& pb = source.points[b];
                twiceArea += pa.x * pb.y - pb.x * pa.y;
                ++edgeUse[{std::min(a, b), std::max(a, b)}];
            }
            if (!finite(twiceArea) || std::abs(twiceArea) <= 1.0e-20)
                throw EngineeringModelSetupError("The 2D mesh contains a degenerate triangle or quadrilateral cell.");
        }
        if (zones.empty()) throw EngineeringModelSetupError("No named physical surface regions were discovered in the 2D mesh.");
        std::size_t assignedCells = 0;
        for (auto& entry : zones) {
            assignedCells += entry.second.cellCount;
            definitions.cellZones.push_back(std::move(entry.second));
        }
        if (assignedCells != source.cell_count)
            throw EngineeringModelSetupError("The parsed 2D cell count does not match the cells assigned to physical surface regions.");

        for (const auto& edge : edgeUse) {
            if (edge.second == 1) ++definitions.totalBoundaryFaces;
            else if (edge.second > 2)
                throw EngineeringModelSetupError("The 2D mesh contains a non-manifold edge shared by more than two cells.");
        }
        for (const auto& element : source.elements) {
            if (element.dimension != 1) continue;
            if (element.gmsh_type != 1 || element.point_indices.size() != 2)
                throw EngineeringModelSetupError("2D physical boundary patches must use linear two-node Gmsh line elements (type 1).");
            const auto tags = tagsOf(element);
            if (tags.size() != 1 || tags.front() <= 0)
                throw EngineeringModelSetupError("Every external 2D boundary edge must belong to exactly one physical curve group.");
            const auto a = element.point_indices[0], b = element.point_indices[1];
            if (a >= source.points.size() || b >= source.points.size() || a == b)
                throw EngineeringModelSetupError("A physical boundary curve contains invalid point connectivity.");
            const auto key = std::make_pair(std::min(a, b), std::max(a, b));
            const auto use = edgeUse.find(key);
            if (use == edgeUse.end() || use->second != 1)
                throw EngineeringModelSetupError("A named physical curve does not map to exactly one external 2D mesh edge.");
            if (!boundaryEdgeTags.emplace(key, tags.front()).second)
                throw EngineeringModelSetupError("An external 2D mesh edge is assigned more than once.");
            ++patchElementCounts[tags.front()];
        }
        if (boundaryEdgeTags.size() != definitions.totalBoundaryFaces)
            throw EngineeringModelSetupError("Every external 2D mesh edge must be assigned to exactly one physical curve patch.");

        std::map<int, std::string> patchNames;
        for (const auto& patch : source.boundary_patches) {
            if (patch.dimension != 1 || patch.physical_tag <= 0 || !validWord(patch.name))
                throw EngineeringModelSetupError("A 2D physical curve patch has an invalid dimension, name or physical tag.");
            if (!patchNames.emplace(patch.physical_tag, patch.name).second)
                throw EngineeringModelSetupError("Duplicate physical curve tags were found in the 2D boundary patch list.");
            const auto count = patchElementCounts[patch.physical_tag];
            if (count == 0 || count != patch.face_count)
                throw EngineeringModelSetupError("Physical curve patch '" + patch.name + "' does not map one-to-one to the external 2D mesh edges.");
            definitions.boundaryPatches.push_back({patch.name, patch.physical_tag, count,
                                                   suggestBoundaryCondition(patch.name)});
        }
        if (definitions.boundaryPatches.empty())
            throw EngineeringModelSetupError("No named physical curve boundary patches were discovered in the 2D mesh.");
        return definitions;
    }

    if (source.topological_dimension != 3) {
        throw EngineeringModelSetupError("Only planar 2D surface meshes and 3D volume meshes can be configured for this incompressible workflow.");
    }

    const auto stats = mesh::analyse(source);
    if (stats.physical_volume_groups == 0 || stats.unassigned_volume_cells != 0) {
        throw EngineeringModelSetupError("Every 3D volume cell must belong to a named physical volume region before configuring physics.");
    }
    if (stats.degenerate_cells != 0 || stats.non_manifold_faces != 0 || stats.invalid_connectivity != 0) {
        throw EngineeringModelSetupError("The selected mesh failed local topology screening. Correct degenerate cells, non-manifold faces or invalid connectivity before physics setup.");
    }
    if (stats.unassigned_boundary_faces != 0 || stats.ambiguous_boundary_faces != 0) {
        throw EngineeringModelSetupError("Every external mesh face must belong to exactly one physical boundary patch before physics setup.");
    }
    if (source.faces.empty() || source.boundary_patches.empty()) {
        throw EngineeringModelSetupError("The 3D Gmsh mesh has no reconstructed external faces or named physical boundary patches.");
    }

    MeshModelDefinitions definitions;
    definitions.totalCells = source.cell_count;
    definitions.totalBoundaryFaces = static_cast<std::size_t>(std::count_if(
        source.faces.begin(), source.faces.end(), [](const mesh::MeshFace& face) { return face.neighbour < 0; }));

    std::map<int, CellZoneDefinition> zones;
    for (const auto& element : source.elements) {
        if (element.dimension != 3) continue;
        const auto tags = tagsOf(element);
        if (tags.size() != 1 || tags.front() <= 0) {
            throw EngineeringModelSetupError("Each volume cell must have exactly one positive physical volume tag; overlapping or missing volume groups are not solver-ready.");
        }
        const auto tag = tags.front();
        const auto name = physicalNameOf(element, tag, 0);
        if (!validWord(name)) throw EngineeringModelSetupError("Invalid physical volume-region name: " + name);
        auto [it, inserted] = zones.emplace(tag, CellZoneDefinition{name, tag, 0});
        if (!inserted && it->second.name != name) {
            throw EngineeringModelSetupError("A physical volume tag maps to more than one region name.");
        }
        ++it->second.cellCount;
    }
    std::size_t assignedVolumeCells = 0;
    for (auto& entry : zones) {
        assignedVolumeCells += entry.second.cellCount;
        definitions.cellZones.push_back(std::move(entry.second));
    }
    if (definitions.cellZones.empty()) throw EngineeringModelSetupError("No named physical volume regions were discovered.");
    if (assignedVolumeCells != source.cell_count) {
        throw EngineeringModelSetupError("The parsed 3D cell count does not match the cells assigned to physical volume regions.");
    }

    std::map<int, std::size_t> mappedBoundaryFaceCounts;
    for (const auto& face : source.faces) {
        if (face.neighbour >= 0) continue;
        std::vector<int> indices = face.patch_indices;
        if (indices.empty() && face.patch_index >= 0) indices.push_back(face.patch_index);
        if (indices.size() > 1) throw EngineeringModelSetupError("An external face is assigned to multiple physical patches.");
        if (indices.empty()) throw EngineeringModelSetupError("An external face has no physical boundary patch.");
        const auto index = indices.front();
        if (index < 0 || static_cast<std::size_t>(index) >= source.boundary_patches.size()) {
            throw EngineeringModelSetupError("An external face references an invalid physical boundary patch index.");
        }
        ++mappedBoundaryFaceCounts[index];
    }

    for (std::size_t index = 0; index < source.boundary_patches.size(); ++index) {
        const auto& patch = source.boundary_patches[index];
        if (patch.physical_tag <= 0 || !validWord(patch.name)) {
            throw EngineeringModelSetupError("A physical boundary patch has an invalid name or physical tag.");
        }
        const auto found = mappedBoundaryFaceCounts.find(static_cast<int>(index));
        const std::size_t mappedCount = found == mappedBoundaryFaceCounts.end() ? 0 : found->second;
        if (mappedCount == 0) {
            throw EngineeringModelSetupError("Physical boundary patch '" + patch.name + "' is not associated with any reconstructed external volume face.");
        }
        if (patch.face_count != mappedCount) {
            throw EngineeringModelSetupError("Physical boundary patch '" + patch.name + "' contains surface elements that do not map one-to-one to external volume faces.");
        }
        definitions.boundaryPatches.push_back({patch.name, patch.physical_tag, mappedCount,
                                               suggestBoundaryCondition(patch.name)});
    }
    if (definitions.boundaryPatches.empty()) throw EngineeringModelSetupError("No named physical boundary patches were discovered.");
    return definitions;
}

EngineeringModelConfiguration makeDefaultEngineeringModelConfiguration(const mesh::MeshData& source)
{
    const auto definitions = discoverMeshModelDefinitions(source);
    EngineeringModelConfiguration result;
    result.meshSignature = meshModelSignature(source);
    for (const auto& zone : definitions.cellZones) {
        result.cellZones.push_back({zone.name, zone.physicalTag, zone.cellCount, CellZoneRole::Fluid, result.materialName});
    }
    for (const auto& patch : definitions.boundaryPatches) {
        BoundaryConditionConfiguration configured;
        configured.name = patch.name;
        configured.physicalTag = patch.physicalTag;
        configured.faceCount = patch.faceCount;
        configured.type = patch.suggestedCondition;
        if (source.format == mesh::MeshFormat::OpenFoamPolyMesh) {
            const auto nativePatch = std::find_if(source.boundary_patches.begin(), source.boundary_patches.end(),
                [&](const mesh::BoundaryPatch& item) { return item.name == patch.name; });
            if (nativePatch != source.boundary_patches.end()) configured.meshPatchType = nativePatch->type;
            // A pre-existing empty patch is a geometric constraint, not an
            // ordinary zeroGradient wall. Preserve its type and field intent.
            if (configured.meshPatchType == "empty") {
                configured.velocityCondition = "empty";
                configured.pressureCondition = "empty";
            } else if (configured.meshPatchType == "symmetryPlane") {
                configured.velocityCondition = "symmetry";
                configured.pressureCondition = "symmetry";
            } else if (configured.meshPatchType == "wall") {
                // Keep the geometric polyPatch as 'wall'. The requested ship
                // defaults are field conditions: top/bottom use U=slip, while
                // side/hull and any other native wall use U=noSlip.
                const auto patchName = lower(configured.name);
                const bool slipFarfield = patchName == "top" || patchName == "bottom";
                configured.type = slipFarfield ? BoundaryConditionType::SlipWall
                                                : BoundaryConditionType::NoSlipWall;
                configured.velocityCondition = slipFarfield ? "slip" : "noSlip";
                configured.pressureCondition = "fixedFluxPressure";
            }
        }
        // A wall/symmetry default is stationary. Only velocity-inlet patches
        // receive the convenient 1 m/s starter value; never display a moving
        // wall velocity for a no-slip wall.
        if (configured.type == BoundaryConditionType::VelocityInlet) {
            configured.velocity = {{1.0, 0.0, 0.0}};
        } else {
            configured.velocity = {{0.0, 0.0, 0.0}};
        }
        result.boundaryConditions.push_back(std::move(configured));
    }
    return result;
}

std::vector<std::string> validateEngineeringModelConfiguration(
    const mesh::MeshData& source, const EngineeringModelConfiguration& configuration,
    bool allowExtruded2DEmptyPatch)
{
    std::vector<std::string> errors;
    MeshModelDefinitions definitions;
    try {
        definitions = discoverMeshModelDefinitions(source);
    } catch (const std::exception& error) {
        errors.emplace_back(error.what());
        return errors;
    }

    if (configuration.meshSignature.empty() || configuration.meshSignature != meshModelSignature(source)) {
        errors.emplace_back("The saved engineering setup is bound to a different mesh. Reopen the editor and reassign the current mesh regions and patches.");
    }
    if (!validWord(configuration.materialName)) errors.emplace_back("Fluid material name must be a valid OpenFOAM word (letters, digits, underscore, period or hyphen; it must start with a letter or underscore).");
    if (!finitePositive(configuration.density)) errors.emplace_back("Fluid density must be finite and greater than zero [kg/m³].");
    if (!finitePositive(configuration.dynamicViscosity)) errors.emplace_back("Dynamic viscosity must be finite and greater than zero [Pa·s].");
    if (configuration.turbulenceModel != openfoam::TurbulenceModel::Laminar
        && !openfoam::isRasTurbulenceModel(configuration.turbulenceModel)
        && !openfoam::isLesTurbulenceModel(configuration.turbulenceModel)) {
        errors.emplace_back("Unsupported turbulence model selected.");
    }
    if (configuration.turbulenceWallTreatment == openfoam::TurbulenceWallTreatment::ContinuousSpalding
        && !openfoam::isTwoEquationRasModel(configuration.turbulenceModel)) {
        errors.emplace_back("Continuous Spalding wall treatment is available only for two-equation RANS models (k-epsilon/k-omega); select a two-equation RANS model or standard wall functions.");
    }
    const auto vectorFinite = [](const std::array<double, 3>& v) {
        return finite(v[0]) && finite(v[1]) && finite(v[2]);
    };
    if (!vectorFinite(configuration.initialVelocity)) errors.emplace_back("Initial velocity components must be finite.");
    if (source.topological_dimension == 2 && std::abs(configuration.initialVelocity[2]) > 1.0e-12)
        errors.emplace_back("The imported mesh lies in the XY plane; initial U.z must be zero for a 2D OpenFOAM case.");
    if (!finite(configuration.initialKinematicPressure)) errors.emplace_back("Initial kinematic pressure must be finite.");
    if (configuration.pressureReferenceCell < 0
        || static_cast<std::size_t>(configuration.pressureReferenceCell) >= source.cell_count) {
        errors.emplace_back("Pressure reference cell must be a valid zero-based cell index in the selected mesh.");
    }
    if (!finite(configuration.pressureReferenceValue)) errors.emplace_back("Pressure reference value must be finite.");
    if (openfoam::requiresTurbulenceIntensityInitialization(configuration.turbulenceModel)) {
        if (!finite(configuration.turbulenceIntensity) || configuration.turbulenceIntensity <= 0.0 || configuration.turbulenceIntensity >= 1.0) {
            errors.emplace_back("Turbulence intensity must be between 0 and 1 (exclusive); enter 0.05 for 5%.");
        }
        if (!finitePositive(configuration.turbulenceLengthScale)) errors.emplace_back("Turbulence length scale must be finite and positive [m].");
    }

    std::map<std::string, CellZoneDefinition> actualZones;
    for (const auto& zone : definitions.cellZones) actualZones.emplace(zone.name, zone);
    std::set<std::string> configuredZones;
    for (const auto& zone : configuration.cellZones) {
        if (!validWord(zone.name)) errors.emplace_back("Invalid cell-zone name: " + zone.name);
        if (!configuredZones.insert(zone.name).second) errors.emplace_back("Duplicate cell-zone assignment: " + zone.name);
        const auto actual = actualZones.find(zone.name);
        if (actual == actualZones.end()) {
            errors.emplace_back("Configured cell zone '" + zone.name + "' is not present in the selected mesh.");
        } else {
            if (actual->second.physicalTag != zone.physicalTag || actual->second.cellCount != zone.cellCount) {
                errors.emplace_back("Cell-zone identity/count changed for '" + zone.name + "'; reload the mesh-zone list.");
            }
        }
        if (zone.role != CellZoneRole::Fluid) errors.emplace_back("Assign cell zone '" + zone.name + "' to the Fluid domain; solid/multiphysics zones are outside this incompressible single-fluid milestone.");
        if (zone.materialName != configuration.materialName) errors.emplace_back("Cell zone '" + zone.name + "' must reference the configured fluid material '" + configuration.materialName + "'.");
    }
    for (const auto& actual : actualZones) {
        if (configuredZones.count(actual.first) == 0) errors.emplace_back("Mesh volume region '" + actual.first + "' has no cell-zone assignment.");
    }

    std::map<std::string, BoundaryPatchDefinition> actualPatches;
    for (const auto& patch : definitions.boundaryPatches) actualPatches.emplace(patch.name, patch);
    std::set<std::string> configuredPatches;
    std::size_t inletCount = 0;
    std::size_t outletCount = 0;
    std::size_t wedgePatchCount = 0;
    std::size_t emptyPatchCount = 0;
    for (const auto& patch : configuration.boundaryConditions) {
        if (!validWord(patch.name)) errors.emplace_back("Invalid boundary patch name: " + patch.name);
        if (!configuredPatches.insert(patch.name).second) errors.emplace_back("Duplicate boundary condition assignment: " + patch.name);
        const auto actual = actualPatches.find(patch.name);
        if (actual == actualPatches.end()) {
            errors.emplace_back("Boundary patch '" + patch.name + "' is not present in the selected mesh.");
        } else if (actual->second.physicalTag != patch.physicalTag || actual->second.faceCount != patch.faceCount) {
            errors.emplace_back("Boundary patch identity/face count changed for '" + patch.name + "'; reload the patch list.");
        }
        const bool explicitFields = !patch.velocityCondition.empty() || !patch.pressureCondition.empty();
        if (explicitFields) {
            static const std::set<std::string> velocityConditions{
                "fixedValue", "noSlip", "movingWallVelocity", "slip", "fixedGradient",
                "zeroGradient", "inletOutlet", "pressureInletOutletVelocity", "freestream", "freestreamVelocity",
                "symmetry", "empty", "wedge"};
            static const std::set<std::string> pressureConditions{
                "fixedValue", "zeroGradient", "fixedFluxPressure", "totalPressure",
                "prghPressure", "prghTotalPressure", "inletOutlet", "calculated",
                "symmetry", "empty", "wedge"};
            if (!velocityConditions.count(patch.velocityCondition)) {
                errors.emplace_back("Unsupported Foundation 14 velocity condition '" + patch.velocityCondition + "' on patch '" + patch.name + "'.");
            }
            if (!pressureConditions.count(patch.pressureCondition)) {
                errors.emplace_back("Unsupported Foundation 14 pressure condition '" + patch.pressureCondition + "' on patch '" + patch.name + "'.");
            }
            if (patch.velocityCondition.empty() || patch.pressureCondition.empty()) {
                errors.emplace_back("Both U and p boundary conditions must be assigned independently for patch '" + patch.name + "'.");
            }
            const std::string meshType = patch.meshPatchType.empty() ? defaultMeshPatchType(patch.type) : patch.meshPatchType;
            const bool nativeEmptyPair = source.format == mesh::MeshFormat::OpenFoamPolyMesh
                && actual != actualPatches.end() && meshType == "empty"
                && patch.velocityCondition == "empty" && patch.pressureCondition == "empty";
            const bool emptyPair = (allowExtruded2DEmptyPatch && patch.name == "frontAndBack"
                && meshType == "empty" && patch.velocityCondition == "empty"
                && patch.pressureCondition == "empty") || nativeEmptyPair;
            if (meshType != "patch" && meshType != "wall" && meshType != "symmetryPlane"
                && meshType != "wedge" && !(meshType == "empty" && emptyPair)) {
                errors.emplace_back("Unsupported polyPatch type '" + meshType + "' on patch '" + patch.name + "'. An empty patch is only permitted for the generated frontAndBack pair of an extruded 2D case.");
            }
            if ((patch.velocityCondition == "empty" || patch.pressureCondition == "empty") && !emptyPair) {
                errors.emplace_back("The empty field condition is only valid as a matched U/p pair on the generated frontAndBack empty patch of an extruded 2D case.");
            }
            if (emptyPair) ++emptyPatchCount;
            if (patch.velocityCondition == "prghPressure" || patch.velocityCondition == "prghTotalPressure"
                || patch.pressureCondition == "prghPressure" || patch.pressureCondition == "prghTotalPressure") {
                errors.emplace_back("prghPressure and prghTotalPressure apply to the buoyant p_rgh field, not the kinematic p field used by the incompressibleFluid solver. They cannot be selected for this solver.");
            }
            if (meshType == "wedge") ++wedgePatchCount;
            if (meshType == "symmetryPlane" && (patch.velocityCondition != "symmetry" || patch.pressureCondition != "symmetry")) {
                errors.emplace_back("A symmetryPlane mesh patch must use symmetry for both U and p on patch '" + patch.name + "'.");
            }
            if (meshType == "wedge" && (patch.velocityCondition != "wedge" || patch.pressureCondition != "wedge")) {
                errors.emplace_back("A wedge mesh patch must use wedge for both U and p on patch '" + patch.name + "'.");
            }
            if (meshType != "wall" && (patch.velocityCondition == "noSlip" || patch.velocityCondition == "movingWallVelocity" || patch.velocityCondition == "slip")) {
                errors.emplace_back("Velocity condition '" + patch.velocityCondition + "' requires a wall polyPatch on '" + patch.name + "'.");
            }
            if (meshType == "wall" && patch.velocityCondition == "symmetry") {
                errors.emplace_back("A symmetry velocity condition requires a symmetryPlane mesh patch on '" + patch.name + "'.");
            }
            if (!vectorFinite(patch.velocity)) errors.emplace_back("Velocity value/gradient components must be finite on patch '" + patch.name + "'.");
            if (source.topological_dimension == 2 && std::abs(patch.velocity[2]) > 1.0e-12)
                errors.emplace_back("The imported mesh lies in the XY plane; U.z must be zero on 2D boundary patch '" + patch.name + "'.");
            if (!finite(patch.kinematicPressure)) errors.emplace_back("Pressure value/gradient components must be finite on patch '" + patch.name + "'.");

            // Preserve the legacy role for old project consumers and RANS
            // wall/inlet initialisation while the U/p strings remain the
            // authoritative field-specific selections.
            if (meshType == "wall") {
                if (patch.type != BoundaryConditionType::NoSlipWall) {
                    // Validation does not mutate user state; writers use meshPatchType directly.
                }
            } else if (patch.velocityCondition == "fixedValue" && patch.pressureCondition == "zeroGradient") {
                ++inletCount;
            }
            if (patch.pressureCondition == "fixedValue"
                && patch.velocityCondition == "pressureInletOutletVelocity") ++outletCount;
        } else {
            switch (patch.type) {
            case BoundaryConditionType::VelocityInlet: {
                ++inletCount;
                const auto speed = std::sqrt(patch.velocity[0] * patch.velocity[0]
                    + patch.velocity[1] * patch.velocity[1] + patch.velocity[2] * patch.velocity[2]);
                if (!vectorFinite(patch.velocity) || !finitePositive(speed)) {
                    errors.emplace_back("Velocity inlet '" + patch.name + "' must have finite components and a non-zero velocity magnitude.");
                }
                break;
            }
            case BoundaryConditionType::PressureOutlet:
                ++outletCount;
                if (!finite(patch.kinematicPressure)) errors.emplace_back("Pressure outlet '" + patch.name + "' must have finite kinematic pressure.");
                break;
            case BoundaryConditionType::NoSlipWall:
            case BoundaryConditionType::SlipWall:
            case BoundaryConditionType::Symmetry:
            case BoundaryConditionType::ZeroGradient:
                break;
            case BoundaryConditionType::Unassigned:
                errors.emplace_back("Assign a boundary condition to patch '" + patch.name + "'.");
                break;
            }
        }
    }
    for (const auto& actual : actualPatches) {
        if (configuredPatches.count(actual.first) == 0) errors.emplace_back("Mesh boundary patch '" + actual.first + "' has no boundary-condition assignment.");
    }
    if (wedgePatchCount == 1) {
        errors.emplace_back("A wedge mesh requires a matching pair of wedge boundary patches; one wedge patch alone is not a valid OpenFOAM wedge geometry.");
    }
    if (allowExtruded2DEmptyPatch && emptyPatchCount != 1) {
        errors.emplace_back("An extruded 2D mesh must contain exactly one frontAndBack patch with empty conditions for both U and p.");
    }
    // A sealed domain (all walls and/or symmetry) is a valid incompressible
    // case and must remain eligible for M5 case creation and checkMesh. For a
    // flow-through setup, require the inlet/outlet pair rather than accepting
    // a one-sided opening. The pressure reference cell/value handles the
    // pressure null-space for closed domains.
    if ((inletCount == 0) != (outletCount == 0)) {
        errors.emplace_back("A flow-through configuration must include at least one velocity inlet and one pressure outlet. Closed domains may use wall/symmetry boundaries without an inlet/outlet pair.");
    }
    if (openfoam::requiresTurbulenceIntensityInitialization(configuration.turbulenceModel) && inletCount == 0) {
        errors.emplace_back("RAS initialization requires at least one non-zero velocity-inlet patch to derive k/epsilon/omega initial fields. Use Laminar or an LES model for a closed stationary-wall case.");
    }
    return errors;
}

std::string serializeEngineeringModelConfiguration(const EngineeringModelConfiguration& c)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "format=3\n"
        << "mesh_signature=" << c.meshSignature << '\n'
        << "material_name=" << c.materialName << '\n'
        << "density=" << number(c.density) << '\n'
        << "dynamic_viscosity=" << number(c.dynamicViscosity) << '\n'
        << "turbulence_model=" << turbulenceToken(c.turbulenceModel) << '\n'
        << "turbulence_wall_treatment=" << wallTreatmentToken(c.turbulenceWallTreatment) << '\n'
        << "initial_velocity=" << number(c.initialVelocity[0]) << ',' << number(c.initialVelocity[1]) << ',' << number(c.initialVelocity[2]) << '\n'
        << "initial_kinematic_pressure=" << number(c.initialKinematicPressure) << '\n'
        << "pressure_reference_cell=" << c.pressureReferenceCell << '\n'
        << "pressure_reference_value=" << number(c.pressureReferenceValue) << '\n'
        << "turbulence_intensity=" << number(c.turbulenceIntensity) << '\n'
        << "turbulence_length_scale=" << number(c.turbulenceLengthScale) << '\n'
        << "cell_zone_count=" << c.cellZones.size() << '\n';
    for (std::size_t i = 0; i < c.cellZones.size(); ++i) {
        const auto prefix = "cell_zone." + std::to_string(i) + ".";
        const auto& zone = c.cellZones[i];
        out << prefix << "name=" << zone.name << '\n'
            << prefix << "physical_tag=" << zone.physicalTag << '\n'
            << prefix << "cell_count=" << zone.cellCount << '\n'
            << prefix << "role=" << zoneToken(zone.role) << '\n'
            << prefix << "material_name=" << zone.materialName << '\n';
    }
    out << "boundary_patch_count=" << c.boundaryConditions.size() << '\n';
    for (std::size_t i = 0; i < c.boundaryConditions.size(); ++i) {
        const auto prefix = "boundary_patch." + std::to_string(i) + ".";
        const auto& patch = c.boundaryConditions[i];
        out << prefix << "name=" << patch.name << '\n'
            << prefix << "physical_tag=" << patch.physicalTag << '\n'
            << prefix << "face_count=" << patch.faceCount << '\n'
            << prefix << "type=" << boundaryToken(patch.type) << '\n'
            << prefix << "mesh_patch_type=" << (patch.meshPatchType.empty() ? defaultMeshPatchType(patch.type) : patch.meshPatchType) << '\n'
            << prefix << "velocity_condition=" << (patch.velocityCondition.empty() ? defaultVelocityCondition(patch.type) : patch.velocityCondition) << '\n'
            << prefix << "pressure_condition=" << (patch.pressureCondition.empty() ? defaultPressureCondition(patch.type) : patch.pressureCondition) << '\n'
            << prefix << "velocity=" << number(patch.velocity[0]) << ',' << number(patch.velocity[1]) << ',' << number(patch.velocity[2]) << '\n'
            << prefix << "kinematic_pressure=" << number(patch.kinematicPressure) << '\n';
    }
    return out.str();
}

EngineeringModelConfiguration deserializeEngineeringModelConfiguration(const std::string& serialized)
{
    auto records = parseRecords(serialized);
    const auto format = take(records, "format");
    if (format != "1" && format != "2" && format != "3") throw EngineeringModelSetupError("Unsupported saved engineering-model format version: " + format);
    EngineeringModelConfiguration c;
    c.meshSignature = take(records, "mesh_signature");
    c.materialName = take(records, "material_name");
    c.density = parseDouble(take(records, "density"), "density");
    c.dynamicViscosity = parseDouble(take(records, "dynamic_viscosity"), "dynamic_viscosity");
    c.turbulenceModel = parseTurbulence(take(records, "turbulence_model"));
    if (format == "3") c.turbulenceWallTreatment = parseWallTreatment(take(records, "turbulence_wall_treatment"));
    c.initialVelocity = parseVector(take(records, "initial_velocity"), "initial_velocity");
    c.initialKinematicPressure = parseDouble(take(records, "initial_kinematic_pressure"), "initial_kinematic_pressure");
    const auto pressureCell = parseInteger(take(records, "pressure_reference_cell"), "pressure_reference_cell");
    if (pressureCell < std::numeric_limits<int>::min() || pressureCell > std::numeric_limits<int>::max()) {
        throw EngineeringModelSetupError("Pressure reference cell is outside the supported integer range.");
    }
    c.pressureReferenceCell = static_cast<int>(pressureCell);
    c.pressureReferenceValue = parseDouble(take(records, "pressure_reference_value"), "pressure_reference_value");
    c.turbulenceIntensity = parseDouble(take(records, "turbulence_intensity"), "turbulence_intensity");
    c.turbulenceLengthScale = parseDouble(take(records, "turbulence_length_scale"), "turbulence_length_scale");

    const auto zoneCount = parseSize(take(records, "cell_zone_count"), "cell_zone_count");
    if (zoneCount > 10000) throw EngineeringModelSetupError("Saved engineering model contains an unreasonable number of cell zones.");
    for (std::size_t i = 0; i < zoneCount; ++i) {
        const auto prefix = "cell_zone." + std::to_string(i) + ".";
        CellZoneConfiguration zone;
        zone.name = take(records, prefix + "name");
        const auto tag = parseInteger(take(records, prefix + "physical_tag"), prefix + "physical_tag");
        // Gmsh regions always carry positive physical tags. Native OpenFOAM
        // polyMesh has no Gmsh physical-volume IDs, so zero is the explicit
        // "not applicable" sentinel. Mesh-aware validation still checks the
        // saved identity against the selected mesh before case generation.
        if (tag < 0 || tag > std::numeric_limits<int>::max()) throw EngineeringModelSetupError("Invalid cell-zone physical tag.");
        zone.physicalTag = static_cast<int>(tag);
        zone.cellCount = parseSize(take(records, prefix + "cell_count"), prefix + "cell_count");
        zone.role = parseZoneRole(take(records, prefix + "role"));
        zone.materialName = take(records, prefix + "material_name");
        c.cellZones.push_back(std::move(zone));
    }
    const auto patchCount = parseSize(take(records, "boundary_patch_count"), "boundary_patch_count");
    if (patchCount > 10000) throw EngineeringModelSetupError("Saved engineering model contains an unreasonable number of boundary patches.");
    for (std::size_t i = 0; i < patchCount; ++i) {
        const auto prefix = "boundary_patch." + std::to_string(i) + ".";
        BoundaryConditionConfiguration patch;
        patch.name = take(records, prefix + "name");
        const auto tag = parseInteger(take(records, prefix + "physical_tag"), prefix + "physical_tag");
        // A native OpenFOAM polyPatch is identified by its name and boundary
        // entry, not by a Gmsh physical tag. Keep zero as a valid sentinel in
        // persisted native-mesh projects; Gmsh configurations remain subject
        // to positive-tag checks through mesh-aware identity validation.
        if (tag < 0 || tag > std::numeric_limits<int>::max()) throw EngineeringModelSetupError("Invalid boundary-patch physical tag.");
        patch.physicalTag = static_cast<int>(tag);
        patch.faceCount = parseSize(take(records, prefix + "face_count"), prefix + "face_count");
        patch.type = parseBoundary(take(records, prefix + "type"));
        if (format == "2" || format == "3") {
            patch.meshPatchType = take(records, prefix + "mesh_patch_type");
            patch.velocityCondition = take(records, prefix + "velocity_condition");
            patch.pressureCondition = take(records, prefix + "pressure_condition");
        } else {
            // Version 1 stored one combined role. Expand it to its canonical
            // Foundation field dictionaries without changing the saved intent.
            patch.meshPatchType = defaultMeshPatchType(patch.type);
            patch.velocityCondition = defaultVelocityCondition(patch.type);
            patch.pressureCondition = defaultPressureCondition(patch.type);
        }
        patch.velocity = parseVector(take(records, prefix + "velocity"), prefix + "velocity");
        patch.kinematicPressure = parseDouble(take(records, prefix + "kinematic_pressure"), prefix + "kinematic_pressure");
        c.boundaryConditions.push_back(std::move(patch));
    }
    if (!records.empty()) throw EngineeringModelSetupError("Saved engineering-model data contains unknown keys; refusing to ignore potentially incompatible settings.");
    return c;
}

std::string summarizeEngineeringModelConfiguration(const EngineeringModelConfiguration& c)
{
    const double nu = c.density > 0.0 ? c.dynamicViscosity / c.density : 0.0;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << engineeringTurbulenceModelName(c.turbulenceModel)
        << "; material=" << c.materialName
        << "; rho=" << number(c.density) << " kg/m3"
        << "; mu=" << number(c.dynamicViscosity) << " Pa.s"
        << "; nu=" << number(nu) << " m2/s"
        << "; wall treatment=" << wallTreatmentToken(c.turbulenceWallTreatment)
        << "; cell zones=" << c.cellZones.size()
        << "; boundary patches=" << c.boundaryConditions.size();
    return out.str();
}

} // namespace cfdworkbench::physics
