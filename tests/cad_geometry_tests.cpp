
#include "geometry/cad_geometry.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#ifndef CFDWORKBENCH_SOURCE_DIR
#define CFDWORKBENCH_SOURCE_DIR "."
#endif

namespace {

int failures = 0;
int checks = 0;

void check(bool condition, const std::string& message)
{
    ++checks;
    std::cout << (condition ? "PASS: " : "FAIL: ") << message << '\n';

    if (!condition) {
        ++failures;
    }
}

template <typename Callable>
std::string exceptionMessage(Callable&& callable)
{
    try {
        callable();
    } catch (const std::exception& error) {
        return error.what();
    }

    return {};
}

void checkImportedModel(
    const cfdworkbench::geometry::CadGeometryModel& model,
    std::size_t expectedFaces,
    std::size_t expectedEdges,
    const std::string& label,
    std::size_t expectedBodies = 1)
{
    using namespace cfdworkbench::geometry;

    check(!model.empty(),
          label + " imports and produces display triangles");

    check(model.native_shape != nullptr,
          label + " retains native BREP topology");

    check(model.faces.size() == expectedFaces,
          label + " face count matches fixture expectation");

    check(model.edge_info.size() == expectedEdges,
          label + " unique topological edge count matches fixture expectation");

    check(model.edges.size() == expectedEdges,
          label + " produces a display polyline for every fixture edge");

    check(
        model.bodies.size() == expectedBodies &&
        model.body_count == expectedBodies,
        label + " reports the expected number of topological body components"
    );

    std::size_t bodyFaceTotal = 0;

    for (const auto& body : model.bodies) {
        bodyFaceTotal += body.face_ids.size();
    }

    check(
        bodyFaceTotal == expectedFaces,
        label + " body-to-face membership covers every fixture face"
    );

    for (std::size_t faceId = 0; faceId < model.faces.size(); ++faceId) {
        const auto& face = model.faces[faceId];

        check(
            face.id == static_cast<int>(faceId),
            label + " face IDs are contiguous"
        );

        check(
            face.body_id >= 0 &&
            face.body_id < static_cast<int>(model.bodies.size()),
            label + " face references an existing body"
        );

        if (face.body_id >= 0 &&
            face.body_id < static_cast<int>(model.bodies.size())) {

            const auto& members =
                model.bodies[static_cast<std::size_t>(face.body_id)].face_ids;

            check(
                std::find(members.begin(), members.end(), face.id) != members.end(),
                label + " body membership references the matching face"
            );
        }
    }

    for (const auto& triangle : model.triangles) {
        check(
            triangle.a < model.vertices.size() &&
            triangle.b < model.vertices.size() &&
            triangle.c < model.vertices.size(),
            label + " triangle connectivity is in range"
        );

        check(
            triangle.face_id >= 0 &&
            triangle.face_id < static_cast<int>(model.faces.size()),
            label + " triangle references an existing face"
        );

        check(
            triangle.face_id >= 0 &&
            triangle.face_id < static_cast<int>(model.faces.size()) &&
            triangle.body_id ==
                model.faces[static_cast<std::size_t>(triangle.face_id)].body_id,
            label + " triangle carries the correct face body identity"
        );
    }

    check(
        model.bounds.valid && model.bounds.diagonal() > 0.0,
        label + " produces a finite non-zero bounding box"
    );
}

void checkBoundsExtents(
    const cfdworkbench::geometry::CadBounds& bounds,
    double expectedX,
    double expectedY,
    double expectedZ,
    const std::string& label)
{
    if (!bounds.valid) {
        check(false, label + " bounding box is valid");
        return;
    }

    const double dx = bounds.maximum.x - bounds.minimum.x;
    const double dy = bounds.maximum.y - bounds.minimum.y;
    const double dz = bounds.maximum.z - bounds.minimum.z;

    constexpr double tolerance = 1e-5;

    std::cout << label << " bounding-box extents: ("
              << dx << ", " << dy << ", " << dz << ")\n";

    check(
        std::isfinite(dx) &&
        std::isfinite(dy) &&
        std::isfinite(dz),
        label + " bounding-box extents are finite"
    );

    check(
        std::abs(dx - expectedX) < tolerance,
        label + " X extent matches fixture expectation"
    );

    check(
        std::abs(dy - expectedY) < tolerance,
        label + " Y extent matches fixture expectation"
    );

    check(
        std::abs(dz - expectedZ) < tolerance,
        label + " Z extent matches fixture expectation"
    );
}

} // namespace

int main()
{
    using namespace cfdworkbench::geometry;

    const std::filesystem::path source = CFDWORKBENCH_SOURCE_DIR;

    const auto step =
        source / "tests" / "fixtures" / "cad_unit_box.step";

    const auto iges =
        source / "tests" / "fixtures" / "cad_unit_box.iges";

    const auto brep =
        source / "tests" / "fixtures" / "cad_unit_box.brep";

    const auto stl =
        source / "tests" / "fixtures" / "cad_unit_box.stl";

    const auto twoSolids =
        source / "tests" / "fixtures" / "cad_two_solids.brep";

    // ------------------------------------------------------------
    // CAD file format support
    // ------------------------------------------------------------

    check(isSupportedCadFile(step), "STEP extension is supported");
    check(isSupportedCadFile(iges), "IGES extension is supported");
    check(isSupportedCadFile(brep), "BREP extension is supported");
    check(isSupportedCadFile(stl), "STL extension is supported");

    check(
        isSupportedCadFile(twoSolids),
        "multi-solid BREP fixture extension is supported"
    );

    check(
        isSupportedCadFile("ship.STP"),
        "STEP extension matching is case-insensitive"
    );

    check(
        isSupportedCadFile("part.BREP"),
        "BREP extension matching is case-insensitive"
    );

    check(
        !isSupportedCadFile("mesh.msh"),
        "Gmsh mesh is not treated as CAD geometry"
    );

    check(
        !isSupportedCadFile("script.geo"),
        "Gmsh geometry script is not treated as CAD BREP geometry"
    );

    // ------------------------------------------------------------
    // Bounding-box mathematical contract
    // ------------------------------------------------------------

    const CadBounds boxBounds{
        {0, 0, 0},
        {1, 2, 3},
        true
    };

    check(
        std::abs(boxBounds.diagonal() - std::sqrt(14.0)) < 1e-12,
        "CAD bounding-box diagonal is calculated correctly"
    );

    check(
        CadGeometryModel{}.empty(),
        "default CAD model is explicitly empty"
    );

    // ------------------------------------------------------------
    // Invalid import options and error handling
    // ------------------------------------------------------------

    CadImportOptions invalidOptions;

    invalidOptions.linear_deflection =
        std::numeric_limits<double>::quiet_NaN();

    const auto invalidOptionMessage = exceptionMessage(
        [&] {
            (void)importCadGeometry(step, invalidOptions);
        }
    );

    check(
        invalidOptionMessage.find("deflection values") != std::string::npos,
        "non-finite tessellation settings are rejected before invoking the kernel"
    );

    invalidOptions = {};
    invalidOptions.angular_deflection_radians = 0.0;

    const auto zeroAngleMessage = exceptionMessage(
        [&] {
            (void)importCadGeometry(step, invalidOptions);
        }
    );

    check(
        zeroAngleMessage.find("deflection values") != std::string::npos,
        "zero angular deflection is rejected"
    );

    const auto missingMessage = exceptionMessage(
        [&] {
            (void)importCadGeometry(
                source / "tests" / "fixtures" / "missing.step"
            );
        }
    );

    check(
        missingMessage.find("does not exist") != std::string::npos,
        "missing geometry paths produce an actionable error"
    );

    // ------------------------------------------------------------
    // OpenCASCADE-enabled geometry tests
    // ------------------------------------------------------------

    if (cadKernelAvailable()) {

        // STEP import
        try {
            const CadImportOptions options{
                0.025,
                0.25,
                false,
                true
            };

            const auto stepModel = importCadGeometry(step, options);

            checkImportedModel(
                stepModel,
                6,
                12,
                "STEP box"
            );

            check(
                stepModel.solid_count == 1,
                "STEP box contains one solid"
            );

            // The observed STEP fixture diagonal is approximately
            // sqrt(14), indicating dimensions of 1 x 2 x 3.
            // Verify each dimension independently before checking
            // the diagonal.

            checkBoundsExtents(
                stepModel.bounds,
                1.0,
                2.0,
                3.0,
                "STEP box"
            );

            const double actualDiagonal =
                stepModel.bounds.diagonal();

            std::cout << "STEP bounding-box diagonal: "
                      << actualDiagonal << '\n';

            check(
                std::abs(actualDiagonal - std::sqrt(14.0)) < 1e-5,
                "STEP bounding-box diagonal matches 1 x 2 x 3 fixture"
            );

        } catch (const std::exception& error) {
            check(
                false,
                std::string("STEP fixture import: ") + error.what()
            );
        }

        // IGES import
        try {
            const auto igesModel = importCadGeometry(
                iges,
                CadImportOptions{0.025, 0.25, false, true}
            );

            checkImportedModel(
                igesModel,
                6,
                24,
                "IGES unit box surface compound",
                6
            );

            check(
                igesModel.solid_count == 0,
                "IGES surface compound is not incorrectly reported as a solid"
            );

        } catch (const std::exception& error) {
            check(
                false,
                std::string("IGES fixture import: ") + error.what()
            );
        }

        // BREP import
        try {
            const auto brepModel = importCadGeometry(
                brep,
                CadImportOptions{0.025, 0.25, false, true}
            );

            checkImportedModel(
                brepModel,
                6,
                12,
                "BREP unit box"
            );

            check(
                brepModel.solid_count == 1,
                "BREP unit box contains one solid"
            );

        } catch (const std::exception& error) {
            check(
                false,
                std::string("BREP fixture import: ") + error.what()
            );
        }

        // STL import
        try {
            const auto stlModel = importCadGeometry(
                stl,
                CadImportOptions{0.025, 0.25, false, true}
            );

            checkImportedModel(
                stlModel,
                12,
                18,
                "STL triangulated unit box"
            );

            check(
                stlModel.solid_count == 0,
                "STL faceted surface is not falsely classified as an analytic solid"
            );

        } catch (const std::exception& error) {
            check(
                false,
                std::string("STL fixture import: ") + error.what()
            );
        }

        // Multi-solid BREP import
        try {
            const auto twoSolidsModel = importCadGeometry(
                twoSolids,
                CadImportOptions{0.025, 0.25, false, true}
            );

            checkImportedModel(
                twoSolidsModel,
                12,
                24,
                "multi-solid BREP compound",
                2
            );

            check(
                twoSolidsModel.solid_count == 2,
                "multi-solid BREP preserves both independent solids"
            );

        } catch (const std::exception& error) {
            check(
                false,
                std::string("multi-solid BREP fixture import: ") + error.what()
            );
        }

    } else {

        // --------------------------------------------------------
        // OpenCASCADE-disabled build
        // --------------------------------------------------------

        check(
            true,
            "CAD kernel is explicitly reported unavailable in this build"
        );

        const auto missingKernelMessage = exceptionMessage(
            [&] {
                (void)importCadGeometry(step);
            }
        );

        check(
            missingKernelMessage.find("without OpenCASCADE") !=
                std::string::npos,
            "missing OCCT produces a clear dependency diagnostic"
        );
    }

    // ------------------------------------------------------------
    // Final test summary
    // ------------------------------------------------------------

    std::cout
        << (cadKernelAvailable() ? "OCCT-enabled" : "OCCT-disabled")
        << " CAD geometry tests: "
        << (failures == 0 ? "PASS" : "FAIL")
        << " ("
        << (checks - failures)
        << "/"
        << checks
        << " checks passed)\n";

    return failures == 0 ? 0 : 1;
}
