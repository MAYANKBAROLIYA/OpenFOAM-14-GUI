#include "backends/openfoam/case_generation_workflow.h"

#include "backends/openfoam/eulerian_case_generator.h"
#include "backends/openfoam/vof_case_generator.h"

#include <sstream>
#include <array>
#include <cmath>
#include <set>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

std::string modelLabel(physics::PhysicsModelKind model)
{
    switch (model) {
    case physics::PhysicsModelKind::SinglePhase: return "single-phase incompressible";
    case physics::PhysicsModelKind::VOF: return "VOF";
    case physics::PhysicsModelKind::Eulerian: return "Eulerian multiphase";
    }
    return "unknown";
}

bool parseFiniteVector(const std::string& text, std::array<double, 3>& result)
{
    std::istringstream values(text);
    if (!(values >> result[0] >> result[1] >> result[2])) return false;
    values >> std::ws;
    return values.eof() && std::isfinite(result[0])
        && std::isfinite(result[1]) && std::isfinite(result[2]);
}

void configureForceFields(
    OpenFoamPostProcessingSetup& monitor,
    const core::ProjectSimulationSetup& project,
    physics::PhysicsModelKind model,
    const physics::MultiphaseModelConfiguration& multiphase)
{
    std::istringstream patchWords(project.force_patches);
    std::string patch;
    while (patchWords >> patch) monitor.force_patches.push_back(patch);
    if (monitor.force_patches.empty())
        throw std::invalid_argument("Drag/lift monitoring is enabled, but no hull force patches were selected.");

    if (!parseFiniteVector(project.drag_direction, monitor.drag_direction)
        || !parseFiniteVector(project.lift_direction, monitor.lift_direction)
        || !parseFiniteVector(project.pitch_axis, monitor.pitch_axis)
        || !parseFiniteVector(project.centre_of_rotation, monitor.centre_of_rotation))
        throw std::invalid_argument("Invalid force-coefficient direction or centre-of-rotation vector.");

    monitor.reference_velocity = project.reference_velocity;
    monitor.reference_length = project.reference_length;
    monitor.reference_area = project.reference_area;
    monitor.reference_density = project.reference_density;

    if (model == physics::PhysicsModelKind::SinglePhase || multiphase.phases.empty()) return;

    const auto& forcePhase = multiphase.phases.front();
    monitor.force_phase = forcePhase.name;
    // Foundation 14's multiphase forces object integrates static p. Using p
    // retains the hydrostatic rho*gh contribution in the hull resultant.
    monitor.force_pressure_field = "p";
    if (model == physics::PhysicsModelKind::VOF) {
        monitor.force_velocity_field = "U";
        monitor.force_density_field = "rho";
    } else {
        monitor.force_velocity_field = "U." + forcePhase.name;
        monitor.force_density_field = "rho." + forcePhase.name;
    }
    monitor.reference_density = forcePhase.density;
}

} // namespace

std::vector<std::string> CaseGenerationWorkflow::validate(
    const mesh::MeshData& preparedMesh,
    const CaseGenerationRequest& request)
{
    // The common generator owns validation of the shared case controls and
    // mesh-to-patch contract. Multiphase validators add only model-specific
    // requirements (phase fields, interactions and solver constraints).
    switch (request.physicsModel) {
    case physics::PhysicsModelKind::SinglePhase:
        return ThreeDCaseGenerator::validateConfiguration(preparedMesh, request.common);
    case physics::PhysicsModelKind::VOF: {
        VofCaseConfiguration modelRequest;
        modelRequest.baseCase = request.common;
        modelRequest.multiphase = request.multiphase;
        return VofCaseGenerator::validateConfiguration(preparedMesh, modelRequest);
    }
    case physics::PhysicsModelKind::Eulerian: {
        EulerianCaseConfiguration modelRequest;
        modelRequest.baseCase = request.common;
        modelRequest.multiphase = request.multiphase;
        modelRequest.referencePressure = request.eulerianReferencePressure;
        return EulerianCaseGenerator::validateConfiguration(preparedMesh, modelRequest);
    }
    }
    return {"The project contains an unsupported physics model selection."};
}

core::ProjectSimulationSetup CaseGenerationWorkflow::synchronizeProjectSetup(
    const core::ProjectSimulationSetup& savedProjectSetup,
    const ThreeDCaseConfiguration& generatedCase)
{
    auto setup = savedProjectSetup;
    setup.time_mode = generatedCase.timeMode == CaseTimeMode::Steady ? "steady" : "transient";
    switch (generatedCase.pressureVelocityCoupling) {
    case PressureVelocityCoupling::SIMPLE: setup.pressure_velocity_coupling = "SIMPLE"; break;
    case PressureVelocityCoupling::PISO: setup.pressure_velocity_coupling = "PISO"; break;
    case PressureVelocityCoupling::PIMPLE: setup.pressure_velocity_coupling = "PIMPLE"; break;
    case PressureVelocityCoupling::Automatic:
        setup.pressure_velocity_coupling = generatedCase.timeMode == CaseTimeMode::Steady
            ? "SIMPLE" : "PIMPLE";
        break;
    }

    // fvSchemes selections.
    setup.ddt_scheme = generatedCase.ddtScheme.empty()
        ? (setup.time_mode == "steady" ? "steadyState" : "Euler") : generatedCase.ddtScheme;
    setup.d2dt2_scheme = generatedCase.d2dt2Scheme.empty() ? "Euler" : generatedCase.d2dt2Scheme;
    setup.gradient_scheme = generatedCase.gradientScheme;
    setup.convection_scheme = generatedCase.convectionScheme;
    setup.turbulence_convection_scheme = generatedCase.turbulenceConvectionScheme;
    setup.laplacian_scheme = generatedCase.laplacianScheme;
    setup.interpolation_scheme = generatedCase.interpolationScheme;
    setup.surface_normal_gradient_scheme = generatedCase.surfaceNormalGradientScheme;
    setup.wall_distance_method = generatedCase.wallDistanceMethod;

    // Every controlDict setting must round-trip through project.cfdw. Earlier
    // code copied only endTime/deltaT/writeInterval, which meant that a dialog
    // edit to startFrom, write format or adaptive stepping could disappear
    // when the project was reopened.
    setup.start_from = generatedCase.startFrom;
    setup.start_time = generatedCase.startTime;
    setup.stop_at = generatedCase.stopAt;
    setup.end_time = generatedCase.endTime;
    setup.delta_t = generatedCase.deltaT;
    setup.write_control = generatedCase.writeControl;
    setup.write_interval = generatedCase.writeInterval;
    setup.write_interval_value = generatedCase.writeIntervalValue;
    setup.purge_write = generatedCase.purgeWrite;
    setup.write_format = generatedCase.writeFormat;
    setup.write_precision = generatedCase.writePrecision;
    setup.write_compression = generatedCase.writeCompression;
    setup.time_format = generatedCase.timeFormat;
    setup.time_precision = generatedCase.timePrecision;
    setup.run_time_modifiable = generatedCase.runTimeModifiable;
    setup.adjust_time_step = generatedCase.adjustTimeStep;
    setup.max_co = generatedCase.maxCo;

    // fvSolution linear solver and pressure-velocity controls.
    setup.p_solver = generatedCase.pSolver;
    setup.p_smoother = generatedCase.pSmoother;
    setup.p_tolerance = generatedCase.pTolerance;
    setup.p_rel_tol = generatedCase.pRelTol;
    setup.p_max_iter = generatedCase.pMaxIter;
    setup.p_final_tolerance = generatedCase.pFinalTolerance;
    setup.p_final_rel_tol = generatedCase.pFinalRelTol;
    setup.u_solver = generatedCase.uSolver;
    setup.u_smoother = generatedCase.uSmoother;
    setup.u_tolerance = generatedCase.uTolerance;
    setup.u_rel_tol = generatedCase.uRelTol;
    setup.u_max_iter = generatedCase.uMaxIter;
    setup.u_final_tolerance = generatedCase.uFinalTolerance;
    setup.u_final_rel_tol = generatedCase.uFinalRelTol;
    setup.p_residual_control = generatedCase.pResidualControl;
    setup.u_residual_control = generatedCase.uResidualControl;
    setup.p_relaxation = generatedCase.pRelaxation;
    setup.u_relaxation = generatedCase.uRelaxation;
    setup.n_correctors = generatedCase.nCorrectors;
    setup.n_outer_correctors = setup.pressure_velocity_coupling == "PISO"
        ? 1U : generatedCase.nOuterCorrectors;
    setup.n_non_orthogonal_correctors = generatedCase.nNonOrthogonalCorrectors;

    setup.parallel_processing_enabled = generatedCase.parallelProcessingEnabled;
    setup.decompose_par_dictionary = generatedCase.decomposeParDictionary;
    return setup;
}

std::vector<std::string> CaseGenerationWorkflow::validateMonitorPatchSelections(
    const core::ProjectSimulationSetup& projectSetup,
    const physics::EngineeringModelConfiguration& engineeringModel)
{
    std::set<std::string> available;
    for (const auto& patch : engineeringModel.boundaryConditions) available.insert(patch.name);

    std::vector<std::string> selected;
    // Stale monitor selections should not block case generation when the
    // corresponding monitor is disabled. They remain saved and are checked as
    // soon as the user enables that monitor again.
    if (projectSetup.force_coefficients) {
        std::istringstream words(projectSetup.force_patches);
        std::string word;
        while (words >> word) selected.push_back(word);
    }
    if (projectSetup.mass_balance || projectSetup.flow_rates || projectSetup.pressure_drop) {
        if (!projectSetup.inlet_patch.empty()) selected.push_back(projectSetup.inlet_patch);
        if (!projectSetup.outlet_patch.empty()) selected.push_back(projectSetup.outlet_patch);
    }

    std::vector<std::string> issues;
    for (const auto& patch : selected) {
        if (available.count(patch) == 0)
            issues.emplace_back("Monitor patch '" + patch + "' is not present in the saved Physics boundary-patch setup.");
    }
    return issues;
}

CaseGenerationPreparation CaseGenerationWorkflow::prepare(
    const mesh::MeshData& preparedMesh,
    const CaseGenerationRequest& request,
    const core::ProjectSimulationSetup& savedProjectSetup)
{
    CaseGenerationPreparation result;
    result.projectSetup = synchronizeProjectSetup(savedProjectSetup, request.common);

    // Aggregate all blockers before touching the target directory. This makes
    // validation deterministic regardless of whether the mesh originated in
    // CAD, Gmsh or native OpenFOAM.
    result.issues = validate(preparedMesh, request);
    const auto settingsIssues = core::validateProjectSimulationSetup(result.projectSetup);
    result.issues.insert(result.issues.end(), settingsIssues.begin(), settingsIssues.end());
    const auto monitorIssues = validateMonitorPatchSelections(
        result.projectSetup, request.common.engineeringModel);
    result.issues.insert(result.issues.end(), monitorIssues.begin(), monitorIssues.end());
    return result;
}

bool CaseGenerationWorkflow::hasPostProcessingConfiguration(
    const core::ProjectSimulationSetup& projectSetup) noexcept
{
    return projectSetup.force_coefficients || projectSetup.mass_balance || projectSetup.flow_rates
        || projectSetup.pressure_drop || !projectSetup.custom_function_objects.empty();
}

OpenFoamPostProcessingSetup CaseGenerationWorkflow::makePostProcessingSetup(
    const core::ProjectSimulationSetup& projectSetup,
    physics::PhysicsModelKind physicsModel,
    const physics::MultiphaseModelConfiguration& multiphase)
{
    OpenFoamPostProcessingSetup monitor;
    if (physicsModel == physics::PhysicsModelKind::VOF) {
        if (multiphase.phases.empty())
            throw std::invalid_argument("Cannot configure VOF monitoring without a configured phase.");
        monitor.fields = {"p", "p_rgh", "U", "alpha." + multiphase.phases.front().name};
    } else if (physicsModel == physics::PhysicsModelKind::Eulerian) {
        if (multiphase.phases.empty())
            throw std::invalid_argument("Cannot configure Eulerian monitoring without configured phases.");
        monitor.fields = {"p", "p_rgh"};
        for (const auto& phase : multiphase.phases) {
            monitor.fields.push_back("alpha." + phase.name);
            monitor.fields.push_back("U." + phase.name);
            monitor.fields.push_back("e." + phase.name);
        }
    } else {
        monitor.fields = {"p", "U"};
    }
    monitor.pressure_field = physicsModel == physics::PhysicsModelKind::SinglePhase
        ? projectSetup.pressure_field : "p_rgh";
    monitor.volume_statistics_enabled = false;
    monitor.reference_density = projectSetup.reference_density;
    monitor.reference_velocity = projectSetup.reference_velocity;
    monitor.reference_length = projectSetup.reference_length;
    monitor.reference_area = projectSetup.reference_area;
    monitor.user_function_objects = projectSetup.custom_function_objects;
    monitor.install_live_function_objects = true;

    if (projectSetup.force_coefficients)
        configureForceFields(monitor, projectSetup, physicsModel, multiphase);

    if (projectSetup.mass_balance || projectSetup.flow_rates) {
        monitor.flow_inlet_patch = projectSetup.inlet_patch;
        monitor.flow_outlet_patch = projectSetup.outlet_patch;
        monitor.flow_field = physicsModel == physics::PhysicsModelKind::Eulerian
            && !multiphase.phases.empty()
            && projectSetup.flow_field != "alphaRhoPhi." + multiphase.phases.front().name
                ? "alphaRhoPhi." + multiphase.phases.front().name : projectSetup.flow_field;
        if (!projectSetup.mass_balance) {
            if (monitor.flow_inlet_patch.empty() && !monitor.flow_outlet_patch.empty())
                monitor.flow_patch = monitor.flow_outlet_patch;
            else if (!monitor.flow_inlet_patch.empty() && monitor.flow_outlet_patch.empty())
                monitor.flow_patch = monitor.flow_inlet_patch;
        }
    }
    if (projectSetup.pressure_drop) {
        monitor.pressure_inlet_patch = projectSetup.inlet_patch;
        monitor.pressure_outlet_patch = projectSetup.outlet_patch;
    }
    return monitor;
}

CaseGenerationWorkflowResult CaseGenerationWorkflow::generate(
    const mesh::MeshData& preparedMesh,
    const CaseGenerationRequest& request) const
{
    auto issues = validate(preparedMesh, request);
    const auto projectIssues = core::validateProjectSimulationSetup(request.projectSetup);
    issues.insert(issues.end(), projectIssues.begin(), projectIssues.end());
    const auto monitorIssues = validateMonitorPatchSelections(
        request.projectSetup, request.common.engineeringModel);
    issues.insert(issues.end(), monitorIssues.begin(), monitorIssues.end());
    if (!issues.empty()) {
        std::ostringstream message;
        message << "Cannot generate the " << modelLabel(request.physicsModel) << " OpenFOAM case:";
        for (const auto& issue : issues) message << "\n - " << issue;
        throw CaseGenerationWorkflowError(message.str());
    }

    // `prepare()` provides complete user-facing validation and a normalized
    // project snapshot before GUI persistence. Repeat the invariant checks at
    // this public generation boundary so future callers cannot bypass them.
    CaseGenerationWorkflowResult result;
    // This is the single convergence point for every already-prepared 3D mesh.
    // Source adapters finish before entering this method; serializers decide
    // which dictionaries/fields belong to the selected physics model.
    try {
        switch (request.physicsModel) {
        case physics::PhysicsModelKind::SinglePhase: {
            const auto generated = ThreeDCaseGenerator{}.generate(preparedMesh, request.common);
            result = {generated.caseDirectory, {}, generated.filesWritten, generated.kinematicViscosity, {}};
            break;
        }
        case physics::PhysicsModelKind::VOF: {
            VofCaseConfiguration modelRequest;
            modelRequest.baseCase = request.common;
            modelRequest.multiphase = request.multiphase;
            const auto generated = VofCaseGenerator{}.generate(preparedMesh, modelRequest);
            const double nu = request.multiphase.phases.empty() ? 0.0
                : request.multiphase.phases.front().dynamicViscosity / request.multiphase.phases.front().density;
            result = {generated.caseDirectory, generated.retainedBackup, generated.filesWritten, nu, {}};
            break;
        }
        case physics::PhysicsModelKind::Eulerian: {
            EulerianCaseConfiguration modelRequest;
            modelRequest.baseCase = request.common;
            modelRequest.multiphase = request.multiphase;
            modelRequest.referencePressure = request.eulerianReferencePressure;
            const auto generated = EulerianCaseGenerator{}.generate(preparedMesh, modelRequest);
            const double nu = request.multiphase.phases.empty() ? 0.0
                : request.multiphase.phases.front().dynamicViscosity / request.multiphase.phases.front().density;
            result = {generated.caseDirectory, generated.retainedBackup, generated.filesWritten, nu, {}};
            break;
        }
        default:
            throw CaseGenerationWorkflowError("The project contains an unsupported physics model selection.");
        }

        // Function-object setup is deliberately part of this common workflow,
        // not duplicated in the 2D Gmsh and 3D/native-mesh GUI branches. It is
        // optional: a bad monitor entry must never destroy a valid solver case.
        if (hasPostProcessingConfiguration(request.projectSetup)) {
            try {
                const auto postProcessing = makePostProcessingSetup(
                    request.projectSetup, request.physicsModel, request.multiphase);
                const auto written = writeOpenFoamPostProcessingSetup(result.caseDirectory, postProcessing);
                if (!written.valid) result.postProcessingWarning = written.error;
            } catch (const std::exception& error) {
                result.postProcessingWarning = error.what();
            }
        }
    } catch (const CaseGenerationWorkflowError&) {
        throw;
    } catch (const std::exception& error) {
        throw CaseGenerationWorkflowError(error.what());
    }
    return result;
}

} // namespace cfdworkbench::openfoam
