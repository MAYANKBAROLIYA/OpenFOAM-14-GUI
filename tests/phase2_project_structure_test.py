from pathlib import Path

root = Path(__file__).resolve().parents[1]
required = {
    "src/core/project_store.h": ["class ProjectStore", "saveAutosave", "recoverAutosave", "isValidProjectName"],
    "src/core/project_store.cpp": ["writeAtomically", "format_version", "project.autosave.cfdw", "ensureProjectDirectories"],
    "src/ui/project_dialog.h": ["class ProjectDialog", "projectName", "parentDirectory"],
    "src/app/main_window.h": ["createProject", "openProjectFile", "autosaveActiveProject", "m_activeProject"],
    "docs/PHASE_02_REPORT.md": ["Acceptance", "Handoff summary", "Known limitations"],
    "docs/handoffs/PHASE_02_HANDOFF.md": ["Current checkpoint: Phase 2", "Next phase: Phase 3"],
    "releases/Phase_02/RELEASE_NOTES.md": ["v0.3.0-phase2", "verify-phase2.ps1"],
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
            errors.append(f"{relative} is missing expected contract token: {token}")

cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
project_settings = (root / "cmake/ProjectSettings.cmake").read_text(encoding="utf-8")
for token in ["src/ui/project_dialog.cpp", "phase2_project_structure"]:
    if token not in cmake:
        errors.append(f"CMakeLists.txt is missing Phase 2 integration: {token}")
for token in ["src/core/project_store.cpp", "src/core/project_store.h"]:
    if token not in project_settings:
        errors.append(f"cmake/ProjectSettings.cmake is missing Phase 2 core integration: {token}")

if errors:
    for error in errors:
        print(f"FAIL: {error}")
    raise SystemExit(1)

print("PASS: Phase 2 project-service, UI integration, report and handoff structure verified.")
