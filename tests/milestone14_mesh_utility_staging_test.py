#!/usr/bin/env python3
"""Regression contracts for Foundation 14 mesh-utility execution."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")

main = read("src/app/main_window.cpp")
panel = read("src/ui/openfoam_panel.cpp")
runner = read("src/backends/openfoam/wsl_process_runner.cpp")
runner_h = read("src/backends/openfoam/wsl_process_runner.h")
wsl = read("src/backends/openfoam/wsl_utils.cpp")
wsl_h = read("src/backends/openfoam/wsl_utils.h")

checks = {
    "blockMesh no longer receives unsupported -overwrite":
        'runCaseUtility(caseDirectory, QStringLiteral("blockMesh"), {})' in main
        and 'runCaseUtility(caseDirectory, QStringLiteral("blockMesh"),\n                                        {QStringLiteral("-overwrite")})' not in main,
    "snappyHexMesh is invoked without the unsupported positive -overwrite switch":
        'runMeshUtility(QStringLiteral("snappyHexMesh"), QStringLiteral("snappyHexMeshDict"), {})' in main
        and 'Foundation 14 snappyHexMesh overwrites the existing mesh by default.' in main,
    "snappy validates a triangulated surface file rather than only the directory":
        'hasTriangulatedSurface' in main and 'extension == QStringLiteral("stl")' in main
        and 'extension == QStringLiteral("obj")' in main and 'extension == QStringLiteral("vtk")' in main,
    "snappy rejects planar meshes with empty patches before invocation":
        'emptyPatchPattern' in main and 'snappyHexMesh requires a fully 3-D background mesh' in main,
    "case utility UI uses dedicated staged utility runner":
        'runOpenFoamCaseUtility(program, arguments' in panel
        and 'void runOpenFoamCaseUtility(' in runner_h
        and 'void WslProcessRunner::runOpenFoamCaseUtility(' in runner,
    "utility wrapper stages whitespace paths in WSL /tmp":
        'mktemp -d /tmp/cfdw-mesh-utility.XXXXXX' in wsl
        and '*[[:space:]]*' in wsl and 'tar --exclude=\'./.cfdworkbench\'' in wsl,
    "mesh outputs use unique transaction paths and retain rollback backups":
        'commit_directory()' in wsl and '.cfdw-new.XXXXXX' in wsl
        and '.cfdw-backup.$$.$RANDOM' in wsl and 'restore_directory_backup' in wsl,
    "Windows-mounted mesh copy-back falls back from directory rename to verified content copy":
        'target_fs_type=$(stat -f -c %T' in wsl and 'Windows-mounted directory rename was denied' in wsl
        and 'copy_directory_contents' in wsl and 'directory_manifest' in wsl,
    "failed synchronization retains recoverable candidate and diagnostics":
        'recoverable generated mesh candidate' in wsl and 'sync-failure.txt' in wsl,
    "utility failure retains diagnostic artifacts and does not replace original mesh":
        'failed-runs/${stamp}' in wsl and 'original mesh was not replaced' in wsl,
    "mesh utility output copyback is scoped by utility type":
        'blockMesh|snappyHexMesh|extrudeMesh|topoSet|createPatch|renumberMesh|transformPoints' in wsl
        and 'surfaceFeatureExtract)' in wsl and 'foamPostProcess)' in wsl,
    "case utility launch parameters are declared and built":
        'struct WslCaseUtilityLaunchParameters' in wsl_h
        and 'buildWslCaseUtilityLaunchArguments' in wsl_h
        and 'buildWslCaseUtilityLaunchArguments(parameters)' in runner,
}

failed = [name for name, passed in checks.items() if not passed]
for name, passed in checks.items():
    print(f"{'PASS' if passed else 'FAIL'}: {name}")
if failed:
    raise SystemExit(f"{len(failed)} mesh-utility integration regression(s) failed")
print(f"PASS: {len(checks)} mesh-utility staging and snappyHexMesh checks")
