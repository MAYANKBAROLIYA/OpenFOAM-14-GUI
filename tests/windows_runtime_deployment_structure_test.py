"""Verify the app-local Windows Qt/VTK runtime deployment contract."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
cmake = (root / "CMakeLists.txt").read_text(encoding="utf-8")
checks = {
    "VTK runtime DLL dependency graph is deployed beside CFDWorkbench":
        "TARGET_RUNTIME_DLLS:CFDWorkbench" in cmake
        and "Deploying linked Qt/VTK runtime DLLs beside CFDWorkbench.exe" in cmake,
    "VTK imported configuration runtime paths are copied":
        "IMPORTED_LOCATION_RELEASE" in cmake
        and "${_cfdw_vtk_runtime_dll}" in cmake,
    "VTK runtime deployment is conditional on embedded VTK":
        "if(WIN32 AND CFDWORKBENCH_WITH_VTK)" in cmake,
    "Qt windeployqt deployment remains enabled":
        "windeployqt" in cmake and "--compiler-runtime" in cmake,
    "Qt install deployment script remains enabled":
        "qt_generate_deploy_app_script" in cmake,
    "Native GUI smoke test is registered when GUI is built":
        "add_test(NAME qt_widgets_startup_smoke" in cmake
        and "--self-test" in cmake,
    "Strict VTK build gate remains available":
        "CFDWORKBENCH_REQUIRE_VTK" in cmake,
}
failed = []
for label, ok in checks.items():
    print(f"{'PASS' if ok else 'FAIL'}: {label}")
    if not ok:
        failed.append(label)
if failed:
    raise SystemExit(f"{len(failed)} Windows runtime deployment checks failed")
print(f"PASS: all {len(checks)} Windows runtime deployment checks")
