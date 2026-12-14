from pathlib import Path

root = Path(__file__).resolve().parents[1]
required = {
    "src/backends/openfoam/case_generator.h": [
        "OpenFoamCaseConfiguration", "ChannelBoundaryMode", "CaseTimeMode",
        "validateConfiguration", "validateGeneratedCase", "poiseuilleMeanVelocity"
    ],
    "src/backends/openfoam/case_generator.cpp": [
        "solver          incompressibleFluid;", "viscosityModel  constant;",
        "simulationType  laminar;", "steadyState", "Euler",
        "blockMeshDict", "frontAndBack", "writeAtomically", "markerName"
    ],
    "src/ui/case_generator_dialog.h": ["class CaseGeneratorDialog", "configuration() const"],
    "src/ui/case_generator_dialog.cpp": [
        "Generate Case", "Velocity inlet / pressure outlet",
        "Kinematic viscosity", "Write every N time steps", "updateTimeModePresentation"
    ],
    "scripts/validate-openfoam-case.sh": ["blockMesh", "checkMesh", "foamDictionary", "foamRun"],
    "scripts/verify-phase4.ps1": ["windows-debug", "windows-release", "verify-phase3.ps1"],
    "docs/OPENFOAM_CASE_GENERATION.md": [
        "Foundation 14", "physicalProperties", "momentumTransport", "incompressibleFluid",
        "blockMesh", "Poiseuille", "foamDictionary"
    ],
    "docs/PHASE_04_REPORT.md": ["Implemented", "Portable tests", "Windows acceptance pending"],
    "docs/handoffs/PHASE_04_HANDOFF.md": ["Current checkpoint: Phase 4", "Next phase — Phase 5"],
    "docs/HANDOFF_CURRENT.md": ["Current checkpoint: Milestone 6", "Next milestone — Milestone 7", "Milestone 3 — 3D meshing"],
}

errors = []
for relative, tokens in required.items():
    path = root / relative
    if not path.is_file():
        errors.append(f"Missing required file: {relative}")
        continue
    content = path.read_text(encoding="utf-8")
    for token in tokens:
        if token not in content:
            errors.append(f"{relative} is missing contract token: {token}")

cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
settings = (root / "cmake/ProjectSettings.cmake").read_text(encoding="utf-8")
main_window = (root / "src/app/main_window.cpp").read_text(encoding="utf-8")
main_header = (root / "src/app/main_window.h").read_text(encoding="utf-8")
main_cpp = (root / "src/main.cpp").read_text(encoding="utf-8")
for token in ["src/ui/case_generator_dialog.cpp", "phase4_case_generator_structure"]:
    if token not in cmake:
        errors.append(f"CMakeLists.txt is missing Phase 4 integration: {token}")
for token in ["src/backends/openfoam/case_generator.cpp", "src/backends/openfoam/case_generator.h"]:
    if token not in settings:
        errors.append(f"ProjectSettings.cmake is missing the case generator core: {token}")
for token in ["actionGenerateOpenFoamCase", "generateOpenFoamCase()", "CaseGeneratorDialog"]:
    if token not in main_window:
        errors.append(f"Main window is missing Phase 4 case-generator wiring: {token}")
if "generateOpenFoamCase" not in main_header:
    errors.append("Main window header is missing generateOpenFoamCase declaration")
if "Qt Widgets Phase 6 UI contract smoke test passed" not in main_cpp:
    errors.append("GUI startup smoke test label is not updated for Phase 5")

dialog_ui = (root / "src/ui/case_generator_dialog.cpp").read_text(encoding="utf-8")
if "Pressure-driven channel (Poiseuille reference)" in dialog_ui or "ChannelBoundaryMode::PressureDriven" in dialog_ui:
    errors.append("The legacy Poiseuille reference mode must not be exposed in the GUI dialog")

if errors:
    for error in errors:
        print(f"FAIL: {error}")
    raise SystemExit(1)

print("PASS: Phase 4 generator, GUI wiring, OpenFOAM validation scripts and handoff structure verified.")
