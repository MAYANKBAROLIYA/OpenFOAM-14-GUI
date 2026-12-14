#include "core/app_info.h"
#include "core/project_store.h"
#include "core/project_simulation_setup.h"
#include "core/workspace_assets.h"
#include "backends/openfoam/wsl_utils.h"
#include "backends/openfoam/case_generator.h"
#include "backends/common/process_backend.h"

#include <chrono>
#include <stdexcept>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <cmath>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {

int failures = 0;
int checks = 0;

void expect(bool condition, std::string_view description)
{
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    } else {
        std::cout << "PASS: " << description << '\n';
    }
}

void expect_equal(std::string_view actual,
                  std::string_view expected,
                  std::string_view description)
{
    expect(actual == expected, description);
    if (actual != expected) {
        std::cerr << "  expected: '" << expected << "'\n  actual:   '" << actual << "'\n";
    }
}

class TemporaryDirectory final {
public:
    TemporaryDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path()
            / ("cfdworkbench-phase2-" + std::to_string(stamp));
        std::filesystem::create_directories(path_);
    }

    ~TemporaryDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

void testNameValidation()
{
    using cfdworkbench::core::ProjectStore;
    std::string reason;
    expect(ProjectStore::isValidProjectName("Cylinder Flow Re100", &reason),
           "valid project names are accepted");
    expect(!ProjectStore::isValidProjectName("", &reason) && !reason.empty(),
           "empty project names are rejected with a reason");
    expect(!ProjectStore::isValidProjectName("bad/name", &reason),
           "path separators are rejected in project names");
    expect(!ProjectStore::isValidProjectName("CON", &reason),
           "reserved Windows device names are rejected");
    expect(!ProjectStore::isValidProjectName("Trailing.", &reason),
           "project names ending with a period are rejected");
}

void testProjectSimulationSetupRoundTrip()
{
    using namespace cfdworkbench::core;
    ProjectSimulationSetup setup;
    setup.time_mode = "transient";
    setup.pressure_velocity_coupling = "PISO";
    setup.ddt_scheme = "backward";
    setup.gradient_scheme = "leastSquares";
    setup.convection_scheme = "bounded Gauss linearUpwindV grad(U)";
    setup.turbulence_convection_scheme = "bounded Gauss limitedLinear 1";
    setup.laplacian_scheme = "Gauss linear limited corrected 0.33";
    setup.interpolation_scheme = "linear";
    setup.surface_normal_gradient_scheme = "limited corrected 0.33";
    setup.wall_distance_method = "meshWave";
    setup.end_time = 4.5;
    setup.delta_t = 0.005;
    setup.n_outer_correctors = 1;
    setup.force_coefficients = true;
    setup.pressure_drop = true;
    setup.force_patches = "cylinder hull";
    setup.inlet_patch = "inlet";
    setup.outlet_patch = "outlet";
    setup.flow_field = "alphaRhoPhi.water";
    setup.pressure_field = "p_rgh";
    setup.reference_density = 998.2;
    const std::string serialized = serializeProjectSimulationSetup(setup);
    const auto restored = deserializeProjectSimulationSetup(serialized);
    expect(restored.pressure_field == setup.pressure_field, "project pressure sampling field did not round-trip");
    expect(restored.time_mode == "transient" && restored.pressure_velocity_coupling == "PISO"
           && restored.ddt_scheme == "backward" && restored.n_outer_correctors == 1,
           "project-level simulation setup round-trips independent time mode, coupling and ddt scheme");
    expect(restored.gradient_scheme == "leastSquares"
           && restored.convection_scheme == "bounded Gauss linearUpwindV grad(U)"
           && restored.turbulence_convection_scheme == "bounded Gauss limitedLinear 1"
           && restored.laplacian_scheme == "Gauss linear limited corrected 0.33"
           && restored.interpolation_scheme == "linear"
           && restored.surface_normal_gradient_scheme == "limited corrected 0.33"
           && restored.wall_distance_method == "meshWave",
           "all project-level fvSchemes selections round-trip through project save/load");
    expect(restored.force_coefficients && restored.pressure_drop && restored.force_patches == "cylinder hull"
           && restored.flow_field == "alphaRhoPhi.water" && restored.pressure_field == "p_rgh"
           && std::abs(restored.reference_density - 998.2) < 1e-10,
           "project-level monitor and force reference configuration round-trips");
    setup.custom_function_objects = "customPressureDrop\n{\n    type surfaceFieldValue;\n    operation areaAverage;\n    fields (p);\n}\n";
    const auto customRoundTrip = deserializeProjectSimulationSetup(serializeProjectSimulationSetup(setup));
    expect(customRoundTrip.custom_function_objects == setup.custom_function_objects,
           "user-defined Foundation 14 function-object dictionary entries round-trip across project save/load");
    setup.parallel_processing_enabled = true;
    setup.decompose_par_dictionary = "numberOfSubdomains 8;\nmethod scotch;\n";
    const auto parallelRoundTrip = deserializeProjectSimulationSetup(serializeProjectSimulationSetup(setup));
    expect(parallelRoundTrip.d2dt2_scheme == "Euler",
           "Foundation 14 second-time-derivative selection is persisted with project settings");
    expect(serializeProjectSimulationSetup(setup).find("schema=8\n") == 0,
           "project simulation setup writes the schema-8 format");
    expect(parallelRoundTrip.parallel_processing_enabled
           && parallelRoundTrip.decompose_par_dictionary == setup.decompose_par_dictionary,
           "native system/decomposeParDict configuration round-trips independently through project persistence");
    setup.parallel_processing_enabled = false;
    const auto eraseLine = [](std::string& text, const std::string& key) {
        const auto begin = text.find(key);
        if (begin == std::string::npos) return;
        const auto end = text.find('\n', begin);
        text.erase(begin, end == std::string::npos ? std::string::npos : end - begin + 1U);
    };
    std::string schemaSix = serializeProjectSimulationSetup(setup);
    schemaSix.replace(schemaSix.find("schema=8\n"), 9U, "schema=6\n");
    const auto pressureKey = schemaSix.find("pressure_field=");
    if (pressureKey != std::string::npos) {
        const auto lineEnd = schemaSix.find('\n', pressureKey);
        schemaSix.erase(pressureKey, lineEnd == std::string::npos ? std::string::npos : lineEnd - pressureKey + 1U);
    }
    const auto restoredSchemaSix = deserializeProjectSimulationSetup(schemaSix);
    expect(restoredSchemaSix.pressure_field == "p", "schema-6 project setup must default the new pressure field to p");

    std::string schemaSeven = serializeProjectSimulationSetup(setup);
    schemaSeven.replace(schemaSeven.find("schema=8\n"), 9U, "schema=7\n");
    eraseLine(schemaSeven, "d2dt2_scheme=");
    const auto restoredSchemaSeven = deserializeProjectSimulationSetup(schemaSeven);
    expect(restoredSchemaSeven.d2dt2_scheme == "Euler",
           "schema-7 project files migrate to Foundation 14 d2dt2 Euler without requiring a new key");

    std::string schemaTwo = serializeProjectSimulationSetup(setup);
    schemaTwo.replace(schemaTwo.find("schema=8\n"), 9U, "schema=2\n");
    eraseLine(schemaTwo, "pressure_drop=");
    eraseLine(schemaTwo, "gradient_scheme=");
    eraseLine(schemaTwo, "convection_scheme=");
    eraseLine(schemaTwo, "turbulence_convection_scheme=");
    eraseLine(schemaTwo, "laplacian_scheme=");
    eraseLine(schemaTwo, "interpolation_scheme=");
    eraseLine(schemaTwo, "surface_normal_gradient_scheme=");
    eraseLine(schemaTwo, "wall_distance_method=");
    const auto restoredSchemaTwo = deserializeProjectSimulationSetup(schemaTwo);
    expect(restoredSchemaTwo.custom_function_objects == setup.custom_function_objects
           && restoredSchemaTwo.gradient_scheme.empty()
           && restoredSchemaTwo.wall_distance_method.empty(),
           "schema-2 project setup retains custom function objects and defaults new fvSchemes fields");

    std::string schemaThree = serializeProjectSimulationSetup(setup);
    schemaThree.replace(schemaThree.find("schema=8\n"), 9U, "schema=3\n");
    eraseLine(schemaThree, "pressure_drop=");
    const auto restoredSchemaThree = deserializeProjectSimulationSetup(schemaThree);
    expect(restoredSchemaThree.gradient_scheme == setup.gradient_scheme
           && restoredSchemaThree.custom_function_objects == setup.custom_function_objects
           && !restoredSchemaThree.pressure_drop,
           "schema-3 project setup retains fvSchemes/custom monitors and defaults pressure-drop monitor off");

    std::string legacy = serializeProjectSimulationSetup(setup);
    legacy.replace(legacy.find("schema=8\n"), 9U, "schema=1\n");
    eraseLine(legacy, "gradient_scheme=");
    eraseLine(legacy, "convection_scheme=");
    eraseLine(legacy, "turbulence_convection_scheme=");
    eraseLine(legacy, "laplacian_scheme=");
    eraseLine(legacy, "interpolation_scheme=");
    eraseLine(legacy, "surface_normal_gradient_scheme=");
    eraseLine(legacy, "wall_distance_method=");
    eraseLine(legacy, "pressure_drop=");
    eraseLine(legacy, "custom_function_objects=");
    const auto restoredSchemaOne = deserializeProjectSimulationSetup(legacy);
    expect(restoredSchemaOne.custom_function_objects.empty() && restoredSchemaOne.gradient_scheme.empty(),
           "schema-1 project setup remains backward compatible when custom monitors and fvSchemes selections are absent");
    setup.custom_function_objects = "badMonitor { type probes; ";
    expect(!validateProjectSimulationSetup(setup).empty(),
           "reject unbalanced user-defined OpenFOAM function-object dictionary entries");
    setup.custom_function_objects.clear();
    setup.pressure_velocity_coupling = "SIMPLE";
    expect(validateProjectSimulationSetup(setup).empty(),
           "allow independent native dictionary edits to be saved while cross-dictionary compatibility is checked at case generation");
    setup.pressure_velocity_coupling = "PISO";
    setup.drag_direction = "1 0";
    expect(!validateProjectSimulationSetup(setup).empty(),
           "reject incomplete force coefficient direction vectors before persistence or case generation");
    setup.drag_direction = "1 0 0; system rm -rf";
    expect(!validateProjectSimulationSetup(setup).empty(),
           "reject extra tokens or dictionary injection in force coefficient vector fields");
    setup.drag_direction = "0 0 0";
    setup.force_coefficients = true;
    expect(!validateProjectSimulationSetup(setup).empty(),
           "reject zero drag/lift/pitch vectors for force coefficient calculation");
}

void testCreateSaveOpenAndRecovery()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    ProjectStore store;
    const auto projectDirectory = temporary.path() / "Cylinder Flow Re100";

    Project project = store.create(projectDirectory, "Cylinder Flow Re100",
                                   "Initial description with equals = sign and backslash \\\nSecond line");
    expect(std::filesystem::is_regular_file(project.configuration_file),
           "project creation writes the .cfdw configuration file");
    for (const char* folder : {"geometry", "mesh", "case", "results", "logs", "autosave"}) {
        expect(std::filesystem::is_directory(projectDirectory / folder),
               std::string("project structure contains ") + folder + " directory");
    }
    expect_equal(project.configuration_file.filename().u8string(), "project.cfdw",
                 "project configuration has the stable project.cfdw name");

    ProjectOpenResult opened = store.open(project.configuration_file);
    expect_equal(opened.project.metadata.name, "Cylinder Flow Re100",
                 "opening restores the project name");
    expect_equal(opened.project.metadata.description,
                 "Initial description with equals = sign and backslash \\\nSecond line",
                 "configuration round-trip preserves escapes and multiline description");
    expect(!opened.recovery_available,
           "newly created projects do not report a recovery snapshot");

    opened.project.metadata.geometry_asset = "geometry/duct.step";
    opened.project.metadata.geometry_kind = "cad";
    opened.project.metadata.mesh_asset = "mesh/duct.msh";
    opened.project.metadata.mesh_kind = "gmsh41";
    opened.project.metadata.mesh_workspace = "mesh/ship_mesher_workspace";
    opened.project.metadata.physics_case = "case/OpenFOAM14";
    opened.project.metadata.active_case = "case/OpenFOAM14";
    opened.project.metadata.physics_summary = "laminar; rho=1000; mu=0.001";
    opened.project.metadata.engineering_model = "format=1\nmaterial_name=Water\ndensity=1000\n";
    opened.project.metadata.simulation_setup = serializeProjectSimulationSetup(ProjectSimulationSetup{});
    // Keep model-specific multiphase configurations separately so changing
    // the selected physics model cannot erase the inactive model's settings.
    opened.project.metadata.vof_model_setup = "model=vof\nphase_count=2\n";
    opened.project.metadata.eulerian_model_setup = "model=eulerian\nphase_count=3\n";
    store.save(opened.project);
    ProjectOpenResult workspaceRoundTrip = store.open(project.configuration_file);
    expect_equal(workspaceRoundTrip.project.metadata.geometry_asset, "geometry/duct.step",
                 "project workspace CAD asset reference persists");
    expect_equal(workspaceRoundTrip.project.metadata.mesh_asset, "mesh/duct.msh",
                 "project workspace mesh asset reference persists");
    expect_equal(workspaceRoundTrip.project.metadata.mesh_workspace, "mesh/ship_mesher_workspace",
                 "project mesh-preparation workspace reference persists separately from the active simulation case");
    expect_equal(workspaceRoundTrip.project.metadata.physics_summary, "laminar; rho=1000; mu=0.001",
                 "project workspace physics summary persists");
    expect_equal(workspaceRoundTrip.project.metadata.engineering_model,
                 "format=1\nmaterial_name=Water\ndensity=1000\n",
                 "versioned 3D engineering model configuration persists in the v1 project file");
    expect(!workspaceRoundTrip.project.metadata.simulation_setup.empty(),
           "versioned pre-case solution/monitor configuration persists in the existing v1 project format");
    expect_equal(workspaceRoundTrip.project.metadata.vof_model_setup,
                 "model=vof\nphase_count=2\n",
                 "VOF configuration cache persists independently in project metadata");
    expect_equal(workspaceRoundTrip.project.metadata.eulerian_model_setup,
                 "model=eulerian\nphase_count=3\n",
                 "Eulerian configuration cache persists independently in project metadata");
    testProjectSimulationSetupRoundTrip();

    workspaceRoundTrip.project.metadata.geometry_asset = "../outside.step";
    workspaceRoundTrip.project.metadata.geometry_kind = "cad";
    bool unsafeWorkspaceSaveRejected = false;
    try {
        store.save(workspaceRoundTrip.project);
    } catch (const ProjectError&) {
        unsafeWorkspaceSaveRejected = true;
    }
    expect(unsafeWorkspaceSaveRejected, "project save rejects unsafe workspace asset references before writing");

    bool windowsTraversalSaveRejected = false;
    workspaceRoundTrip.project.metadata.geometry_asset = "..\\outside.step";
    workspaceRoundTrip.project.metadata.geometry_kind = "cad";
    try {
        store.save(workspaceRoundTrip.project);
    } catch (const ProjectError&) {
        windowsTraversalSaveRejected = true;
    }
    expect(windowsTraversalSaveRejected,
           "project save rejects Windows-style traversal references on every host platform");

    bool driveReferenceSaveRejected = false;
    workspaceRoundTrip.project.metadata.geometry_asset = "C:outside.step";
    try {
        store.save(workspaceRoundTrip.project);
    } catch (const ProjectError&) {
        driveReferenceSaveRejected = true;
    }
    expect(driveReferenceSaveRejected,
           "project save rejects drive-relative paths on every host platform");

    opened.project.metadata.description = "Recovered metadata: stage = edited\\\nkept on two lines";
    opened.project.dirty = true;
    store.saveAutosave(opened.project);
    expect(store.hasRecoverableAutosave(opened.project),
           "autosave writes a recoverable snapshot for the same project ID");

    ProjectOpenResult afterInterruption = store.open(project.configuration_file);
    expect(afterInterruption.recovery_available,
           "opening a project detects a valid recovery snapshot");
    expect(store.recoverAutosave(afterInterruption.project),
           "recovery applies autosaved project metadata");
    expect_equal(afterInterruption.project.metadata.description,
                 "Recovered metadata: stage = edited\\\nkept on two lines",
                 "recovery restores the latest metadata content");
    expect(!std::filesystem::exists(ProjectStore::autosavePath(projectDirectory)),
           "successful recovery commits metadata and removes the autosave snapshot");

    afterInterruption.project.metadata.name = "Cylinder Flow Re100 Final";
    afterInterruption.project.dirty = true;
    store.save(afterInterruption.project);
    expect(!afterInterruption.project.dirty,
           "successful save clears the dirty state");
    ProjectOpenResult finalOpen = store.open(project.configuration_file);
    expect_equal(finalOpen.project.metadata.name, "Cylinder Flow Re100 Final",
                 "saved metadata persists after a subsequent open");
}

void testLegacyProjectV1WithoutWorkspaceReferences()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    const auto root = temporary.path() / "LegacyProject";
    std::filesystem::create_directories(root);
    const auto file = root / "project.cfdw";
    {
        std::ofstream output(file, std::ios::binary);
        output << "format_version=1\n"
               << "project_id=legacy-id\n"
               << "name=Legacy Project\n"
               << "description=Created before workspace references\n"
               << "created_utc=2026-01-01T00:00:00Z\n"
               << "modified_utc=2026-01-01T00:00:00Z\n"
               << "geometry_dir=geometry\nmesh_dir=mesh\ncase_dir=case\n"
               << "results_dir=results\nlogs_dir=logs\nautosave_dir=autosave\n";
    }
    const auto opened = ProjectStore{}.open(file);
    expect_equal(opened.project.metadata.name, "Legacy Project",
                 "legacy v1 project opens without workspace reference keys");
    expect(opened.project.metadata.geometry_asset.empty()
           && opened.project.metadata.mesh_asset.empty()
           && opened.project.metadata.mesh_workspace.empty()
           && opened.project.metadata.active_case.empty(),
           "legacy v1 project receives empty optional workspace references");
}

void testWorkspaceAssetCopyAndRestore()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    ProjectStore store;
    const auto project = store.create(temporary.path() / "Asset Project", "Asset Project");

    const auto externalGeometry = temporary.path() / "source-a" / "duct.step";
    std::filesystem::create_directories(externalGeometry.parent_path());
    {
        std::ofstream output(externalGeometry, std::ios::binary);
        output << "STEP fixture A";
    }

    const auto retainedGeometry = copyWorkspaceAssetIntoProject(
        project.directory, externalGeometry, "geometry");
    expect(std::filesystem::is_regular_file(retainedGeometry),
           "external geometry files are copied into the project asset directory");
    expect_equal(makeWorkspaceAssetReference(project.directory, retainedGeometry),
                 "geometry/duct.step",
                 "copied geometry receives a portable project-relative reference");
    expect(resolveWorkspaceAssetReference(project.directory, "geometry/duct.step") == retainedGeometry,
           "project-relative geometry references resolve to the retained asset");

    const auto sameProjectAsset = copyWorkspaceAssetIntoProject(
        project.directory, retainedGeometry, "geometry");
    expect(sameProjectAsset == retainedGeometry,
           "assets already inside the project are not duplicated on re-import");

    const auto externalDuplicate = temporary.path() / "source-b" / "duct.step";
    std::filesystem::create_directories(externalDuplicate.parent_path());
    {
        std::ofstream output(externalDuplicate, std::ios::binary);
        output << "STEP fixture B";
    }
    const auto retainedDuplicate = copyWorkspaceAssetIntoProject(
        project.directory, externalDuplicate, "geometry");
    expect(retainedDuplicate.filename().u8string() == "duct_2.step",
           "same-named external assets receive a collision-free filename");

    const auto externalPolyMesh = temporary.path() / "external-case" / "constant" / "polyMesh";
    std::filesystem::create_directories(externalPolyMesh);
    {
        std::ofstream points(externalPolyMesh / "points", std::ios::binary);
        points << "polyMesh points fixture";
    }
    const auto retainedPolyMesh = copyWorkspaceAssetIntoProject(
        project.directory, externalPolyMesh, "mesh", true);
    expect(std::filesystem::is_regular_file(retainedPolyMesh / "points"),
           "OpenFOAM polyMesh directories are copied recursively into the project");
    expect(resolveWorkspaceAssetReference(project.directory,
              makeWorkspaceAssetReference(project.directory, retainedPolyMesh)) == retainedPolyMesh,
           "project-relative directory references resolve to copied mesh folders");

    bool traversalRejected = false;
    try {
        static_cast<void>(resolveWorkspaceAssetReference(project.directory, "../outside.step"));
    } catch (const ProjectError&) {
        traversalRejected = true;
    }
    expect(traversalRejected, "workspace resolver rejects parent-directory traversal");

    bool windowsTraversalRejected = false;
    try {
        static_cast<void>(resolveWorkspaceAssetReference(project.directory, "..\\\\outside.step"));
    } catch (const ProjectError&) {
        windowsTraversalRejected = true;
    }
    expect(windowsTraversalRejected,
           "workspace resolver rejects Windows-style traversal on POSIX hosts");

    bool driveReferenceRejected = false;
    try {
        static_cast<void>(resolveWorkspaceAssetReference(project.directory, "C:outside.step"));
    } catch (const ProjectError&) {
        driveReferenceRejected = true;
    }
    expect(driveReferenceRejected,
           "workspace resolver rejects drive-relative paths on every host platform");

    bool unsupportedFolderRejected = false;
    try {
        static_cast<void>(copyWorkspaceAssetIntoProject(
            project.directory, externalGeometry, "../../outside"));
    } catch (const ProjectError&) {
        unsupportedFolderRejected = true;
    }
    expect(unsupportedFolderRejected, "workspace asset copy accepts only standard project folders");

    const auto symlinkSource = temporary.path() / "symlink-polyMesh";
    std::filesystem::create_directories(symlinkSource);
    std::error_code symlinkError;
    std::filesystem::create_symlink(externalGeometry, symlinkSource / "external.step", symlinkError);
    if (!symlinkError) {
        bool symlinkRejected = false;
        try {
            static_cast<void>(copyWorkspaceAssetIntoProject(
                project.directory, symlinkSource, "mesh", true));
        } catch (const ProjectError&) {
            symlinkRejected = true;
        }
        expect(symlinkRejected,
               "directory asset copy rejects symbolic links that could escape the project");
    } else {
        expect(true, "directory symlink security fixture unavailable on this host");
    }
}

void testMissingFilesAndCorruptConfigurations()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    ProjectStore store;
    auto project = store.create(temporary.path() / "MissingDirs", "Missing Dirs");

    std::filesystem::remove_all(project.directory / "results");
    ProjectOpenResult reopened = store.open(project.configuration_file);
    expect(std::filesystem::is_directory(project.directory / "results"),
           "opening recreates a missing standard project directory");
    expect(!reopened.warnings.empty(),
           "opening reports repaired project directories");

    bool missingRejected = false;
    try {
        static_cast<void>(store.open(temporary.path() / "missing" / "project.cfdw"));
    } catch (const ProjectError&) {
        missingRejected = true;
    }
    expect(missingRejected, "missing project configuration files fail with a ProjectError");

    const auto corruptDirectory = temporary.path() / "corrupt";
    std::filesystem::create_directories(corruptDirectory);
    const auto corruptPath = corruptDirectory / "project.cfdw";
    {
        std::ofstream corrupt(corruptPath);
        corrupt << "format_version=1\nname=Incomplete\n";
    }
    bool corruptRejected = false;
    try {
        static_cast<void>(store.open(corruptPath));
    } catch (const ProjectError&) {
        corruptRejected = true;
    }
    expect(corruptRejected, "incomplete project configuration files are rejected");

    const auto futureDirectory = temporary.path() / "future";
    std::filesystem::create_directories(futureDirectory);
    const auto futurePath = futureDirectory / "project.cfdw";
    {
        std::ofstream future(futurePath);
        future << "format_version=99\n";
    }
    bool futureRejected = false;
    try {
        static_cast<void>(store.open(futurePath));
    } catch (const ProjectError&) {
        futureRejected = true;
    }
    expect(futureRejected, "unsupported future project format versions are rejected");
}

void testDirectoryTraversalIsRejected()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    ProjectStore store;
    auto project = store.create(temporary.path() / "Valid", "Valid Project");
    const auto unsafeDirectory = temporary.path() / "Unsafe";
    std::filesystem::create_directories(unsafeDirectory);
    const auto unsafeFile = unsafeDirectory / "project.cfdw";
    std::ifstream source(project.configuration_file, std::ios::binary);
    std::string contents((std::istreambuf_iterator<char>(source)), std::istreambuf_iterator<char>());
    const std::string safeEntry = "geometry_dir=geometry";
    const auto entry = contents.find(safeEntry);
    if (entry != std::string::npos) {
        contents.replace(entry, safeEntry.size(), "geometry_dir=../../outside");
    }
    {
        std::ofstream output(unsafeFile, std::ios::binary);
        output << contents;
    }
    bool traversalRejected = false;
    try {
        static_cast<void>(store.open(unsafeFile));
    } catch (const ProjectError&) {
        traversalRejected = true;
    }
    expect(traversalRejected, "project configuration cannot redirect standard folders outside its root");

    bool wrongFilenameRejected = false;
    try {
        static_cast<void>(store.open(project.directory / "renamed.cfdw"));
    } catch (const ProjectError&) {
        wrongFilenameRejected = true;
    }
    expect(wrongFilenameRejected, "project configuration must use the canonical project.cfdw filename");

    const auto workspaceUnsafeDirectory = temporary.path() / "WorkspaceUnsafe";
    std::filesystem::create_directories(workspaceUnsafeDirectory);
    const auto workspaceUnsafePath = workspaceUnsafeDirectory / "project.cfdw";
    {
        std::ifstream validSource(project.configuration_file, std::ios::binary);
        std::string data((std::istreambuf_iterator<char>(validSource)), std::istreambuf_iterator<char>());
        const std::string safeReference = "geometry_asset=";
        const auto position = data.find(safeReference);
        if (position != std::string::npos) {
            const auto end = data.find('\n', position);
            data.replace(position, end - position, "geometry_asset=../outside.step");
        }
        std::ofstream invalidOutput(workspaceUnsafePath, std::ios::binary);
        invalidOutput << data;
    }
    bool workspaceTraversalRejected = false;
    try {
        static_cast<void>(store.open(workspaceUnsafePath));
    } catch (const ProjectError&) {
        workspaceTraversalRejected = true;
    }
    expect(workspaceTraversalRejected, "workspace asset references cannot escape the project directory");
}



void testBackendNeutralProcessInterface()
{
    using namespace cfdworkbench::backends;
    static_assert(std::is_abstract_v<IProcessBackend>, "backend interface must remain abstract");
    class TestBackend final : public IProcessBackend {
    public:
        std::string backendName() const override { return "test-backend"; }
        bool isRunning() const noexcept override { return running; }
        void launch(const BackendCommand& value) override
        {
            lastCommand = value;
            running = true;
        }
        void terminate() override { running = false; }
        bool running = false;
        BackendCommand lastCommand;
    } backend;

    BackendCommand command{"foamRun", {"-help"}, "/case"};
    backend.launch(command);
    expect_equal(backend.backendName(), "test-backend", "backend-neutral process interface exposes a stable backend name");
    expect(backend.isRunning(), "backend-neutral process interface exposes running state");
    expect_equal(backend.lastCommand.executable, "foamRun", "backend-neutral process interface passes executable and arguments");
    backend.terminate();
    expect(!backend.isRunning(), "backend-neutral process interface exposes termination");
}

void testWslDistributionParsing()
{
    using namespace cfdworkbench::openfoam;
    const std::string output =
        "  NAME              STATE           VERSION\r\n"
        "* Ubuntu-24.04      Running         2\r\n"
        "  Ubuntu-22.04      Stopped         1\r\n"
        "  docker-desktop    Stopped         2\r\n";
    const auto parsed = parseWslDistributionList(output);
    expect(parsed.size() == 3U, "WSL distribution parser reads all listed distributions");
    expect(parsed[0].isUbuntu(), "WSL distribution parser recognizes Ubuntu names");
    expect(parsed[0].isWsl2(), "WSL distribution parser identifies WSL2");
    expect_equal(parsed[0].state, "Running (default)", "WSL parser preserves the default distribution marker");
    expect(!parsed[1].isWsl2(), "WSL parser distinguishes WSL1 from WSL2");

    std::string utf16 = "\xFF\xFE";
    for (const unsigned char ch : output) {
        utf16.push_back(static_cast<char>(ch));
        utf16.push_back('\0');
    }
    const auto utf16Parsed = parseWslDistributionList(utf16);
    expect(utf16Parsed.size() == 3U, "WSL distribution parser handles UTF-16LE wsl.exe output");
    expect_equal(utf16Parsed[0].name, "Ubuntu-24.04", "UTF-16LE distribution names decode correctly");
}

void testOpenFoamProbeParsing()
{
    using namespace cfdworkbench::openfoam;
    const std::string probe =
        "__CFDW_OS_ID__=ubuntu\n"
        "__CFDW_OS_NAME__=Ubuntu 24.04.5 LTS\n"
        "__CFDW_OF_VERSION__=14\n"
        "__CFDW_FOAMRUN__=/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun\n";
    const auto result = parseOpenFoamProbe(probe);
    expect(result.isUbuntu(), "OpenFOAM probe parser recognizes Ubuntu");
    expect(result.hasOpenFoam(), "OpenFOAM probe parser requires version and foamRun path");
    expect_equal(result.openfoam_version, "14", "OpenFOAM probe parser reads Foundation version");
    expect_equal(result.foam_run_path,
                 "/opt/openfoam14/platforms/linux64GccDPInt32Opt/bin/foamRun",
                 "OpenFOAM probe parser reads foamRun executable path");
    const auto incomplete = parseOpenFoamProbe("__CFDW_OS_ID__=ubuntu\n__CFDW_OF_VERSION__=14\n");
    expect(!incomplete.hasOpenFoam(), "OpenFOAM is not reported without a foamRun executable path");
}

void testWindowsWslPathConversions()
{
    using namespace cfdworkbench::openfoam;
    expect_equal(windowsPathToWsl("C:\\CFDWorkbench\\My Project", "Ubuntu-24.04"),
                 "/mnt/c/CFDWorkbench/My Project",
                 "Windows drive paths convert to WSL mount paths");
    expect_equal(windowsPathToWsl(
                     "C:\\Users\\MAYANK BAROLIYA\\OneDrive\\Documents\\CFDWorkbenchProjects\\test",
                     "Ubuntu-24.04"),
                 "/mnt/c/Users/MAYANK BAROLIYA/OneDrive/Documents/CFDWorkbenchProjects/test",
                 "OneDrive paths preserve spaces and the exact Windows username");
    expect_equal(windowsPathToWsl("D:/data/mesh.msh", "Ubuntu-24.04"),
                 "/mnt/d/data/mesh.msh",
                 "Forward-slash Windows drive paths convert to WSL mount paths");
    expect_equal(windowsPathToWsl("\\\\wsl.localhost\\Ubuntu-24.04\\home\\user\\case",
                                  "Ubuntu-24.04"),
                 "/home/user/case",
                 "WSL UNC paths convert to Linux paths");
    expect_equal(windowsPathToWsl("\\\\wsl$\\Ubuntu-24.04\\home\\user\\case",
                                  "Ubuntu-24.04"),
                 "/home/user/case",
                 "Legacy WSL UNC paths convert to Linux paths");
    expect_equal(windowsPathToWsl("C:\\", "Ubuntu-24.04"),
                 "/mnt/c",
                 "Windows drive roots map to the WSL mount root");
    expect_equal(wslPathToWindows("/mnt/c/CFDWorkbench/case", "Ubuntu-24.04"),
                 "C:\\CFDWorkbench\\case",
                 "WSL mounted Windows drive paths convert to Windows paths");
    expect_equal(wslPathToWindows("/home/user/case", "Ubuntu-24.04"),
                 "\\\\wsl.localhost\\Ubuntu-24.04\\home\\user\\case",
                 "Linux-native WSL paths convert to WSL UNC paths");

    bool mismatchRejected = false;
    try {
        static_cast<void>(windowsPathToWsl("\\\\wsl.localhost\\Ubuntu-22.04\\home\\user",
                                           "Ubuntu-24.04"));
    } catch (const std::invalid_argument&) {
        mismatchRejected = true;
    }
    expect(mismatchRejected, "WSL UNC paths for a different distribution are rejected");

    bool relativeRejected = false;
    try {
        static_cast<void>(windowsPathToWsl("relative\\mesh.msh", "Ubuntu-24.04"));
    } catch (const std::invalid_argument&) {
        relativeRejected = true;
    }
    expect(relativeRejected, "relative Windows paths are rejected");
}

void testSafeWslCommandArgumentConstruction()
{
    using namespace cfdworkbench::openfoam;
    WslLaunchParameters parameters;
    parameters.distribution = "Ubuntu-24.04";
    parameters.bashrc_path = "/opt/openfoam14/etc/bashrc";
    parameters.working_directory = "/mnt/c/CFDWorkbench/My Project";
    parameters.program = "foamRun";
    parameters.arguments = {"-help", "value with spaces", "$(touch /tmp/not-executed)"};
    const auto args = buildWslLaunchArguments(parameters);
    expect(args.size() == 13U, "WSL command builder creates an argv vector with separately passed arguments");
    expect_equal(args[0], "-d", "WSL command builder selects the distribution explicitly");
    expect_equal(args[2], "--exec", "WSL command builder uses exec instead of shell string concatenation");
    expect_equal(args[3], "bash", "WSL command builder invokes Bash explicitly");
    expect_equal(args[4], "-c", "WSL command builder avoids login-shell profile side effects");
    expect_equal(args[7], "/opt/openfoam14/etc/bashrc", "WSL command builder passes bashrc as a distinct argument");
    expect_equal(args[8], "/mnt/c/CFDWorkbench/My Project", "WSL command builder preserves spaces in the working directory as one argument");
    expect_equal(args[11], "value with spaces", "WSL command builder preserves spaces inside a single argument");
    parameters.working_directory = "/mnt/c/Users/MAYANK BAROLIYA/OneDrive/Documents/CFDWorkbenchProjects/test";
    const auto oneDriveArgs = buildWslLaunchArguments(parameters);
    expect_equal(oneDriveArgs[8], parameters.working_directory,
                 "WSL command builder passes the complete OneDrive path and spaced username without shell splitting");
    parameters.working_directory = "/mnt/c/CFDWorkbench/My Project";
    expect_equal(args[12], "$(touch /tmp/not-executed)", "Shell metacharacters remain data in an argv element");

    parameters.program = "foamRun;touch";
    bool commandRejected = false;
    try {
        static_cast<void>(buildWslLaunchArguments(parameters));
    } catch (const std::invalid_argument&) {
        commandRejected = true;
    }
    expect(commandRejected, "invalid command names containing shell separators are rejected");

    parameters.program = "foamRun";
    parameters.distribution = "-Ubuntu";
    bool distributionRejected = false;
    try {
        static_cast<void>(buildWslLaunchArguments(parameters));
    } catch (const std::invalid_argument&) {
        distributionRejected = true;
    }
    expect(distributionRejected, "unsafe WSL distribution tokens are rejected");

    parameters.distribution = "Ubuntu-24.04";
    parameters.bashrc_path = "relative/bashrc";
    bool bashrcRejected = false;
    try {
        static_cast<void>(buildWslLaunchArguments(parameters));
    } catch (const std::invalid_argument&) {
        bashrcRejected = true;
    }
    expect(bashrcRejected, "relative OpenFOAM bashrc paths are rejected");

    parameters.bashrc_path = "/opt/openfoam14/etc/bashrc";
    parameters.working_directory = "relative/case";
    bool workingDirectoryRejected = false;
    try {
        static_cast<void>(buildWslLaunchArguments(parameters));
    } catch (const std::invalid_argument&) {
        workingDirectoryRejected = true;
    }
    expect(workingDirectoryRejected, "relative WSL working directories are rejected");

    parameters.working_directory.clear();
    parameters.arguments = {std::string("bad\0argument", 12)};
    bool nulArgumentRejected = false;
    try {
        static_cast<void>(buildWslLaunchArguments(parameters));
    } catch (const std::invalid_argument&) {
        nulArgumentRejected = true;
    }
    expect(nulArgumentRejected, "NUL bytes in command arguments are rejected");
}

void testNoOverwriteAndAutosaveIdentity()
{
    using namespace cfdworkbench::core;
    TemporaryDirectory temporary;
    ProjectStore store;
    auto original = store.create(temporary.path() / "Original", "Original");

    bool existingRejected = false;
    try {
        static_cast<void>(store.create(original.directory, "Replacement"));
    } catch (const ProjectError&) {
        existingRejected = true;
    }
    expect(existingRejected, "project creation refuses to overwrite an existing directory");

    Project unrelated = original;
    unrelated.metadata.id = "different-project-id";
    store.saveAutosave(unrelated);
    expect(!store.hasRecoverableAutosave(original),
           "autosave from a different project ID is not offered for recovery");
    store.discardAutosave(original);
}


std::string readFile(const std::filesystem::path& path)
{
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void testOpenFoamCaseGeneration()
{
    using namespace cfdworkbench::openfoam;
    TemporaryDirectory temporary;
    OpenFoamCaseGenerator generator;

    OpenFoamCaseConfiguration config;
    config.caseName = "ChannelFlow";
    config.targetDirectory = temporary.path() / "VelocityDrivenChannel";
    config.mesh.length = 2.0;
    config.mesh.height = 0.1;
    config.mesh.thickness = 0.001;
    config.mesh.cellsX = 160;
    config.mesh.cellsY = 32;
    config.kinematicViscosity = 1.0e-5;
    config.inletVelocity = 0.75;
    config.timeMode = CaseTimeMode::Steady;
    config.boundaryMode = ChannelBoundaryMode::VelocityInletPressureOutlet;
    config.endTime = 250;
    config.deltaT = 1;
    config.writeInterval = 25;

    expect(OpenFoamCaseGenerator::validateConfiguration(config).empty(),
           "valid velocity-driven case settings pass configuration validation");
    const auto generated = generator.generate(config);
    expect(generated.filesWritten.size() == 9U,
           "generator writes eight OpenFOAM dictionaries and one ownership marker");
    expect(generated.caseDirectory == std::filesystem::absolute(config.targetDirectory),
           "generator returns the normalized absolute case directory");
    expect(OpenFoamCaseGenerator::validateGeneratedCase(generated.caseDirectory).empty(),
           "generated velocity-driven case passes structural validation");

    const auto control = readFile(generated.caseDirectory / "system/controlDict");
    const auto schemes = readFile(generated.caseDirectory / "system/fvSchemes");
    expect(schemes.find("d2dt2Schemes\n{\n    default         Euler;") != std::string::npos,
           "generated base case writes Foundation 14 d2dt2Schemes/default Euler");
    const auto solution = readFile(generated.caseDirectory / "system/fvSolution");
    const auto physical = readFile(generated.caseDirectory / "constant/physicalProperties");
    const auto momentum = readFile(generated.caseDirectory / "constant/momentumTransport");
    const auto velocity = readFile(generated.caseDirectory / "0/U");
    const auto pressure = readFile(generated.caseDirectory / "0/p");
    const auto block = readFile(generated.caseDirectory / "system/blockMeshDict");

    expect(control.find("solver          incompressibleFluid;") != std::string::npos,
           "controlDict selects the Foundation 14 incompressibleFluid module");
    expect(control.find("endTime         250;") != std::string::npos
           && control.find("deltaT          1;") != std::string::npos
           && control.find("writeInterval   25;") != std::string::npos,
           "controlDict contains configured end time, time increment and write interval");
    expect(schemes.find("default         steadyState;") != std::string::npos,
           "steady case selects the steadyState time discretization");
    expect(schemes.find("div(phi,U)") != std::string::npos,
           "fvSchemes defines the incompressible velocity convection scheme");
    expect(solution.find("PIMPLE") != std::string::npos
           && solution.find("nOuterCorrectors  1;") != std::string::npos,
           "fvSolution contains Foundation 14 steady PIMPLE controls");
    expect(physical.find("viscosityModel  constant;") != std::string::npos
           && physical.find("nu              1e-05;") != std::string::npos,
           "physicalProperties stores the configured kinematic viscosity");
    expect(momentum.find("simulationType  laminar;") != std::string::npos,
           "momentumTransport selects laminar flow");
    expect(velocity.find("type            fixedValue;") != std::string::npos
           && velocity.find("value           uniform (0.75 0 0);") != std::string::npos,
           "velocity inlet patch is generated from the selected inlet speed");
    expect(pressure.find("type            zeroGradient;") != std::string::npos,
           "velocity-driven case uses zeroGradient pressure at inlet");
    expect(block.find("hex (0 1 2 3 4 5 6 7) (160 32 1)") != std::string::npos
           && block.find("type empty;") != std::string::npos,
           "blockMeshDict generates a one-cell-thick 2D channel mesh");

    std::filesystem::create_directories(generated.caseDirectory / "results" / "7.5");
    {
        std::ofstream sentinel(generated.caseDirectory / "results" / "7.5" / "keep.txt");
        sentinel << "preserve results";
    }
    auto regenerated = config;
    regenerated.inletVelocity = 1.25;
    const auto updated = generator.generate(regenerated);
    expect(updated.filesWritten.size() == 9U,
           "a managed generated case can be regenerated");
    expect(readFile(generated.caseDirectory / "0/U").find("1.25 0 0") != std::string::npos,
           "regeneration updates the generated velocity field");
    expect(std::filesystem::is_regular_file(generated.caseDirectory / "results/7.5/keep.txt"),
           "regeneration preserves existing simulation result data");

    OpenFoamCaseConfiguration pressureDriven = config;
    pressureDriven.caseName = "PoiseuilleChannel";
    pressureDriven.targetDirectory = temporary.path() / "PressureDrivenChannel";
    pressureDriven.boundaryMode = ChannelBoundaryMode::PressureDriven;
    pressureDriven.inletKinematicPressure = 0.06;
    pressureDriven.timeMode = CaseTimeMode::Transient;
    pressureDriven.endTime = 10.0;
    pressureDriven.deltaT = 0.001;
    pressureDriven.writeInterval = 100;
    const auto pressureResult = generator.generate(pressureDriven);
    const auto pressureVelocity = readFile(pressureResult.caseDirectory / "0/U");
    const auto pressureField = readFile(pressureResult.caseDirectory / "0/p");
    const auto transientSchemes = readFile(pressureResult.caseDirectory / "system/fvSchemes");
    const auto transientSolution = readFile(pressureResult.caseDirectory / "system/fvSolution");
    expect(pressureVelocity.find("type            zeroGradient;") != std::string::npos,
           "pressure-driven case uses zeroGradient velocity at inlet");
    expect(pressureField.find("value           uniform 0.06;") != std::string::npos,
           "pressure-driven case writes the configured inlet kinematic pressure");
    expect(transientSchemes.find("default         Euler;") != std::string::npos,
           "transient case selects first-order implicit Euler time discretization");
    expect(transientSolution.find("nOuterCorrectors  2;") != std::string::npos,
           "transient case receives the configured two-pass PIMPLE controls");

    const double meanVelocity = OpenFoamCaseGenerator::poiseuilleMeanVelocity(0.06, 0.02, 1e-5, 2.0);
    const double maximumVelocity = OpenFoamCaseGenerator::poiseuilleMaximumVelocity(0.06, 0.02, 1e-5, 2.0);
    expect(std::abs(meanVelocity - 0.1) < 1e-12,
           "Poiseuille analytical reference mean velocity matches the closed-form value");
    expect(std::abs(maximumVelocity - 0.15) < 1e-12,
           "Poiseuille analytical reference peak velocity matches 1.5 times the mean");
    expect(std::abs((meanVelocity * 2.0 * 0.02 / 1e-5) - 400.0) < 1e-10,
           "Poiseuille reference Reynolds number is consistent with hydraulic diameter");

    OpenFoamCaseConfiguration invalid = config;
    invalid.targetDirectory = temporary.path() / "Invalid";
    invalid.mesh.height = 0.0;
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "zero channel height is rejected before writing files");
    invalid = config;
    invalid.caseName = "../escape";
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "case names containing path traversal are rejected");
    invalid = config;
    invalid.mesh.cellsX = 0;
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "zero mesh cell count is rejected");
    invalid = config;
    invalid.kinematicViscosity = std::numeric_limits<double>::infinity();
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "non-finite kinematic viscosity is rejected");
    invalid = config;
    invalid.timeMode = static_cast<CaseTimeMode>(99);
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "unknown time-mode enum values are rejected");
    invalid = config;
    invalid.boundaryMode = static_cast<ChannelBoundaryMode>(99);
    expect(!OpenFoamCaseGenerator::validateConfiguration(invalid).empty(),
           "unknown boundary-mode enum values are rejected");

    const auto userDirectory = temporary.path() / "UserCase";
    std::filesystem::create_directories(userDirectory);
    { std::ofstream userFile(userDirectory / "important.txt"); userFile << "do not overwrite"; }
    invalid = config;
    invalid.targetDirectory = userDirectory;
    bool overwritePrevented = false;
    try { static_cast<void>(generator.generate(invalid)); }
    catch (const CaseGenerationError&) { overwritePrevented = true; }
    expect(overwritePrevented,
           "generator refuses to write into a non-empty directory it does not own");
    expect(readFile(userDirectory / "important.txt") == "do not overwrite",
           "refusing an unmanaged target leaves its existing file unchanged");
}

} // namespace

int main()
{
    using cfdworkbench::core::application_name;
    using cfdworkbench::core::application_version;
    expect_equal(application_name(), "CFD Workbench", "application name is stable");
    expect_equal(application_version(), "0.8.0", "application version matches the Phase 7 CMake version");

    testNameValidation();
    testCreateSaveOpenAndRecovery();
    testLegacyProjectV1WithoutWorkspaceReferences();
    testWorkspaceAssetCopyAndRestore();
    testMissingFilesAndCorruptConfigurations();
    testDirectoryTraversalIsRejected();
    testNoOverwriteAndAutosaveIdentity();
    testWslDistributionParsing();
    testOpenFoamProbeParsing();
    testWindowsWslPathConversions();
    testSafeWslCommandArgumentConstruction();
    testBackendNeutralProcessInterface();
    testOpenFoamCaseGeneration();

    if (failures != 0) {
        std::cerr << failures << " of " << checks << " core contract check(s) failed.\n";
        return 1;
    }
    std::cout << "All " << checks << " core contract checks passed.\n";
    return 0;
}
