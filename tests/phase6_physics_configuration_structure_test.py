from pathlib import Path

root = Path(__file__).resolve().parents[1]

required_tokens = {
    "src/backends/openfoam/physics_configuration.h": [
        "enum class TurbulenceModel", "KEpsilon", "KOmegaSST",
        "enum class BoundaryRole", "struct PhysicsConfiguration",
        "class PhysicsConfigurationService", "discoverPatches", "validateConfiguration",
    ],
    "src/backends/openfoam/physics_configuration.cpp": [
        "kinematicViscosity", "momentumTransport", "kOmegaSST", "kEpsilon",
        "pRefCell", "pRefValue", "nutkWallFunction", "epsilonWallFunction",
        "omegaWallFunction", "backupDirectory", "writeAtomically",
    ],
    "src/ui/physics_setup_dialog.h": ["class PhysicsSetupDialog", "configuration()"],
    "src/ui/physics_setup_dialog.cpp": [
        "fluidDensitySpin", "nuSpin", "turbulenceModelCombo",
        "physicsBoundaryPatchTable", "pressureReferenceCellSpin", "turbulenceIntensitySpin",
        "applyPhysicsButton",
    ],
    "src/app/main_window.cpp": [
        "void MainWindow::configurePhysics()", "PhysicsConfigurationService::discoverPatches",
        "PhysicsConfigurationScope::Materials", "service.apply(configuration, scope)",
        "PhysicsConfigurationScope::Materials", "PhysicsConfigurationScope::FluidModels",
        "PhysicsConfigurationScope::BoundaryConditions", "PhysicsConfigurationScope::Initialization",
        "actionPhysicsSetup", "actionMaterials", "actionBoundaryConditions",
        "source_path.parent_path().parent_path()",
    ],
    "src/app/main_window.h": ["void configurePhysics();", "m_physicsSetupAction"],
    "scripts/validate-phase6-physics.sh": [
        "WM_PROJECT_VERSION", "foamDictionary", "constant/physicalProperties",
        "constant/momentumTransport", "kOmegaSST", "kEpsilon",
    ],
    "scripts/verify-phase6.ps1": ["verify-phase5.ps1", "ValidateCase", "validate-phase6-physics.sh"],
}

for relative, tokens in required_tokens.items():
    path = root / relative
    if not path.is_file():
        raise SystemExit(f"FAIL: required Phase 6 file missing: {relative}")
    content = path.read_text(encoding="utf-8")
    for token in tokens:
        if token not in content:
            raise SystemExit(f"FAIL: {relative} does not contain required token {token!r}")

cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
for token in [
    "VERSION 0.8.0", "src/ui/physics_setup_dialog.cpp",
    "cfdworkbench_physics_configuration_tests", "phase6_physics_configuration_structure",
]:
    if token not in cmake:
        raise SystemExit(f"FAIL: CMakeLists.txt missing {token!r}")

print("PASS: Phase 6 physics service, Qt setup dialog, MainWindow actions, validation scripts and CMake integration structure verified.")
