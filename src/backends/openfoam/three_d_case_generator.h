#pragma once

#include "backends/openfoam/case_generator.h"
#include "mesh/mesh_io.h"
#include "physics/engineering_model_setup.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

// In the Foundation 14 incompressibleFluid module, steady cases use SIMPLE.
// PISO-style transient settings are emitted using the PIMPLE dictionary with
// one outer corrector, not a separate legacy PISO block.
enum class PressureVelocityCoupling {
    Automatic,
    SIMPLE,
    PISO,
    PIMPLE
};

// Common simulation-case configuration for any prepared 3D mesh. Gmsh input
// retains its source MSH for gmshToFoam conversion; an imported native polyMesh
// is copied directly. The source field is intentionally format-neutral.
struct ThreeDCaseConfiguration {
    std::string caseName = "ImportedMesh3D";
    std::filesystem::path targetDirectory;
    // Required for Gmsh-backed generation; native polyMesh uses meshData.source_path.
    std::filesystem::path sourceMeshPath;
    physics::EngineeringModelConfiguration engineeringModel;
    CaseTimeMode timeMode = CaseTimeMode::Steady;
    PressureVelocityCoupling pressureVelocityCoupling = PressureVelocityCoupling::Automatic;
    // system/controlDict
    std::string startFrom = "startTime";
    double startTime = 0.0;
    std::string stopAt = "endTime";
    double endTime = 1000.0;       // steady pseudo-iterations or transient seconds
    double deltaT = 1.0;
    std::string writeControl = "timeStep";
    unsigned writeInterval = 50; // legacy integer alias
    double writeIntervalValue = 50.0;
    unsigned purgeWrite = 0;
    std::string writeFormat = "ascii";
    unsigned writePrecision = 8;
    bool writeCompression = false;
    std::string timeFormat = "general";
    unsigned timePrecision = 8;
    bool runTimeModifiable = true;
    bool adjustTimeStep = false;
    double maxCo = 0.8;

    // system/fvSolution linear-solver controls
    std::string pSolver = "GAMG";
    std::string pSmoother = "GaussSeidel";
    double pTolerance = 1.0e-8;
    double pRelTol = 0.05;
    unsigned pMaxIter = 1000;
    double pFinalTolerance = 1.0e-8;
    double pFinalRelTol = 0.0;
    std::string uSolver = "smoothSolver";
    std::string uSmoother = "symGaussSeidel";
    double uTolerance = 1.0e-8;
    double uRelTol = 0.1;
    unsigned uMaxIter = 1000;
    double uFinalTolerance = 1.0e-8;
    double uFinalRelTol = 0.0;
    double pResidualControl = 1.0e-4;
    double uResidualControl = 1.0e-5;
    double pRelaxation = 0.3;
    double uRelaxation = 0.7;
    unsigned nCorrectors = 2;
    unsigned nOuterCorrectors = 2;
    unsigned nNonOrthogonalCorrectors = 0;
    bool parallelProcessingEnabled = false;
    std::string decomposeParDictionary;
    // Empty selections retain the solver-mode defaults. Explicit choices are
    // written verbatim after validation as Foundation 14 fvSchemes entries.
    std::string ddtScheme;
    std::string d2dt2Scheme = "Euler";
    std::string gradientScheme;
    std::string convectionScheme;       // vector momentum term div(phi,U)
    std::string turbulenceConvectionScheme; // scalar RAS terms div(phi,k/epsilon/omega)
    std::string laplacianScheme;
    std::string interpolationScheme;
    std::string surfaceNormalGradientScheme;
    std::string wallDistanceMethod;      // wallDist method for RAS models
    // True only when an imported planar 2D mesh has been extruded by one
    // cell through its thickness. In that case frontAndBack must be empty.
    bool extrudedTwoDimensional = false;
};

struct ThreeDCaseGenerationResult {
    std::filesystem::path caseDirectory;
    std::vector<std::filesystem::path> filesWritten;
    double kinematicViscosity = 0.0;
    TurbulenceInitialValues turbulenceValues;
};

class ThreeDCaseGenerationError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class ThreeDCaseGenerator final {
public:
    [[nodiscard]] static std::vector<std::string> validateConfiguration(
        const mesh::MeshData& mesh, const ThreeDCaseConfiguration& configuration);

    [[nodiscard]] ThreeDCaseGenerationResult generate(
        const mesh::MeshData& mesh, const ThreeDCaseConfiguration& configuration) const;

    // Refreshes only the case-local M5 conversion helper from the current
    // application version. Call immediately before running conversion so
    // existing cases do not keep executing stale scripts generated earlier.
    static void refreshConversionScript(const std::filesystem::path& caseDirectory);

    // Structural checks are deliberately distinct from an OpenFOAM parser or
    // checkMesh run. They verify generated files before mesh conversion.
    [[nodiscard]] static std::vector<std::string> validateGeneratedCase(
        const std::filesystem::path& caseDirectory);

    // Checks a Foundation polyMesh against the saved Engineering Model.
    // Gmsh-origin cases require reconstructed physical cellZones; native
    // ShipMesher/OpenFOAM cases may omit Gmsh zones when none were configured.
    [[nodiscard]] static std::vector<std::string> validateConvertedMesh(
        const std::filesystem::path& caseDirectory,
        const physics::EngineeringModelConfiguration& engineeringModel,
        bool allowGeneratedEmptyFrontAndBack = false,
        bool requirePhysicalCellZones = true);
};

} // namespace cfdworkbench::openfoam
