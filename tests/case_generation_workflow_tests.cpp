#include "backends/openfoam/case_generation_workflow.h"
#include "backends/openfoam/vof_case_generator.h"
#include "backends/openfoam/eulerian_case_generator.h"
#include "mesh/mesh_io.h"
#include "backends/openfoam/two_d_mesh_extruder.h"
#include "physics/engineering_model_setup.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

std::string read(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) return {};
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

} // namespace

int main()
{
    namespace fs = std::filesystem;
    using namespace cfdworkbench;
    using namespace cfdworkbench::openfoam;
    const fs::path source(CFDWORKBENCH_SOURCE_DIR);
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = fs::temp_directory_path() / ("cfdw-unified-case-workflow-" + std::to_string(stamp));

    try {
        // This fixture is a native ASCII OpenFOAM polyMesh, not a converted
        // Gmsh file. Its one wall patch demonstrates that the common generator
        // can start from an already solver-native mesh without requiring MSH
        // physical volume tags or a later gmshToFoam conversion.
        const auto imported = mesh::readOpenFoamPolyMesh(
            source / "tests/fixtures/openfoam_cube/constant/polyMesh");
        check(imported.mesh.format == mesh::MeshFormat::OpenFoamPolyMesh,
              "recognize an imported native OpenFOAM mesh source");
        check(imported.mesh.topological_dimension == 3 && imported.mesh.cell_count == 1,
              "load the imported native polyMesh volume topology");

        const auto discoveredModel = physics::makeDefaultEngineeringModelConfiguration(imported.mesh);
        // Exercise the exact project save/reopen step before native case
        // generation. The earlier regression deserialized physical_tag=0 as
        // an error even though that is normal for OpenFOAM polyMesh patches.
        const auto model = physics::deserializeEngineeringModelConfiguration(
            physics::serializeEngineeringModelConfiguration(discoveredModel));
        check(model.cellZones.empty(),
              "native polyMesh does not require Gmsh physical volume-region assignments");
        check(model.boundaryConditions.size() == 1
              && model.boundaryConditions.front().name == "walls"
              && model.boundaryConditions.front().meshPatchType == "wall",
              "native boundary patch names and geometric polyPatch types are retained in project physics");
        check(physics::validateEngineeringModelConfiguration(imported.mesh, model).empty(),
              "validate project physics against the native patch contract");

        // Dialog edits must be merged back into project metadata in full. The
        // older GUI path persisted only a few fvSchemes/controlDict values,
        // so startFrom, write format, adaptive stepping and fvSolution edits
        // could be lost when a project was saved and reopened.
        ThreeDCaseConfiguration dialogSettings;
        dialogSettings.timeMode = CaseTimeMode::Transient;
        dialogSettings.pressureVelocityCoupling = PressureVelocityCoupling::PISO;
        dialogSettings.startFrom = "latestTime";
        dialogSettings.startTime = 2.5;
        dialogSettings.stopAt = "writeNow";
        dialogSettings.endTime = 42.0;
        dialogSettings.deltaT = 0.002;
        dialogSettings.writeControl = "adjustableRunTime";
        dialogSettings.writeInterval = 17;
        dialogSettings.writeIntervalValue = 0.25;
        dialogSettings.purgeWrite = 3;
        dialogSettings.writeFormat = "binary";
        dialogSettings.writePrecision = 12;
        dialogSettings.writeCompression = true;
        dialogSettings.timeFormat = "scientific";
        dialogSettings.timePrecision = 7;
        dialogSettings.runTimeModifiable = false;
        dialogSettings.adjustTimeStep = true;
        dialogSettings.maxCo = 0.35;
        dialogSettings.pSolver = "PCG";
        dialogSettings.pSmoother = "DIC";
        dialogSettings.pTolerance = 1.0e-9;
        dialogSettings.pRelTol = 0.02;
        dialogSettings.pMaxIter = 321;
        dialogSettings.pFinalTolerance = 1.0e-10;
        dialogSettings.pFinalRelTol = 0.0;
        dialogSettings.uSolver = "PBiCGStab";
        dialogSettings.uSmoother = "DILU";
        dialogSettings.uTolerance = 1.0e-8;
        dialogSettings.uRelTol = 0.03;
        dialogSettings.uMaxIter = 654;
        dialogSettings.uFinalTolerance = 1.0e-9;
        dialogSettings.uFinalRelTol = 0.0;
        dialogSettings.pResidualControl = 2.0e-5;
        dialogSettings.uResidualControl = 3.0e-6;
        dialogSettings.pRelaxation = 0.25;
        dialogSettings.uRelaxation = 0.65;
        dialogSettings.nCorrectors = 3;
        dialogSettings.nOuterCorrectors = 4;
        dialogSettings.nNonOrthogonalCorrectors = 2;
        dialogSettings.gradientScheme = "Gauss linear";
        dialogSettings.convectionScheme = "bounded Gauss linearUpwind grad(U)";
        dialogSettings.turbulenceConvectionScheme = "bounded Gauss upwind";
        dialogSettings.laplacianScheme = "Gauss linear corrected";
        dialogSettings.interpolationScheme = "linear";
        dialogSettings.surfaceNormalGradientScheme = "corrected";
        dialogSettings.wallDistanceMethod = "meshWave";
        dialogSettings.parallelProcessingEnabled = true;
        dialogSettings.decomposeParDictionary = "numberOfSubdomains 6;\nmethod scotch;\n";

        core::ProjectSimulationSetup savedProjectSetup;
        savedProjectSetup.force_coefficients = true;
        savedProjectSetup.force_patches = "walls";
        savedProjectSetup.custom_function_objects = "customMonitor { type probes; }";
        const auto synchronized = CaseGenerationWorkflow::synchronizeProjectSetup(
            savedProjectSetup, dialogSettings);
        check(synchronized.time_mode == "transient"
              && synchronized.pressure_velocity_coupling == "PISO"
              && synchronized.ddt_scheme == "Euler",
              "synchronize the selected time mode and effective pressure-velocity scheme");
        check(synchronized.start_from == "latestTime" && synchronized.start_time == 2.5
              && synchronized.stop_at == "writeNow" && synchronized.end_time == 42.0
              && synchronized.delta_t == 0.002,
              "persist the complete controlDict start/stop/time-step configuration");
        check(synchronized.write_control == "adjustableRunTime"
              && synchronized.write_interval == 17 && synchronized.write_interval_value == 0.25
              && synchronized.purge_write == 3 && synchronized.write_format == "binary"
              && synchronized.write_precision == 12 && synchronized.write_compression
              && synchronized.time_format == "scientific" && synchronized.time_precision == 7
              && !synchronized.run_time_modifiable && synchronized.adjust_time_step
              && synchronized.max_co == 0.35,
              "persist every write-control and adaptive-time-step setting");
        check(synchronized.p_solver == "PCG" && synchronized.p_smoother == "DIC"
              && synchronized.p_tolerance == 1.0e-9 && synchronized.p_rel_tol == 0.02
              && synchronized.p_max_iter == 321 && synchronized.p_final_tolerance == 1.0e-10
              && synchronized.p_final_rel_tol == 0.0,
              "persist the full pressure linear-solver configuration");
        check(synchronized.u_solver == "PBiCGStab" && synchronized.u_smoother == "DILU"
              && synchronized.u_tolerance == 1.0e-8 && synchronized.u_rel_tol == 0.03
              && synchronized.u_max_iter == 654 && synchronized.u_final_tolerance == 1.0e-9
              && synchronized.u_final_rel_tol == 0.0
              && synchronized.p_residual_control == 2.0e-5
              && synchronized.u_residual_control == 3.0e-6
              && synchronized.p_relaxation == 0.25 && synchronized.u_relaxation == 0.65
              && synchronized.n_correctors == 3 && synchronized.n_outer_correctors == 1
              && synchronized.n_non_orthogonal_correctors == 2,
              "persist the full velocity solver, residual, relaxation and corrector configuration");
        check(synchronized.gradient_scheme == "Gauss linear"
              && synchronized.convection_scheme == "bounded Gauss linearUpwind grad(U)"
              && synchronized.turbulence_convection_scheme == "bounded Gauss upwind"
              && synchronized.laplacian_scheme == "Gauss linear corrected"
              && synchronized.interpolation_scheme == "linear"
              && synchronized.surface_normal_gradient_scheme == "corrected"
              && synchronized.wall_distance_method == "meshWave",
              "persist all fvSchemes and wall-distance selections");
        check(synchronized.parallel_processing_enabled
              && synchronized.decompose_par_dictionary == dialogSettings.decomposeParDictionary,
              "persist parallel decomposition settings from the generated case dialog");
        check(synchronized.force_coefficients && synchronized.force_patches == "walls"
              && synchronized.custom_function_objects == "customMonitor { type probes; }",
              "preserve project-only monitor settings while synchronizing case controls");
        check(core::validateProjectSimulationSetup(synchronized).empty(),
              "accept the synchronized project settings as a complete valid project configuration");

        const auto missingMonitorPatches = CaseGenerationWorkflow::validateMonitorPatchSelections(
            savedProjectSetup, model);
        check(missingMonitorPatches.empty(),
              "accept monitor patches that exist in the engineering boundary contract");
        auto staleMonitorSetup = savedProjectSetup;
        staleMonitorSetup.force_patches = "missingHullPatch";
        check(!CaseGenerationWorkflow::validateMonitorPatchSelections(staleMonitorSetup, model).empty(),
              "reject a monitor patch that is stale or absent from the current mesh");
        auto disabledStaleMonitor = staleMonitorSetup;
        disabledStaleMonitor.force_coefficients = false;
        disabledStaleMonitor.custom_function_objects.clear();
        check(CaseGenerationWorkflow::validateMonitorPatchSelections(disabledStaleMonitor, model).empty(),
              "ignore stale force patch selections while force monitoring is disabled");
        disabledStaleMonitor.mass_balance = false;
        disabledStaleMonitor.flow_rates = false;
        disabledStaleMonitor.pressure_drop = false;
        disabledStaleMonitor.inlet_patch = "oldInlet";
        disabledStaleMonitor.outlet_patch = "oldOutlet";
        check(CaseGenerationWorkflow::validateMonitorPatchSelections(disabledStaleMonitor, model).empty(),
              "ignore stale inlet/outlet monitor selections while those monitors are disabled");
        disabledStaleMonitor.pressure_drop = true;
        check(!CaseGenerationWorkflow::validateMonitorPatchSelections(disabledStaleMonitor, model).empty(),
              "validate inlet/outlet patches again when a paired monitor is enabled");

        const auto singlePhaseMonitor = CaseGenerationWorkflow::makePostProcessingSetup(
            savedProjectSetup, physics::PhysicsModelKind::SinglePhase, {});
        check(singlePhaseMonitor.fields == std::vector<std::string>({"p", "U"})
              && singlePhaseMonitor.force_pressure_field == "p"
              && singlePhaseMonitor.force_velocity_field == "U"
              && singlePhaseMonitor.force_density_field == "rhoInf"
              && singlePhaseMonitor.force_patches == std::vector<std::string>({"walls"}),
              "build single-phase monitoring fields and force references in the shared backend");
        physics::MultiphaseModelConfiguration monitorPhases;
        monitorPhases.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        const auto vofMonitor = CaseGenerationWorkflow::makePostProcessingSetup(
            savedProjectSetup, physics::PhysicsModelKind::VOF, monitorPhases);
        check(vofMonitor.fields == std::vector<std::string>({"p", "p_rgh", "U", "alpha.water"})
              && vofMonitor.force_velocity_field == "U"
              && vofMonitor.force_density_field == "rho"
              && vofMonitor.force_phase == "water"
              && vofMonitor.reference_density == 1000.0,
              "build VOF-specific field and force-monitor references in the shared backend");
        const auto eulerianMonitor = CaseGenerationWorkflow::makePostProcessingSetup(
            savedProjectSetup, physics::PhysicsModelKind::Eulerian, monitorPhases);
        check(eulerianMonitor.fields == std::vector<std::string>({
                  "p", "p_rgh", "alpha.water", "U.water", "e.water",
                  "alpha.air", "U.air", "e.air"})
              && eulerianMonitor.force_velocity_field == "U.water"
              && eulerianMonitor.force_density_field == "rho.water"
              && eulerianMonitor.force_phase == "water"
              && eulerianMonitor.reference_density == 1000.0,
              "build per-phase Eulerian field and force-monitor references in the shared backend");

        CaseGenerationRequest request;
        request.common.caseName = "NativePolyMeshWorkflow";
        request.common.targetDirectory = temporary / "case";
        request.common.engineeringModel = model;
        request.common.timeMode = openfoam::CaseTimeMode::Steady;
        request.common.endTime = 100;
        request.common.writeInterval = 10;
        request.physicsModel = physics::PhysicsModelKind::SinglePhase;
        auto generatedMonitorSetup = savedProjectSetup;
        generatedMonitorSetup.custom_function_objects.clear();
        request.projectSetup = generatedMonitorSetup;

        const auto preparation = CaseGenerationWorkflow::prepare(imported.mesh, request, savedProjectSetup);
        check(preparation.valid()
              && preparation.projectSetup.time_mode == "steady"
              && preparation.projectSetup.force_coefficients
              && preparation.projectSetup.force_patches == "walls",
              "prepare one fully validated project-settings snapshot before case generation");
        auto invalidPreparationSettings = savedProjectSetup;
        invalidPreparationSettings.force_patches = "staleHullPatch";
        const auto invalidPreparation = CaseGenerationWorkflow::prepare(
            imported.mesh, request, invalidPreparationSettings);
        check(!invalidPreparation.valid()
              && !invalidPreparation.issues.empty(),
              "block generation before touching the case directory when a selected monitor patch is missing");
        auto invalidMonitorRequest = request;
        invalidMonitorRequest.common.targetDirectory = temporary / "invalid-monitor-case";
        invalidMonitorRequest.projectSetup = invalidPreparationSettings;
        bool invalidMonitorRejected = false;
        try {
            (void)CaseGenerationWorkflow{}.generate(imported.mesh, invalidMonitorRequest);
        } catch (const CaseGenerationWorkflowError&) {
            invalidMonitorRejected = true;
        }
        check(invalidMonitorRejected && !fs::exists(invalidMonitorRequest.common.targetDirectory),
              "generation boundary independently rejects invalid project/monitor settings before creating files");

        const auto issues = CaseGenerationWorkflow::validate(imported.mesh, request);
        check(issues.empty(), "the common workflow validates a prepared native OpenFOAM mesh");
        const auto generated = CaseGenerationWorkflow{}.generate(imported.mesh, request);
        check(generated.caseDirectory == fs::absolute(request.common.targetDirectory).lexically_normal(),
              "the common workflow returns the final case location");
        check(fs::is_regular_file(generated.caseDirectory / "constant/polyMesh/points")
              && fs::is_regular_file(generated.caseDirectory / "constant/polyMesh/faces")
              && fs::is_regular_file(generated.caseDirectory / "constant/polyMesh/owner")
              && fs::is_regular_file(generated.caseDirectory / "constant/polyMesh/neighbour")
              && fs::is_regular_file(generated.caseDirectory / "constant/polyMesh/boundary"),
              "copy the prepared native polyMesh directly into the generated case");
        check(read(generated.caseDirectory / "constant/polyMesh/boundary")
                  == read(imported.mesh.source_path / "boundary"),
              "preserve the original native polyMesh boundary dictionary byte-for-byte");
        check(!fs::exists(generated.caseDirectory / "constant/geometry/source.msh")
              && !fs::exists(generated.caseDirectory / "system/cfdw-convert-gmsh-to-foam.sh"),
              "native polyMesh cases do not create a Gmsh source copy or conversion helper");
        check(read(generated.caseDirectory / ".cfdworkbench-generated")
                  .find("meshSource=OpenFOAMPolyMesh\n") != std::string::npos,
              "record the mesh source type in the generated case marker");
        check(read(generated.caseDirectory / "system/cfdw-model.properties")
                  .find("mesh_source=constant/polyMesh\n") != std::string::npos,
              "record the native mesh location in the case model metadata");
        check(openfoam::ThreeDCaseGenerator::validateGeneratedCase(generated.caseDirectory).empty(),
              "pass structural validation for a generated native polyMesh case");
        check(generated.postProcessingWarning.empty()
              && fs::is_regular_file(generated.caseDirectory / "system/cfdworkbenchPostProcessingDict"),
              "install project monitor dictionaries inside the same unified case-generation transaction");

        // The same common request object must still route to the unchanged Gmsh
        // source adapter for MSH input, preserving its Gmsh conversion helper.
        const auto gmsh = mesh::readGmsh(source / "tests/fixtures/gmsh22_tetra_fourpatch.msh");
        auto gmshRequest = request;
        gmshRequest.common.targetDirectory = temporary / "gmsh-case";
        gmshRequest.common.sourceMeshPath = gmsh.mesh.source_path;
        gmshRequest.common.engineeringModel = physics::makeDefaultEngineeringModelConfiguration(gmsh.mesh);
        if (!gmshRequest.common.engineeringModel.boundaryConditions.empty()) {
            gmshRequest.projectSetup.force_patches =
                gmshRequest.common.engineeringModel.boundaryConditions.front().name;
        }
        const auto gmshIssues = CaseGenerationWorkflow::validate(gmsh.mesh, gmshRequest);
        check(gmshIssues.empty(), "the same common workflow accepts Gmsh 3D input");
        const auto gmshGenerated = CaseGenerationWorkflow{}.generate(gmsh.mesh, gmshRequest);
        check(fs::is_regular_file(gmshGenerated.caseDirectory / "constant/geometry/source.msh")
              && fs::is_regular_file(gmshGenerated.caseDirectory / "system/cfdw-convert-gmsh-to-foam.sh"),
              "retain Gmsh source preservation and deferred gmshToFoam conversion");

        // All physics models enter through the same workflow API. The mesh is
        // the same prepared Gmsh volume mesh for these checks; only the saved
        // physics request changes. This protects the architecture against a
        // GUI reintroducing separate case-generation flows for each model.
        auto engineering = physics::makeDefaultEngineeringModelConfiguration(gmsh.mesh);
        if (!engineering.boundaryConditions.empty()) {
            engineering.boundaryConditions.front().type = physics::BoundaryConditionType::PressureOutlet;
            engineering.boundaryConditions.front().pressureCondition.clear();
            engineering.boundaryConditions.front().velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 1) {
            auto& inlet = engineering.boundaryConditions.back();
            inlet.type = physics::BoundaryConditionType::VelocityInlet;
            inlet.velocity = {{1.0, 0.0, 0.0}};
            inlet.pressureCondition.clear();
            inlet.velocityCondition.clear();
        }
        if (engineering.boundaryConditions.size() > 2) {
            auto& symmetry = engineering.boundaryConditions[1];
            symmetry.type = physics::BoundaryConditionType::Symmetry;
            symmetry.meshPatchType = "symmetryPlane";
            symmetry.velocityCondition = "symmetry";
            symmetry.pressureCondition = "symmetry";
        }

        CaseGenerationRequest vofRequest;
        vofRequest.common = gmshRequest.common;
        vofRequest.common.caseName = "WorkflowVOF";
        vofRequest.common.targetDirectory = temporary / "vof-case";
        vofRequest.common.engineeringModel = engineering;
        vofRequest.common.timeMode = CaseTimeMode::Transient;
        vofRequest.common.endTime = 0.1;
        vofRequest.common.deltaT = 0.001;
        vofRequest.common.writeControl = "runTime";
        vofRequest.common.writeIntervalValue = 0.01;
        vofRequest.common.adjustTimeStep = true;
        vofRequest.common.maxCo = 0.5;
        vofRequest.common.pressureVelocityCoupling = PressureVelocityCoupling::PIMPLE;
        vofRequest.common.sourceMeshPath = gmsh.mesh.source_path;
        vofRequest.physicsModel = physics::PhysicsModelKind::VOF;
        vofRequest.multiphase.model = physics::PhysicsModelKind::VOF;
        vofRequest.multiphase.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        vofRequest.multiphase.surfaceTension = 0.07;
        vofRequest.projectSetup = gmshRequest.projectSetup;
        check(CaseGenerationWorkflow::validate(gmsh.mesh, vofRequest).empty(),
              "validate VOF through the unified workflow using the common prepared-mesh contract");
        const auto vofGenerated = CaseGenerationWorkflow{}.generate(gmsh.mesh, vofRequest);
        check(VofCaseGenerator::validateGeneratedCase(vofGenerated.caseDirectory).empty()
              && fs::is_regular_file(vofGenerated.caseDirectory / "0/alpha.water")
              && fs::is_regular_file(vofGenerated.caseDirectory / ".cfdworkbench-vof-generated"),
              "generate and validate the model-specific VOF case through the unified workflow");
        check(vofGenerated.postProcessingWarning.empty()
              && fs::is_regular_file(vofGenerated.caseDirectory / "system/cfdworkbenchPostProcessingDict"),
              "install VOF phase-aware monitors through the same case-generation workflow");

        CaseGenerationRequest eulerianRequest = vofRequest;
        eulerianRequest.common.caseName = "WorkflowEulerian";
        eulerianRequest.common.targetDirectory = temporary / "eulerian-case";
        eulerianRequest.physicsModel = physics::PhysicsModelKind::Eulerian;
        eulerianRequest.multiphase.model = physics::PhysicsModelKind::Eulerian;
        eulerianRequest.multiphase.phases[0].initialVolumeFraction = 0.2;
        eulerianRequest.multiphase.phases[1].initialVolumeFraction = 0.8;
        eulerianRequest.multiphase.phases[0].diameter = 1.0e-4;
        eulerianRequest.multiphase.phases[1].diameter = 3.0e-3;
        eulerianRequest.projectSetup = gmshRequest.projectSetup;
        check(CaseGenerationWorkflow::validate(gmsh.mesh, eulerianRequest).empty(),
              "validate Eulerian through the same unified workflow API");
        const auto eulerianGenerated = CaseGenerationWorkflow{}.generate(gmsh.mesh, eulerianRequest);
        check(EulerianCaseGenerator::validateGeneratedCase(eulerianGenerated.caseDirectory).empty()
              && fs::is_regular_file(eulerianGenerated.caseDirectory / "0/alpha.water")
              && fs::is_regular_file(eulerianGenerated.caseDirectory / ".cfdworkbench-eulerian-generated"),
              "generate and validate the model-specific Eulerian case through the unified workflow");
        check(eulerianGenerated.postProcessingWarning.empty()
              && fs::is_regular_file(eulerianGenerated.caseDirectory / "system/cfdworkbenchPostProcessingDict"),
              "install phase-specific Eulerian monitors through the same case-generation workflow");

        // Repeat multiphase dispatch using a native OpenFOAM polyMesh. These
        // tests are specifically about source independence: Gmsh conversion
        // belongs to the mesh adapter, not to the selected physics serializer.
        auto nativeVofRequest = vofRequest;
        nativeVofRequest.common.caseName = "NativeWorkflowVOF";
        nativeVofRequest.common.targetDirectory = temporary / "native-vof-case";
        nativeVofRequest.common.sourceMeshPath.clear();
        nativeVofRequest.common.engineeringModel = model;
        nativeVofRequest.projectSetup = generatedMonitorSetup;
        check(CaseGenerationWorkflow::validate(imported.mesh, nativeVofRequest).empty(),
              "validate VOF on native polyMesh without requiring Gmsh metadata");
        const auto nativeVofGenerated = CaseGenerationWorkflow{}.generate(imported.mesh, nativeVofRequest);
        check(VofCaseGenerator::validateGeneratedCase(nativeVofGenerated.caseDirectory).empty()
              && fs::is_regular_file(nativeVofGenerated.caseDirectory / "constant/polyMesh/boundary")
              && fs::is_regular_file(nativeVofGenerated.caseDirectory / "0/alpha.water"),
              "generate VOF on native polyMesh through the same workflow without gmshToFoam staging");

        auto nativeEulerianRequest = eulerianRequest;
        nativeEulerianRequest.common.caseName = "NativeWorkflowEulerian";
        nativeEulerianRequest.common.targetDirectory = temporary / "native-eulerian-case";
        nativeEulerianRequest.common.sourceMeshPath.clear();
        nativeEulerianRequest.common.engineeringModel = model;
        nativeEulerianRequest.projectSetup = generatedMonitorSetup;
        check(CaseGenerationWorkflow::validate(imported.mesh, nativeEulerianRequest).empty(),
              "validate Eulerian on native polyMesh without requiring Gmsh metadata");
        const auto nativeEulerianGenerated = CaseGenerationWorkflow{}.generate(imported.mesh, nativeEulerianRequest);
        check(EulerianCaseGenerator::validateGeneratedCase(nativeEulerianGenerated.caseDirectory).empty()
              && fs::is_regular_file(nativeEulerianGenerated.caseDirectory / "constant/polyMesh/boundary")
              && fs::is_regular_file(nativeEulerianGenerated.caseDirectory / "0/alpha.water"),
              "generate Eulerian on native polyMesh through the same workflow without gmshToFoam staging");

        // The planar Gmsh route has one source-specific preparation step:
        // extrude it to a one-cell-thick 3D mesh. After that operation, the
        // same case-generation service must support every physics model. In
        // particular, VOF/Eulerian must retain the frontAndBack empty patch
        // rather than selecting a different generator path for 2D projects.
        const auto planar = mesh::readGmsh(source / "tests/fixtures/gmsh22_square_2d_valid.msh");
        auto planarEngineering = physics::makeDefaultEngineeringModelConfiguration(planar.mesh);
        const auto planarExtrusion = TwoDMeshExtruder::extrude(
            planar.mesh, planarEngineering, 0.01, temporary / "planar-extruded.msh");
        check(planarExtrusion.extrudedMesh.topological_dimension == 3
              && planarExtrusion.extrudedEngineeringModel.boundaryConditions.size()
                  == planarEngineering.boundaryConditions.size() + 1,
              "prepare a 2D Gmsh mesh through the existing one-cell extrusion adapter");

        CaseGenerationRequest planarSinglePhaseRequest;
        planarSinglePhaseRequest.common.caseName = "PlanarExtrudedSinglePhase";
        planarSinglePhaseRequest.common.targetDirectory = temporary / "planar-single-phase-case";
        planarSinglePhaseRequest.common.sourceMeshPath = planarExtrusion.meshFile;
        planarSinglePhaseRequest.common.engineeringModel = planarExtrusion.extrudedEngineeringModel;
        planarSinglePhaseRequest.common.extrudedTwoDimensional = true;
        planarSinglePhaseRequest.common.timeMode = CaseTimeMode::Steady;
        planarSinglePhaseRequest.common.endTime = 100;
        planarSinglePhaseRequest.common.writeInterval = 10;
        planarSinglePhaseRequest.physicsModel = physics::PhysicsModelKind::SinglePhase;
        check(CaseGenerationWorkflow::validate(
                  planarExtrusion.extrudedMesh, planarSinglePhaseRequest).empty(),
              "validate single-phase through the common workflow after 2D Gmsh extrusion");
        const auto planarSinglePhase = CaseGenerationWorkflow{}.generate(
            planarExtrusion.extrudedMesh, planarSinglePhaseRequest);
        const auto planarSinglePhaseVelocity = read(planarSinglePhase.caseDirectory / "0/U");
        check(ThreeDCaseGenerator::validateGeneratedCase(planarSinglePhase.caseDirectory).empty()
              && planarSinglePhaseVelocity.find("frontAndBack") != std::string::npos
              && planarSinglePhaseVelocity.find("type            empty;") != std::string::npos,
              "generate single-phase after 2D extrusion with the expected frontAndBack empty patch");

        CaseGenerationRequest planarVofRequest;
        planarVofRequest.common.caseName = "PlanarExtrudedVOF";
        planarVofRequest.common.targetDirectory = temporary / "planar-vof-case";
        planarVofRequest.common.sourceMeshPath = planarExtrusion.meshFile;
        planarVofRequest.common.engineeringModel = planarExtrusion.extrudedEngineeringModel;
        planarVofRequest.common.extrudedTwoDimensional = true;
        planarVofRequest.common.timeMode = CaseTimeMode::Transient;
        planarVofRequest.common.pressureVelocityCoupling = PressureVelocityCoupling::PIMPLE;
        planarVofRequest.common.endTime = 0.02;
        planarVofRequest.common.deltaT = 0.001;
        planarVofRequest.common.writeControl = "runTime";
        planarVofRequest.common.writeIntervalValue = 0.01;
        planarVofRequest.common.adjustTimeStep = true;
        planarVofRequest.common.maxCo = 0.5;
        planarVofRequest.physicsModel = physics::PhysicsModelKind::VOF;
        planarVofRequest.multiphase.model = physics::PhysicsModelKind::VOF;
        planarVofRequest.multiphase.phases = {{"water", 1000.0, 1.0e-3}, {"air", 1.2, 1.8e-5}};
        planarVofRequest.multiphase.gravity = {{0.0, -9.81, 0.0}};
        const auto planarVofIssues = CaseGenerationWorkflow::validate(
            planarExtrusion.extrudedMesh, planarVofRequest);
        check(planarVofIssues.empty(), "validate VOF using the prepared 2D-extruded Gmsh mesh");
        const auto planarVof = CaseGenerationWorkflow{}.generate(
            planarExtrusion.extrudedMesh, planarVofRequest);
        const auto planarVofAlpha = read(planarVof.caseDirectory / "0/alpha.water");
        check(VofCaseGenerator::validateGeneratedCase(planarVof.caseDirectory).empty()
              && planarVofAlpha.find("frontAndBack\n    {\n        type            empty;") != std::string::npos,
              "generate VOF after 2D extrusion and preserve empty frontAndBack alpha conditions");
        check(fs::is_regular_file(planarVof.caseDirectory / "constant/geometry/source.msh")
              && fs::is_regular_file(planarVof.caseDirectory / "system/cfdw-convert-gmsh-to-foam.sh"),
              "retain the Gmsh conversion step for the extruded planar source");

        CaseGenerationRequest planarEulerianRequest = planarVofRequest;
        planarEulerianRequest.common.caseName = "PlanarExtrudedEulerian";
        planarEulerianRequest.common.targetDirectory = temporary / "planar-eulerian-case";
        planarEulerianRequest.physicsModel = physics::PhysicsModelKind::Eulerian;
        planarEulerianRequest.multiphase.model = physics::PhysicsModelKind::Eulerian;
        planarEulerianRequest.multiphase.phases[0].initialVolumeFraction = 0.2;
        planarEulerianRequest.multiphase.phases[1].initialVolumeFraction = 0.8;
        planarEulerianRequest.multiphase.phases[0].diameter = 1.0e-4;
        planarEulerianRequest.multiphase.phases[1].diameter = 3.0e-3;
        const auto planarEulerianIssues = CaseGenerationWorkflow::validate(
            planarExtrusion.extrudedMesh, planarEulerianRequest);
        check(planarEulerianIssues.empty(), "validate Eulerian using the prepared 2D-extruded Gmsh mesh");
        const auto planarEulerian = CaseGenerationWorkflow{}.generate(
            planarExtrusion.extrudedMesh, planarEulerianRequest);
        const auto planarEulerianAlpha = read(planarEulerian.caseDirectory / "0/alpha.water");
        check(EulerianCaseGenerator::validateGeneratedCase(planarEulerian.caseDirectory).empty(),
              "structurally validate the Eulerian case generated after 2D extrusion");
        check(fs::is_regular_file(planarEulerian.caseDirectory / "0/U.water")
              && fs::is_regular_file(planarEulerian.caseDirectory / "0/e.air"),
              "write phase-specific velocity and energy fields for the extruded Eulerian case");
        check(planarEulerianAlpha.find("frontAndBack") != std::string::npos
              && planarEulerianAlpha.find("type empty;") != std::string::npos,
              "write the Eulerian phase fraction with an empty frontAndBack patch");

        // A selected physics model must never silently fall back to another
        // serializer when project metadata is unsupported or inconsistent.
        auto unsupportedRequest = request;
        unsupportedRequest.physicsModel = static_cast<physics::PhysicsModelKind>(99);
        check(!CaseGenerationWorkflow::validate(imported.mesh, unsupportedRequest).empty(),
              "reject an unsupported physics model at the single dispatch boundary");

    } catch (const std::exception& error) {
        ++failures;
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
    }
    std::error_code ignored;
    fs::remove_all(temporary, ignored);
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
