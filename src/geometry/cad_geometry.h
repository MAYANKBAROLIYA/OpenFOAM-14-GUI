#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace cfdworkbench::geometry {

struct CadPoint {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct CadTriangle {
    std::size_t a = 0;
    std::size_t b = 0;
    std::size_t c = 0;
    int face_id = -1;
    int body_id = -1;
};

struct CadPolyline {
    std::vector<CadPoint> points;
    int edge_id = -1;
};

struct CadFaceInfo {
    int id = -1;
    int body_id = -1;
    std::size_t triangle_count = 0;
    std::string name;
};

struct CadBodyInfo {
    int id = -1;
    std::string name;
    std::vector<int> face_ids;
};

struct CadEdgeInfo {
    int id = -1;
    std::string name;
    bool has_display_polyline = false;
};

struct CadBounds {
    CadPoint minimum;
    CadPoint maximum;
    bool valid = false;

    [[nodiscard]] double diagonal() const noexcept;
};

// The concrete kernel-owned BREP type is deliberately hidden from the public
// model so the application and viewport do not depend on OCCT headers.
class CadGeometryNative;

struct CadGeometryModel {
    std::filesystem::path source_path;
    std::string source_format;
    std::vector<CadPoint> vertices;
    std::vector<CadTriangle> triangles;
    std::vector<CadPolyline> edges;
    std::vector<CadBodyInfo> bodies;
    std::vector<CadFaceInfo> faces;
    std::vector<CadEdgeInfo> edge_info;
    CadBounds bounds;
    std::size_t body_count = 0;
    std::size_t solid_count = 0;
    std::size_t shell_count = 0;
    std::shared_ptr<const CadGeometryNative> native_shape;

    [[nodiscard]] bool empty() const noexcept;
};

struct CadImportOptions {
    // OCCT linear deflection factor. Relative deflection scales with local edge
    // size, avoiding a fixed source-unit tolerance for both mm and m models.
    double linear_deflection = 0.001;
    double angular_deflection_radians = 0.35;
    bool parallel_tessellation = true;
    bool relative_linear_deflection = true;
};

[[nodiscard]] bool cadKernelAvailable() noexcept;
[[nodiscard]] std::string cadKernelVersion();
[[nodiscard]] bool isSupportedCadFile(const std::filesystem::path& file);
[[nodiscard]] std::vector<std::string> supportedCadExtensions();

// Imports and tessellates CAD using OpenCASCADE only. This function never
// launches Gmsh or reads/writes a Gmsh MSH file.
[[nodiscard]] CadGeometryModel importCadGeometry(
    const std::filesystem::path& file,
    const CadImportOptions& options = {});

} // namespace cfdworkbench::geometry
