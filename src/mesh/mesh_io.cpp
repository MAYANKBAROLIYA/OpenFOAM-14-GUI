#include "mesh/mesh_io.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace cfdworkbench::mesh {
namespace {

struct ElementInfo { int dimension; int node_count; int corner_count; };

ElementInfo elementInfo(int type)
{
    // Gmsh element catalogue subset covering the common first- and
    // second-order line, triangle, quadrilateral, tetrahedron, hexahedron,
    // prism and pyramid elements. Rendering uses corner nodes only.
    switch (type) {
    case 1: return {1, 2, 2};       // 2-node line
    case 2: return {2, 3, 3};       // 3-node triangle
    case 3: return {2, 4, 4};       // 4-node quadrangle
    case 4: return {3, 4, 4};       // 4-node tetrahedron
    case 5: return {3, 8, 8};       // 8-node hexahedron
    case 6: return {3, 6, 6};       // 6-node prism
    case 7: return {3, 5, 5};       // 5-node pyramid
    case 8: return {1, 3, 2};       // 3-node second-order line
    case 9: return {2, 6, 3};       // 6-node second-order triangle
    case 10: return {2, 9, 4};      // 9-node second-order quadrangle
    case 11: return {3, 10, 4};     // 10-node second-order tetrahedron
    case 12: return {3, 27, 8};     // 27-node second-order hexahedron
    case 13: return {3, 18, 6};     // 18-node second-order prism
    case 14: return {3, 14, 5};     // 14-node second-order pyramid
    case 15: return {0, 1, 1};
    case 16: return {2, 8, 4};      // 8-node second-order quadrangle
    case 17: return {3, 20, 8};     // 20-node second-order hexahedron
    case 18: return {3, 15, 6};     // 15-node second-order prism
    case 19: return {3, 13, 5};     // 13-node second-order pyramid
    case 20: return {2, 9, 3};
    case 21: return {2, 10, 3};
    case 22: return {2, 12, 3};
    case 23: return {2, 15, 3};
    case 24: return {2, 15, 3};
    case 25: return {2, 21, 3};
    case 26: return {1, 4, 2};
    case 27: return {1, 5, 2};
    case 28: return {1, 6, 2};
    case 29: return {3, 20, 4};
    case 30: return {3, 35, 4};
    case 31: return {3, 56, 4};
    case 92: return {3, 64, 8};
    case 93: return {3, 125, 8};
    default: throw std::runtime_error("Unsupported Gmsh element type " + std::to_string(type) + ". Export linear/standard elements or extend the element catalogue.");
    }
}

std::string readText(const std::filesystem::path& file)
{
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open mesh file: " + file.string());
    std::ostringstream contents;
    contents << input.rdbuf();
    if (!input.good() && !input.eof()) throw std::runtime_error("Failed while reading mesh file: " + file.string());
    return contents.str();
}

std::map<std::string, std::string> sectionsOf(const std::string& text)
{
    std::map<std::string, std::string> sections;
    std::istringstream stream(text);
    std::string line;
    std::string active;
    std::ostringstream body;
    bool firstLine = true;
    while (std::getline(stream, line)) {
        // Gmsh on Windows commonly writes CRLF line endings. std::getline()
        // removes '\n' but leaves the '\r', which previously prevented
        // section terminators such as "$EndMeshFormat" from matching. That
        // made a valid Windows-generated MSH file look as if it had no
        // $MeshFormat section. Also accept an optional UTF-8 BOM at the start.
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (firstLine) {
            firstLine = false;
            if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
        }

        if (!line.empty() && line.front() == '$' && line.rfind("$End", 0) != 0) {
            active = line.substr(1);
            body.str({}); body.clear();
        } else if (!active.empty() && line == "$End" + active) {
            sections[active] = body.str();
            active.clear();
        } else if (!active.empty()) {
            body << line << '\n';
        }
    }
    return sections;
}

std::string requireSection(const std::map<std::string, std::string>& sections, const std::string& name)
{
    const auto found = sections.find(name);
    if (found == sections.end()) throw std::runtime_error("Gmsh file is missing the $" + name + " section.");
    return found->second;
}

std::vector<std::string> tokensOf(std::string_view text)
{
    std::string cleaned;
    cleaned.reserve(text.size());
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            i = text.find('\n', i);
            if (i == std::string_view::npos) break;
        } else if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            const auto end = text.find("*/", i + 2);
            if (end == std::string_view::npos) throw std::runtime_error("Unterminated block comment in OpenFOAM mesh file.");
            i = end + 2;
        } else {
            cleaned.push_back(text[i++]);
        }
    }
    std::vector<std::string> tokens;
    std::string token;
    auto flush = [&]() { if (!token.empty()) { tokens.push_back(token); token.clear(); } };
    for (char ch : cleaned) {
        if (ch == '(' || ch == ')' || ch == '{' || ch == '}' || ch == ';') {
            flush(); tokens.emplace_back(1, ch);
        } else if (std::isspace(static_cast<unsigned char>(ch))) flush();
        else token.push_back(ch);
    }
    flush();
    return tokens;
}

std::size_t parseSize(const std::string& token, const std::string& what)
{
    try {
        std::size_t consumed = 0;
        const auto value = std::stoull(token, &consumed);
        if (consumed != token.size()) throw std::invalid_argument("trailing");
        return static_cast<std::size_t>(value);
    } catch (...) { throw std::runtime_error("Invalid " + what + " value: " + token); }
}

long long parseSigned(const std::string& token, const std::string& what)
{
    try {
        std::size_t consumed = 0;
        const auto value = std::stoll(token, &consumed);
        if (consumed != token.size()) throw std::invalid_argument("trailing");
        return value;
    } catch (...) { throw std::runtime_error("Invalid " + what + " value: " + token); }
}

double parseDouble(const std::string& token, const std::string& what)
{
    try {
        std::size_t consumed = 0;
        const double value = std::stod(token, &consumed);
        if (consumed != token.size() || !std::isfinite(value)) throw std::invalid_argument("not finite");
        return value;
    } catch (...) { throw std::runtime_error("Invalid " + what + " value: " + token); }
}

std::pair<int, int> dimTagKey(int dim, int tag) { return {dim, tag}; }

std::vector<int> elementPhysicalTags(const MeshElement& element)
{
    if (!element.physical_tags.empty()) return element.physical_tags;
    return element.physical_tag > 0 ? std::vector<int>{element.physical_tag} : std::vector<int>{};
}

void populateGmshPhysicalPatches(
    MeshData& mesh,
    const std::map<std::pair<int, int>, std::string>& physicalNames)
{
    const int patchDimension = mesh.topological_dimension - 1;
    std::map<std::pair<int, int>, std::size_t> patchCounts;
    std::map<std::pair<int, int>, std::set<int>> patchEntities;
    std::map<std::pair<int, int>, std::size_t> groupCounts;
    std::map<std::pair<int, int>, std::set<int>> groupEntities;
    for (const auto& element : mesh.elements) {
        for (const int tag : elementPhysicalTags(element)) {
            if (tag <= 0) continue;
            const auto key = dimTagKey(element.dimension, tag);
            ++groupCounts[key];
            if (element.entity_tag > 0) groupEntities[key].insert(element.entity_tag);
            if (element.dimension == patchDimension) {
                ++patchCounts[key];
                if (element.entity_tag > 0) patchEntities[key].insert(element.entity_tag);
            }
        }
    }

    mesh.physical_groups.clear();
    for (const auto& [key, count] : groupCounts) {
        const auto name = physicalNames.find(key);
        PhysicalGroup group;
        group.name = name == physicalNames.end()
            ? "PhysicalGroup_" + std::to_string(key.second) : name->second;
        group.dimension = key.first;
        group.physical_tag = key.second;
        group.element_count = count;
        const auto entities = groupEntities.find(key);
        if (entities != groupEntities.end()) group.entity_tags.assign(entities->second.begin(), entities->second.end());
        mesh.physical_groups.push_back(std::move(group));
    }

    mesh.boundary_patches.clear();
    for (const auto& [key, count] : patchCounts) {
        const auto name = physicalNames.find(key);
        BoundaryPatch patch;
        patch.name = name == physicalNames.end()
            ? "PhysicalGroup_" + std::to_string(key.second) : name->second;
        patch.type = "gmshPhysicalGroup";
        patch.face_count = count;
        patch.physical_tag = key.second;
        patch.dimension = key.first;
        const auto entities = patchEntities.find(key);
        if (entities != patchEntities.end()) patch.entity_tags.assign(entities->second.begin(), entities->second.end());
        mesh.boundary_patches.push_back(std::move(patch));
    }
}

std::vector<std::vector<std::size_t>> localCellFaces(int gmshType)
{
    // Node indices follow the Gmsh element ordering. High-order variants use
    // the corner nodes retained by the reader, so these faces reconstruct the
    // linear corner topology (not curved high-order face geometry).
    switch (gmshType) {
    case 4: case 11: case 29: case 30: case 31: // tetrahedra
        return {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}};
    case 5: case 12: case 17: case 92: case 93: // hexahedra
        return {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    case 6: case 13: case 18: // prisms
        return {{0, 2, 1}, {3, 4, 5}, {0, 1, 4, 3},
                {1, 2, 5, 4}, {2, 0, 3, 5}};
    case 7: case 14: case 19: // pyramids
        return {{0, 3, 2, 1}, {0, 1, 4}, {1, 2, 4},
                {2, 3, 4}, {3, 0, 4}};
    default:
        return {};
    }
}

std::vector<std::size_t> canonicalFaceKey(const std::vector<std::size_t>& nodes)
{
    auto key = nodes;
    std::sort(key.begin(), key.end());
    return key;
}

std::size_t surfaceCornerCount(int gmshType)
{
    // Gmsh surface element ordering always starts with the corner vertices;
    // midside/interior nodes follow. Match explicit physical faces against the
    // linear corner topology reconstructed from their adjacent volume cells.
    switch (gmshType) {
    case 2: case 9: case 20: case 21: case 22: case 23: case 24: case 25:
        return 3; // triangle family, linear and higher order
    case 3: case 10: case 16:
        return 4; // quadrangle family, linear and higher order
    default:
        return 0;
    }
}

void reconstructGmshVolumeFaces(MeshData& mesh, std::vector<std::string>& warnings)
{
    if (mesh.topological_dimension != 3) return;

    std::map<std::vector<std::size_t>, std::size_t> faceByKey;
    std::size_t cellOrdinal = 0;
    for (const auto& element : mesh.elements) {
        if (element.dimension != 3) continue;
        const auto localFaces = localCellFaces(element.gmsh_type);
        if (localFaces.empty()) {
            warnings.push_back("A 3D Gmsh element type has no supported face topology: " +
                                std::to_string(element.gmsh_type) + ". Its faces cannot be reconstructed for viewport display.");
            ++cellOrdinal;
            continue;
        }
        for (const auto& localFace : localFaces) {
            std::vector<std::size_t> nodes;
            nodes.reserve(localFace.size());
            bool valid = true;
            for (const auto localIndex : localFace) {
                if (localIndex >= element.point_indices.size()) { valid = false; break; }
                const auto pointIndex = element.point_indices[localIndex];
                if (pointIndex >= mesh.points.size()) { valid = false; break; }
                nodes.push_back(pointIndex);
            }
            if (!valid) {
                warnings.push_back("A volume element has incomplete or invalid corner connectivity; some faces were skipped.");
                continue;
            }
            const auto key = canonicalFaceKey(nodes);
            const auto found = faceByKey.find(key);
            if (found == faceByKey.end()) {
                MeshFace face;
                face.point_indices = std::move(nodes);
                face.owner = static_cast<int>(cellOrdinal);
                const auto index = mesh.faces.size();
                mesh.faces.push_back(std::move(face));
                faceByKey.emplace(key, index);
            } else {
                auto& face = mesh.faces[found->second];
                ++face.incidence_count;
                if (face.neighbour < 0) {
                    face.neighbour = static_cast<int>(cellOrdinal);
                } else {
                    warnings.push_back("A non-manifold volume face is shared by more than two cells.");
                }
            }
        }
        ++cellOrdinal;
    }

    std::map<int, int> patchIndexByTag;
    for (std::size_t i = 0; i < mesh.boundary_patches.size(); ++i) {
        patchIndexByTag.emplace(mesh.boundary_patches[i].physical_tag, static_cast<int>(i));
    }
    std::size_t unmatchedSurfaceElements = 0;
    for (const auto& element : mesh.elements) {
        if (element.dimension != 2) continue;
        const std::size_t cornerCount = surfaceCornerCount(element.gmsh_type);
        if (cornerCount == 0 || element.point_indices.size() < cornerCount) {
            warnings.push_back("A physical surface element has an unsupported or incomplete corner-node layout; its patch could not be associated with a volume face.");
            ++unmatchedSurfaceElements;
            continue;
        }
        const std::vector<std::size_t> corners(element.point_indices.begin(),
                                               element.point_indices.begin() + static_cast<std::ptrdiff_t>(cornerCount));
        const auto key = canonicalFaceKey(corners);
        const auto found = faceByKey.find(key);
        if (found == faceByKey.end()) {
            ++unmatchedSurfaceElements;
            continue;
        }
        auto& face = mesh.faces[found->second];
        for (const int physicalTag : elementPhysicalTags(element)) {
            const auto patch = patchIndexByTag.find(physicalTag);
            if (patch == patchIndexByTag.end()) continue;
            if (std::find(face.patch_indices.begin(), face.patch_indices.end(), patch->second) == face.patch_indices.end()) {
                face.patch_indices.push_back(patch->second);
            }
        }
        if (!face.patch_indices.empty()) face.patch_index = face.patch_indices.front();
    }
    if (unmatchedSurfaceElements > 0) {
        warnings.push_back(std::to_string(unmatchedSurfaceElements) +
            " 2D physical surface element(s) did not match a reconstructed volume-cell face. Check mesh conformity and entity definitions.");
    }
}

double tetrahedronVolume(const Point3D& a, const Point3D& b, const Point3D& c, const Point3D& d)
{
    const double ax = b.x - a.x, ay = b.y - a.y, az = b.z - a.z;
    const double bx = c.x - a.x, by = c.y - a.y, bz = c.z - a.z;
    const double cx = d.x - a.x, cy = d.y - a.y, cz = d.z - a.z;
    const double crossX = by * cz - bz * cy;
    const double crossY = bz * cx - bx * cz;
    const double crossZ = bx * cy - by * cx;
    return std::abs(ax * crossX + ay * crossY + az * crossZ) / 6.0;
}

double linearCornerCellVolume(const MeshData& mesh, const MeshElement& element)
{
    const auto& n = element.point_indices;
    const auto point = [&](std::size_t i) -> const Point3D& { return mesh.points.at(n.at(i)); };
    const auto tet = [&](std::size_t a, std::size_t b, std::size_t c, std::size_t d) {
        return tetrahedronVolume(point(a), point(b), point(c), point(d));
    };
    switch (element.gmsh_type) {
    case 4: case 11: case 29: case 30: case 31:
        return n.size() >= 4 ? tet(0, 1, 2, 3) : 0.0;
    case 5: case 12: case 17: case 92: case 93:
        if (n.size() < 8) return 0.0;
        return tet(0,1,2,6) + tet(0,2,3,6) + tet(0,3,7,6)
             + tet(0,7,4,6) + tet(0,4,5,6) + tet(0,5,1,6);
    case 6: case 13: case 18:
        if (n.size() < 6) return 0.0;
        return tet(0,1,2,3) + tet(1,2,4,3) + tet(2,4,5,3);
    case 7: case 14: case 19:
        if (n.size() < 5) return 0.0;
        return tet(0,1,2,4) + tet(0,2,3,4);
    default:
        return 0.0;
    }
}

MeshLoadResult parseGmsh22(const std::map<std::string, std::string>& sections,
                           const std::filesystem::path& source)
{
    MeshLoadResult result;
    result.mesh.format = MeshFormat::Gmsh22;
    result.mesh.source_path = source;
    std::map<std::pair<int, int>, std::string> physicalNames;
    if (const auto it = sections.find("PhysicalNames"); it != sections.end()) {
        std::istringstream input(it->second);
        std::size_t count = 0; input >> count;
        for (std::size_t i = 0; i < count; ++i) {
            int dim = 0, tag = 0; std::string name;
            if (!(input >> dim >> tag >> std::quoted(name))) throw std::runtime_error("Malformed Gmsh 2.2 PhysicalNames section.");
            physicalNames[dimTagKey(dim, tag)] = name;
        }
    }



std::unordered_map<long long, std::size_t> pointByTag;
{
    std::istringstream input(requireSection(sections, "Nodes"));

    std::size_t count = 0;
    if (!(input >> count)) {
        throw std::runtime_error("Malformed Gmsh 2.2 Nodes section.");
    }

    if (count > 100000000ULL) {
        throw std::runtime_error("Gmsh node count exceeds safety limit.");
    }

    result.mesh.points.reserve(count);
    pointByTag.reserve(count);

    for (std::size_t i = 0; i < count; ++i) {
        long long tag = 0;
        Point3D point;

        if (!(input >> tag >> point.x >> point.y >> point.z)) {
            throw std::runtime_error("Truncated Gmsh 2.2 node list.");
        }

        if (tag <= 0) {
            throw std::runtime_error("Invalid Gmsh 2.2 node tag.");
        }

        if (!std::isfinite(point.x) ||
            !std::isfinite(point.y) ||
            !std::isfinite(point.z)) {
            throw std::runtime_error("Gmsh node has non-finite coordinates.");
        }

        const std::size_t pointIndex = result.mesh.points.size();

        if (!pointByTag.emplace(tag, pointIndex).second) {
            throw std::runtime_error("Duplicate Gmsh 2.2 node tag.");
        }

        result.mesh.points.push_back(point);
    }
}

    {
        std::istringstream input(requireSection(sections, "Elements"));
        std::size_t count = 0;
        if (!(input >> count)) throw std::runtime_error("Malformed Gmsh 2.2 Elements section.");
        if (count > 200000000ULL) throw std::runtime_error("Gmsh element count exceeds safety limit.");
        result.mesh.elements.reserve(count);
        std::set<long long> elementTags;
        for (std::size_t i = 0; i < count; ++i) {
            long long tag = 0; int type = 0; std::size_t tagCount = 0;
            if (!(input >> tag >> type >> tagCount)) throw std::runtime_error("Truncated Gmsh 2.2 element list.");
            if (!elementTags.insert(tag).second) throw std::runtime_error("Duplicate Gmsh element tag.");
            if (tagCount > 64) throw std::runtime_error("Gmsh element has an unreasonable number of tags.");
            std::vector<int> tags(tagCount);
            for (auto& item : tags) if (!(input >> item)) throw std::runtime_error("Truncated Gmsh element tags.");
            const ElementInfo info = elementInfo(type);
            MeshElement element;
            element.gmsh_type = type;
            element.dimension = info.dimension;
            element.physical_tag = tags.empty() ? 0 : tags.front();
            element.entity_tag = tags.size() > 1 ? tags[1] : 0;
            if (element.physical_tag > 0) element.physical_tags.push_back(element.physical_tag);
            if (const auto name = physicalNames.find(dimTagKey(info.dimension, element.physical_tag)); name != physicalNames.end()) {
                element.physical_name = name->second;
                element.physical_names.push_back(name->second);
            }
            element.point_indices.reserve(static_cast<std::size_t>(info.node_count));
            for (int node = 0; node < info.node_count; ++node) {
                long long nodeTag = 0;
                if (!(input >> nodeTag)) throw std::runtime_error("Truncated Gmsh element connectivity.");
                const auto point = pointByTag.find(nodeTag);
                if (point == pointByTag.end()) throw std::runtime_error("Gmsh element references an unknown node tag.");
                if (node < info.corner_count) element.point_indices.push_back(point->second);
            }
            result.mesh.topological_dimension = std::max(result.mesh.topological_dimension, info.dimension);
            result.mesh.elements.push_back(std::move(element));
        }
    }
    result.mesh.cell_count = static_cast<std::size_t>(std::count_if(result.mesh.elements.begin(), result.mesh.elements.end(), [&](const MeshElement& e) { return e.dimension == result.mesh.topological_dimension; }));
    populateGmshPhysicalPatches(result.mesh, physicalNames);
    return result;
}

MeshLoadResult parseGmsh41(const std::map<std::string, std::string>& sections,
                           const std::filesystem::path& source)
{
    MeshLoadResult result;
    result.mesh.format = MeshFormat::Gmsh41;
    result.mesh.source_path = source;
    std::map<std::pair<int, int>, std::string> physicalNames;
    if (const auto it = sections.find("PhysicalNames"); it != sections.end()) {
        std::istringstream input(it->second);
        std::size_t count = 0; input >> count;
        for (std::size_t i = 0; i < count; ++i) {
            int dim = 0, tag = 0; std::string name;
            if (!(input >> dim >> tag >> std::quoted(name))) throw std::runtime_error("Malformed Gmsh 4.1 PhysicalNames section.");
            physicalNames[dimTagKey(dim, tag)] = name;
        }
    }
    std::map<std::pair<int, int>, std::vector<int>> entityPhysical;
    {
        std::istringstream input(requireSection(sections, "Entities"));
        std::array<std::size_t, 4> counts{};
        for (auto& count : counts) if (!(input >> count)) throw std::runtime_error("Malformed Gmsh 4.1 Entities header.");
        for (int dim = 0; dim < 4; ++dim) {
            for (std::size_t i = 0; i < counts[static_cast<std::size_t>(dim)]; ++i) {
                int tag = 0; input >> tag;
                double ignored = 0.0;
                const int boundsCount = dim == 0 ? 3 : 6;
                for (int b = 0; b < boundsCount; ++b) if (!(input >> ignored)) throw std::runtime_error("Malformed Gmsh entity bounding box.");
                std::size_t physicalCount = 0;
                if (!(input >> physicalCount)) throw std::runtime_error("Malformed Gmsh entity physical tag count.");
                if (physicalCount > 1024) throw std::runtime_error("Gmsh entity has an unreasonable number of physical groups.");
                std::vector<int> physicalTags;
                physicalTags.reserve(physicalCount);
                for (std::size_t p = 0; p < physicalCount; ++p) {
                    int physical = 0; if (!(input >> physical)) throw std::runtime_error("Malformed Gmsh entity physical tags.");
                    if (physical > 0 && std::find(physicalTags.begin(), physicalTags.end(), physical) == physicalTags.end()) {
                        physicalTags.push_back(physical);
                    }
                }
                if (dim > 0) {
                    std::size_t boundaryCount = 0; if (!(input >> boundaryCount)) throw std::runtime_error("Malformed Gmsh entity boundary count.");
                    for (std::size_t b = 0; b < boundaryCount; ++b) { int ignoredTag = 0; if (!(input >> ignoredTag)) throw std::runtime_error("Malformed Gmsh entity boundary tags."); }
                }
                if (!physicalTags.empty()) {
                    if (!entityPhysical.emplace(dimTagKey(dim, tag), std::move(physicalTags)).second)
                        throw std::runtime_error("Duplicate Gmsh 4.1 entity tag.");
                }
            }
        }
    }

std::unordered_map<long long, std::size_t> pointByTag;
{
    std::istringstream input(requireSection(sections, "Nodes"));

    std::size_t blocks = 0;
    std::size_t total = 0;
    long long minTag = 0;
    long long maxTag = 0;

    if (!(input >> blocks >> total >> minTag >> maxTag)) {
        throw std::runtime_error("Malformed Gmsh 4.1 Nodes header.");
    }

    if (total > 100000000ULL) {
        throw std::runtime_error("Gmsh node count exceeds safety limit.");
    }

    if (blocks > 100000000ULL) {
        throw std::runtime_error("Gmsh node block count exceeds safety limit.");
    }

    result.mesh.points.reserve(total);
    pointByTag.reserve(total);

    std::size_t pointIndex = 0;
    long long actualMinTag = std::numeric_limits<long long>::max();
    long long actualMaxTag = std::numeric_limits<long long>::min();

    // Gmsh 4.1 node blocks are stored sequentially:
    // block header -> all node tags -> all coordinates.
    for (std::size_t b = 0; b < blocks; ++b) {
        int entityDim = 0;
        int entityTag = 0;
        int parametric = 0;
        std::size_t blockCount = 0;

        if (!(input >> entityDim >> entityTag
                    >> parametric >> blockCount)) {
            throw std::runtime_error(
                "Malformed Gmsh 4.1 node block header.");
        }

        (void)entityTag;

        if (entityDim < 0 || entityDim > 3) {
            throw std::runtime_error(
                "Invalid Gmsh 4.1 node entity dimension.");
        }

        if (parametric != 0 && parametric != 1) {
            throw std::runtime_error(
                "Invalid Gmsh 4.1 parametric node flag.");
        }

        if (pointIndex > total ||
            blockCount > total - pointIndex) {
            throw std::runtime_error(
                "Gmsh 4.1 node block exceeds declared total node count.");
        }

        std::vector<long long> blockTags(blockCount);

        // Read this block's tags first.
        for (auto& tag : blockTags) {
            if (!(input >> tag)) {
                throw std::runtime_error(
                    "Truncated Gmsh 4.1 node tags.");
            }

            if (tag <= 0) {
                throw std::runtime_error(
                    "Invalid Gmsh 4.1 node tag.");
            }

            if (pointByTag.find(tag) != pointByTag.end()) {
                throw std::runtime_error(
                    "Duplicate Gmsh 4.1 node tag.");
            }
        }

        // Then read the coordinates for those tags.
        for (const auto tag : blockTags) {
            Point3D point;

            if (!(input >> point.x >> point.y >> point.z)) {
                throw std::runtime_error(
                    "Truncated Gmsh 4.1 node coordinates.");
            }

            if (parametric != 0) {
                for (int p = 0; p < entityDim; ++p) {
                    double parametricCoordinate = 0.0;

                    if (!(input >> parametricCoordinate) ||
                        !std::isfinite(parametricCoordinate)) {
                        throw std::runtime_error(
                            "Truncated or invalid Gmsh parametric node coordinates.");
                    }
                }
            }

            if (!std::isfinite(point.x) ||
                !std::isfinite(point.y) ||
                !std::isfinite(point.z)) {
                throw std::runtime_error(
                    "Gmsh node has non-finite coordinates.");
            }

            if (!pointByTag.emplace(tag, pointIndex).second) {
                throw std::runtime_error(
                    "Duplicate Gmsh 4.1 node tag.");
            }

            actualMinTag = std::min(actualMinTag, tag);
            actualMaxTag = std::max(actualMaxTag, tag);

            result.mesh.points.push_back(point);
            ++pointIndex;
        }
    }

    if (pointIndex != total) {
        throw std::runtime_error(
            "Gmsh 4.1 node count does not match its block data.");
    }

    if (total > 0 &&
        (actualMinTag != minTag || actualMaxTag != maxTag)) {
        throw std::runtime_error(
            "Gmsh 4.1 node tag range does not match its header.");
    }
}

    {
        std::istringstream input(requireSection(sections, "Elements"));
        std::size_t blocks = 0, total = 0; long long minTag = 0, maxTag = 0;
        if (!(input >> blocks >> total >> minTag >> maxTag)) throw std::runtime_error("Malformed Gmsh 4.1 Elements header.");
        (void)minTag; (void)maxTag;
        if (total > 200000000ULL) throw std::runtime_error("Gmsh element count exceeds safety limit.");
        result.mesh.elements.reserve(total);
        std::set<long long> elementTags;
        for (std::size_t b = 0; b < blocks; ++b) {
            int entityDim = 0, entityTag = 0, type = 0; std::size_t blockCount = 0;
            if (!(input >> entityDim >> entityTag >> type >> blockCount)) throw std::runtime_error("Malformed Gmsh 4.1 element block header.");
            const ElementInfo info = elementInfo(type);
            if (info.dimension != entityDim) throw std::runtime_error("Gmsh 4.1 element dimension does not match its block.");
            std::vector<int> physicalTags;
            if (const auto group = entityPhysical.find(dimTagKey(entityDim, entityTag)); group != entityPhysical.end()) physicalTags = group->second;
            for (std::size_t e = 0; e < blockCount; ++e) {
                long long elementTag = 0; if (!(input >> elementTag)) throw std::runtime_error("Truncated Gmsh 4.1 element tags.");
                if (!elementTags.insert(elementTag).second) throw std::runtime_error("Duplicate Gmsh 4.1 element tag.");
                MeshElement element; element.gmsh_type = type; element.dimension = entityDim;
                element.entity_tag = entityTag;
                element.physical_tags = physicalTags;
                element.physical_tag = physicalTags.empty() ? 0 : physicalTags.front();
                for (const int physicalTag : physicalTags) {
                    if (const auto name = physicalNames.find(dimTagKey(entityDim, physicalTag)); name != physicalNames.end()) {
                        element.physical_names.push_back(name->second);
                    }
                }
                if (!element.physical_names.empty()) element.physical_name = element.physical_names.front();
                for (int n = 0; n < info.node_count; ++n) {
                    long long nodeTag = 0; if (!(input >> nodeTag)) throw std::runtime_error("Truncated Gmsh 4.1 element connectivity.");
                    const auto point = pointByTag.find(nodeTag);
                    if (point == pointByTag.end()) throw std::runtime_error("Gmsh element references an unknown node tag.");
                    if (n < info.corner_count) element.point_indices.push_back(point->second);
                }
                result.mesh.elements.push_back(std::move(element));
                result.mesh.topological_dimension = std::max(result.mesh.topological_dimension, entityDim);
            }
        }
        if (result.mesh.elements.size() != total) throw std::runtime_error("Gmsh 4.1 element count does not match its block data.");
    }
    result.mesh.cell_count = static_cast<std::size_t>(std::count_if(result.mesh.elements.begin(), result.mesh.elements.end(), [&](const MeshElement& e) { return e.dimension == result.mesh.topological_dimension; }));
    populateGmshPhysicalPatches(result.mesh, physicalNames);
    return result;
}

std::string foamPayload(const std::string& text)
{
    const auto marker = text.find("FoamFile");
    if (marker == std::string::npos) return text;
    const auto open = text.find('{', marker);
    if (open == std::string::npos) throw std::runtime_error("Malformed OpenFOAM FoamFile header.");
    int depth = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        if (text[i] == '{') ++depth;
        else if (text[i] == '}' && --depth == 0) return text.substr(i + 1);
    }
    throw std::runtime_error("Unterminated OpenFOAM FoamFile header.");
}

std::vector<std::string> foamTokens(const std::filesystem::path& file)
{
    return tokensOf(foamPayload(readText(file)));
}

void expectToken(const std::vector<std::string>& t, std::size_t& i, const std::string& expected, const std::string& file)
{
    if (i >= t.size() || t[i] != expected) throw std::runtime_error("Expected '" + expected + "' while parsing " + file + ".");
    ++i;
}

MeshLoadResult parseFoam(const std::filesystem::path& directory)
{
    MeshLoadResult result;
    result.mesh.format = MeshFormat::OpenFoamPolyMesh;
    result.mesh.source_path = directory;
    const auto pointsFile = directory / "points";
    const auto facesFile = directory / "faces";
    const auto ownerFile = directory / "owner";
    const auto neighbourFile = directory / "neighbour";
    const auto boundaryFile = directory / "boundary";

    {
        const auto t = foamTokens(pointsFile); std::size_t i = 0;
        if (t.empty()) throw std::runtime_error("OpenFOAM points file is empty.");
        const auto count = parseSize(t[i++], "point count");
        expectToken(t, i, "(", "points");
        if (count > 100000000ULL) throw std::runtime_error("OpenFOAM point count exceeds safety limit.");
        result.mesh.points.reserve(count);
        for (std::size_t p = 0; p < count; ++p) {
            expectToken(t, i, "(", "points");
            if (i + 2 >= t.size()) throw std::runtime_error("Truncated OpenFOAM point list.");
            Point3D point{parseDouble(t[i++], "point x"), parseDouble(t[i++], "point y"), parseDouble(t[i++], "point z")};
            expectToken(t, i, ")", "points"); result.mesh.points.push_back(point);
        }
        expectToken(t, i, ")", "points");
    }
    {
        const auto t = foamTokens(facesFile); std::size_t i = 0;
        if (t.empty()) throw std::runtime_error("OpenFOAM faces file is empty.");
        const auto count = parseSize(t[i++], "face count"); expectToken(t, i, "(", "faces");
        if (count > 200000000ULL) throw std::runtime_error("OpenFOAM face count exceeds safety limit.");
        result.mesh.faces.reserve(count);
        for (std::size_t f = 0; f < count; ++f) {
            if (i >= t.size()) throw std::runtime_error("Truncated OpenFOAM face list.");
            const auto vertices = parseSize(t[i++], "face vertex count"); expectToken(t, i, "(", "faces");
            if (vertices < 3 || vertices > 1000000ULL) throw std::runtime_error("Invalid OpenFOAM face vertex count.");
            MeshFace face; face.point_indices.reserve(vertices);
            for (std::size_t p = 0; p < vertices; ++p) {
                if (i >= t.size()) throw std::runtime_error("Truncated OpenFOAM face connectivity.");
                face.point_indices.push_back(parseSize(t[i++], "face point index"));
            }
            expectToken(t, i, ")", "faces"); result.mesh.faces.push_back(std::move(face));
        }
        expectToken(t, i, ")", "faces");
    }
    auto readLabels = [&](const std::filesystem::path& file, const std::string& what) {
        const auto t = foamTokens(file); std::size_t i = 0;
        if (t.empty()) throw std::runtime_error("OpenFOAM " + what + " file is empty.");
        const auto count = parseSize(t[i++], what + " count"); expectToken(t, i, "(", what);
        std::vector<long long> values; values.reserve(count);
        for (std::size_t n = 0; n < count; ++n) { if (i >= t.size()) throw std::runtime_error("Truncated OpenFOAM " + what + " list."); values.push_back(parseSigned(t[i++], what + " label")); }
        expectToken(t, i, ")", what); return values;
    };
    const auto owners = readLabels(ownerFile, "owner");
    const auto neighbours = readLabels(neighbourFile, "neighbour");
    if (owners.size() != result.mesh.faces.size()) throw std::runtime_error("OpenFOAM owner count does not match faces count.");
    if (neighbours.size() > owners.size()) throw std::runtime_error("OpenFOAM neighbour count exceeds faces count.");
    for (std::size_t f = 0; f < owners.size(); ++f) {
        if (owners[f] < 0 || static_cast<unsigned long long>(owners[f]) > 100000000ULL) throw std::runtime_error("Invalid OpenFOAM owner label.");
        result.mesh.faces[f].owner = static_cast<int>(owners[f]);
        if (f < neighbours.size()) {
            if (neighbours[f] < 0 || static_cast<unsigned long long>(neighbours[f]) > 100000000ULL) throw std::runtime_error("Invalid OpenFOAM neighbour label.");
            result.mesh.faces[f].neighbour = static_cast<int>(neighbours[f]);
        }
    }
    {
        const auto t = foamTokens(boundaryFile); std::size_t i = 0;
        if (t.empty()) throw std::runtime_error("OpenFOAM boundary file is empty.");
        const auto count = parseSize(t[i++], "boundary patch count"); expectToken(t, i, "(", "boundary");
        for (std::size_t p = 0; p < count; ++p) {
            if (i >= t.size()) throw std::runtime_error("Truncated OpenFOAM boundary patch list.");
            BoundaryPatch patch; patch.name = t[i++]; expectToken(t, i, "{", "boundary");
            while (i < t.size() && t[i] != "}") {
                const std::string key = t[i++];
                if (i >= t.size()) throw std::runtime_error("Truncated OpenFOAM boundary patch property.");
                if (key == "type") {
                    patch.type = t[i++]; if (i < t.size() && t[i] == ";") ++i;
                } else if (key == "nFaces" || key == "startFace") {
                    const auto value = parseSize(t[i++], key);
                    if (key == "nFaces") patch.face_count = value; else patch.start_face = value;
                    if (i < t.size() && t[i] == ";") ++i;
                } else if (t[i] == "{") {
                    ++i; int depth = 1;
                    while (i < t.size() && depth > 0) { if (t[i] == "{") ++depth; else if (t[i] == "}") --depth; ++i; }
                } else {
                    // Ignore supported OpenFOAM metadata such as inGroups and
                    // neighbourPatch while preserving balanced dictionary data.
                    while (i < t.size() && t[i] != ";" && t[i] != "}") ++i;
                    if (i < t.size() && t[i] == ";") ++i;
                }
            }
            expectToken(t, i, "}", "boundary");
            result.mesh.boundary_patches.push_back(std::move(patch));
        }
        expectToken(t, i, ")", "boundary");
    }
    for (std::size_t p = 0; p < result.mesh.boundary_patches.size(); ++p) {
        const auto& patch = result.mesh.boundary_patches[p];
        if (patch.start_face > result.mesh.faces.size() || patch.face_count > result.mesh.faces.size() - patch.start_face) throw std::runtime_error("OpenFOAM patch range is outside the faces list: " + patch.name);
        if (patch.start_face < neighbours.size()) throw std::runtime_error("OpenFOAM boundary patch overlaps the internal-face range: " + patch.name);
        for (std::size_t f = patch.start_face; f < patch.start_face + patch.face_count; ++f) {
            if (result.mesh.faces[f].patch_index >= 0) throw std::runtime_error("OpenFOAM boundary patch ranges overlap at face " + std::to_string(f));
            result.mesh.faces[f].patch_index = static_cast<int>(p);
        }
    }
    result.mesh.cell_count = 0;
    for (const auto label : owners) result.mesh.cell_count = std::max(result.mesh.cell_count, static_cast<std::size_t>(label + 1));
    for (const auto label : neighbours) result.mesh.cell_count = std::max(result.mesh.cell_count, static_cast<std::size_t>(label + 1));
    result.mesh.topological_dimension = 3;
    return result;
}

} // namespace

MeshLoadResult readGmsh(const std::filesystem::path& file)
{
    const std::string fileText = readText(file);
    const auto sections = sectionsOf(fileText);
    if (sections.find("MeshFormat") == sections.end()) {
        std::string sample;
        const std::size_t sampleLength = std::min<std::size_t>(fileText.size(), 100);
        for (std::size_t i = 0; i < sampleLength; ++i) {
            const unsigned char ch = static_cast<unsigned char>(fileText[i]);
            if (ch == '\r') sample += "\\r";
            else if (ch == '\n') sample += "\\n";
            else if (ch == '\t') sample += "\\t";
            else if (std::isprint(ch)) sample.push_back(static_cast<char>(ch));
            else sample.push_back('.');
        }
        throw std::runtime_error("Gmsh file is missing the $MeshFormat section: " + file.string() +
            " (" + std::to_string(fileText.size()) + " bytes). First bytes: [" + sample +
            "]. The file may not be an MSH output; inspect the Gmsh process output and selected output path.");
    }
    const auto format = requireSection(sections, "MeshFormat");
    std::istringstream formatStream(format);
    double version = 0.0; int binary = 1, dataSize = 0;
    if (!(formatStream >> version >> binary >> dataSize)) throw std::runtime_error("Malformed Gmsh MeshFormat section.");
    if (binary != 0) throw std::runtime_error("Binary Gmsh meshes are not supported. Re-export as ASCII with Gmsh -setnumber Mesh.Binary 0 (do not use the -bin switch).");
    (void)dataSize;
    MeshLoadResult result;
    if (std::abs(version - 2.2) < 0.01) result = parseGmsh22(sections, file);
    else if (version >= 4.0 && version < 5.0) result = parseGmsh41(sections, file);
    else throw std::runtime_error("Unsupported Gmsh format version " + std::to_string(version) + ". Supported versions: ASCII 2.2 and 4.x (tested 4.1).");
    reconstructGmshVolumeFaces(result.mesh, result.warnings);
    result.statistics = analyse(result.mesh);
    if (result.statistics.invalid_connectivity > 0) result.warnings.push_back("Mesh contains point indices outside the points list.");
    if (result.statistics.degenerate_faces > 0) result.warnings.push_back("Mesh contains zero/near-zero area elements; inspect the mesh before solving.");
    if (result.statistics.degenerate_cells > 0) result.warnings.push_back("Mesh contains zero/near-zero volume cells; inspect the mesh before solving.");
    if (result.statistics.non_manifold_faces > 0) result.warnings.push_back("Mesh contains non-manifold volume faces shared by more than two cells.");
    if (result.statistics.unassigned_boundary_faces > 0) result.warnings.push_back("Some reconstructed external volume faces have no physical boundary group.");
    return result;
}

MeshLoadResult readOpenFoamPolyMesh(const std::filesystem::path& polyMeshDirectory)
{
    if (!std::filesystem::is_directory(polyMeshDirectory)) throw std::runtime_error("Select the OpenFOAM constant/polyMesh directory.");
    for (const char* required : {"points", "faces", "owner", "neighbour", "boundary"}) {
        if (!std::filesystem::is_regular_file(polyMeshDirectory / required)) throw std::runtime_error("OpenFOAM polyMesh is missing required file: " + std::string(required));
    }
    for (const char* required : {"points", "faces", "owner", "neighbour", "boundary"}) {
        const std::string header = readText(polyMeshDirectory / required);
        const auto formatPosition = header.find("format");
        if (formatPosition != std::string::npos) {
            const auto asciiPosition = header.find("ascii", formatPosition);
            const auto binaryPosition = header.find("binary", formatPosition);
            if (binaryPosition != std::string::npos && (asciiPosition == std::string::npos || binaryPosition < asciiPosition)) {
                throw std::runtime_error("Binary OpenFOAM polyMesh files are not supported. Write the mesh in ASCII format before importing.");
            }
        }
    }
    auto result = parseFoam(polyMeshDirectory);
    result.statistics = analyse(result.mesh);
    if (result.statistics.invalid_connectivity > 0) result.warnings.push_back("Mesh contains point indices outside the points list.");
    if (result.statistics.degenerate_faces > 0) result.warnings.push_back("Mesh contains zero/near-zero area faces; run OpenFOAM checkMesh for authoritative diagnostics.");
    return result;
}

MeshStatistics analyse(const MeshData& mesh)
{
    MeshStatistics stats;
    stats.points = mesh.points.size(); stats.elements = mesh.elements.size(); stats.cells = mesh.cell_count;
    stats.faces = mesh.faces.empty() ? static_cast<std::size_t>(std::count_if(mesh.elements.begin(), mesh.elements.end(), [&](const MeshElement& e) { return e.dimension == mesh.topological_dimension - 1; })) : mesh.faces.size();
    stats.boundary_patches = mesh.boundary_patches.size();
    stats.physical_domain_groups = static_cast<std::size_t>(std::count_if(
        mesh.physical_groups.begin(), mesh.physical_groups.end(), [&](const PhysicalGroup& group) {
            return group.dimension == mesh.topological_dimension;
        }));
    stats.unassigned_boundary_elements = static_cast<std::size_t>(std::count_if(
        mesh.elements.begin(), mesh.elements.end(), [&](const MeshElement& element) {
            return element.dimension == mesh.topological_dimension - 1 && elementPhysicalTags(element).empty();
        }));
    stats.internal_faces = mesh.faces.empty() ? 0 : static_cast<std::size_t>(std::count_if(mesh.faces.begin(), mesh.faces.end(), [](const MeshFace& f) { return f.neighbour >= 0; }));
    stats.boundary_faces = mesh.faces.empty() ? stats.faces : mesh.faces.size() - stats.internal_faces;
    stats.non_manifold_faces = static_cast<std::size_t>(std::count_if(mesh.faces.begin(), mesh.faces.end(), [](const MeshFace& face) { return face.incidence_count > 2; }));
    stats.unassigned_boundary_faces = static_cast<std::size_t>(std::count_if(mesh.faces.begin(), mesh.faces.end(), [](const MeshFace& face) {
        return face.neighbour < 0 && face.patch_indices.empty() && face.patch_index < 0;
    }));
    stats.ambiguous_boundary_faces = static_cast<std::size_t>(std::count_if(mesh.faces.begin(), mesh.faces.end(), [](const MeshFace& face) {
        return face.neighbour < 0 && face.patch_indices.size() > 1;
    }));
    if (mesh.topological_dimension == 3) {
        std::set<int> volumePhysicalTags;
        for (const auto& element : mesh.elements) {
            if (element.dimension != 3) continue;
            const auto tags = elementPhysicalTags(element);
            if (tags.empty()) ++stats.unassigned_volume_cells;
            for (const int tag : tags) if (tag > 0) volumePhysicalTags.insert(tag);
        }
        stats.physical_volume_groups = volumePhysicalTags.size();
        for (const auto& element : mesh.elements) {
            if (element.dimension != 3) continue;
            switch (element.gmsh_type) {
            case 4: case 11: case 29: case 30: case 31: ++stats.tetrahedra; break;
            case 5: case 12: case 17: case 92: case 93: ++stats.hexahedra; break;
            case 6: case 13: case 18: ++stats.prisms; break;
            case 7: case 14: case 19: ++stats.pyramids; break;
            default: break;
            }
            bool valid = !element.point_indices.empty();
            double maxEdgeSquared = 0.0;
            for (const auto index : element.point_indices) if (index >= mesh.points.size()) valid = false;
            if (!valid) { ++stats.degenerate_cells; continue; }
            for (std::size_t i = 0; i < element.point_indices.size(); ++i) {
                const auto& a = mesh.points[element.point_indices[i]];
                for (std::size_t j = i + 1; j < element.point_indices.size(); ++j) {
                    const auto& b = mesh.points[element.point_indices[j]];
                    const double dx = b.x-a.x, dy = b.y-a.y, dz = b.z-a.z;
                    maxEdgeSquared = std::max(maxEdgeSquared, dx*dx + dy*dy + dz*dz);
                }
            }
            const double volume = linearCornerCellVolume(mesh, element);
            const double tolerance = std::pow(std::sqrt(maxEdgeSquared), 3.0) * 1e-12;
            if (!std::isfinite(volume) || volume <= tolerance) {
                ++stats.degenerate_cells;
                continue;
            }
            if (stats.minimum_cell_volume == 0.0 || volume < stats.minimum_cell_volume) stats.minimum_cell_volume = volume;
            stats.maximum_cell_volume = std::max(stats.maximum_cell_volume, volume);
        }
    }
    if (mesh.points.empty()) return stats;
    stats.bounds_min = stats.bounds_max = mesh.points.front();
    for (const auto& p : mesh.points) {
        stats.bounds_min.x = std::min(stats.bounds_min.x, p.x); stats.bounds_min.y = std::min(stats.bounds_min.y, p.y); stats.bounds_min.z = std::min(stats.bounds_min.z, p.z);
        stats.bounds_max.x = std::max(stats.bounds_max.x, p.x); stats.bounds_max.y = std::max(stats.bounds_max.y, p.y); stats.bounds_max.z = std::max(stats.bounds_max.z, p.z);
    }
    std::set<std::pair<std::size_t, std::size_t>> edges;
    auto addPolygon = [&](const std::vector<std::size_t>& indices) {
        if (indices.size() < 2) return;
        for (std::size_t i = 0; i < indices.size(); ++i) {
            const auto a = indices[i], b = indices[(i + 1) % indices.size()];
            if (a >= mesh.points.size() || b >= mesh.points.size()) { ++stats.invalid_connectivity; continue; }
            edges.emplace(std::min(a, b), std::max(a, b));
        }
        if (indices.size() >= 3) {
            Point3D areaVector{};
            const auto& origin = mesh.points[indices[0] < mesh.points.size() ? indices[0] : 0];
            double maximumEdgeSquared = 0.0;
            for (std::size_t i = 0; i < indices.size(); ++i) {
                if (indices[i] >= mesh.points.size() || indices[(i + 1) % indices.size()] >= mesh.points.size()) continue;
                const auto& a = mesh.points[indices[i]];
                const auto& b = mesh.points[indices[(i + 1) % indices.size()]];
                const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                maximumEdgeSquared = std::max(maximumEdgeSquared, dx * dx + dy * dy + dz * dz);
            }
            for (std::size_t i = 1; i + 1 < indices.size(); ++i) {
                if (indices[i] >= mesh.points.size() || indices[i + 1] >= mesh.points.size() || indices[0] >= mesh.points.size()) { ++stats.invalid_connectivity; return; }
                const auto& b = mesh.points[indices[i]]; const auto& c = mesh.points[indices[i + 1]];
                const double ux = b.x - origin.x, uy = b.y - origin.y, uz = b.z - origin.z;
                const double vx = c.x - origin.x, vy = c.y - origin.y, vz = c.z - origin.z;
                areaVector.x += uy * vz - uz * vy; areaVector.y += uz * vx - ux * vz; areaVector.z += ux * vy - uy * vx;
            }
            const double doubledArea = std::sqrt(areaVector.x * areaVector.x + areaVector.y * areaVector.y + areaVector.z * areaVector.z);
            if (maximumEdgeSquared == 0.0 || doubledArea <= maximumEdgeSquared * 1e-12) ++stats.degenerate_faces;
        }
    };
    if (!mesh.faces.empty()) {
        for (const auto& face : mesh.faces) addPolygon(face.point_indices);
    } else {
        // For volume Gmsh meshes, draw/check the boundary surface elements,
        // not the volume-cell node list as though it were a polygon.
        const int surfaceDimension = mesh.topological_dimension == 3 ? 2 : mesh.topological_dimension;
        for (const auto& element : mesh.elements) {
            if (element.dimension == surfaceDimension || element.dimension == surfaceDimension - 1) addPolygon(element.point_indices);
        }
    }
    stats.edges = edges.size();
    for (const auto& edge : edges) {
        const auto& a = mesh.points[edge.first]; const auto& b = mesh.points[edge.second];
        const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (stats.minimum_edge_length == 0.0 || length < stats.minimum_edge_length) stats.minimum_edge_length = length;
        stats.maximum_edge_length = std::max(stats.maximum_edge_length, length);
    }
    return stats;
}

std::string formatName(MeshFormat format)
{
    switch (format) {
    case MeshFormat::Gmsh22: return "Gmsh 2.2 ASCII";
    case MeshFormat::Gmsh41: return "Gmsh 4.x ASCII";
    case MeshFormat::OpenFoamPolyMesh: return "OpenFOAM polyMesh ASCII";
    }
    return "Unknown";
}

} // namespace cfdworkbench::mesh
