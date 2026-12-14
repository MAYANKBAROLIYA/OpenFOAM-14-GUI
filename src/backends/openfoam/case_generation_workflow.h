#pragma once

#include "backends/openfoam/three_d_case_generator.h"
#include "backends/openfoam/post_processing.h"
#include "core/project_simulation_setup.h"
#include "physics/multiphase_model.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace cfdworkbench::openfoam {

// Project-level request passed from the GUI to the case-generation backend.
// The mesh has already completed its source-specific preparation (for example,
// Gmsh 2D extrusion or blockMesh/snappyHexMesh). From this boundary onward,
// mesh origin must not select a different physics/configuration workflow.
struct CaseGenerationRequest {
    ThreeDCaseConfiguration common;
    physics::PhysicsModelKind physicsModel = physics::PhysicsModelKind::SinglePhase;
    physics::MultiphaseModelConfiguration multiphase;
    double eulerianReferencePressure = 101325.0;
    // Project-owned optional function-object configuration. The workflow
    // installs it after the model-specific case serializer has produced a
    // complete native case, so every mesh source follows the same path.
    core::ProjectSimulationSetup projectSetup;
};

struct CaseGenerationWorkflowResult {
    std::filesystem::path caseDirectory;
    std::filesystem::path retainedBackup;
    std::vector<std::filesystem::path> filesWritten;
    double kinematicViscosity = 0.0;
    // Optional monitor dictionaries must not invalidate an otherwise good
    // solver case. A non-empty warning is reported to the user by the GUI.
    std::string postProcessingWarning;
};


// A normalized, validated snapshot ready to be persisted before generation.
// Keeping this result in the backend prevents each GUI mesh-origin branch from
// reimplementing the same mesh, project-settings and monitor-patch checks.
struct CaseGenerationPreparation {
    core::ProjectSimulationSetup projectSetup;
    std::vector<std::string> issues;

    [[nodiscard]] bool valid() const noexcept { return issues.empty(); }
};

class CaseGenerationWorkflowError final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// One validated dispatch boundary for Foundation 14 case creation. The
// model-specific serializers remain separate so their distinct native files
// are explicit, but callers no longer need to know which generator to invoke.
class CaseGenerationWorkflow final {
public:
    [[nodiscard]] static std::vector<std::string> validate(
        const mesh::MeshData& preparedMesh,
        const CaseGenerationRequest& request);

    // Complete pre-generation validation in one place. The returned project
    // snapshot includes the dialog's full controlDict/fvSchemes/fvSolution and
    // decomposition choices, while retaining project-only monitor settings.
    // The caller persists this snapshot only after valid() returns true.
    [[nodiscard]] static CaseGenerationPreparation prepare(
        const mesh::MeshData& preparedMesh,
        const CaseGenerationRequest& request,
        const core::ProjectSimulationSetup& savedProjectSetup);

    // The case setup dialog can make changes to controls that are already
    // stored in project metadata. Merge every generated-case control back into
    // the project snapshot so a save/reopen reflects exactly what was written.
    // Monitor selections and other project-only fields are intentionally kept.
    [[nodiscard]] static core::ProjectSimulationSetup synchronizeProjectSetup(
        const core::ProjectSimulationSetup& savedProjectSetup,
        const ThreeDCaseConfiguration& generatedCase);

    // Monitor patch names are topology-bound just like engineering BCs. Check
    // them before creating any case files so a stale patch selection cannot
    // leave a partially configured simulation case.
    [[nodiscard]] static std::vector<std::string> validateMonitorPatchSelections(
        const core::ProjectSimulationSetup& projectSetup,
        const physics::EngineeringModelConfiguration& engineeringModel);

    [[nodiscard]] static bool hasPostProcessingConfiguration(
        const core::ProjectSimulationSetup& projectSetup) noexcept;

    // Build the Foundation 14 function-object request from the saved project
    // settings and selected physics model. This keeps VOF/Eulerian field names
    // and force-field conventions out of the GUI and identical for all mesh
    // source adapters.
    [[nodiscard]] static OpenFoamPostProcessingSetup makePostProcessingSetup(
        const core::ProjectSimulationSetup& projectSetup,
        physics::PhysicsModelKind physicsModel,
        const physics::MultiphaseModelConfiguration& multiphase);

    [[nodiscard]] CaseGenerationWorkflowResult generate(
        const mesh::MeshData& preparedMesh,
        const CaseGenerationRequest& request) const;
};

} // namespace cfdworkbench::openfoam
