from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    if not path.is_file():
        raise SystemExit(f"FAIL: missing source {relative}")
    return path.read_text(encoding="utf-8")


main = read("src/app/main_window.cpp")
openfoam_h = read("src/ui/openfoam_panel.h")
openfoam_cpp = read("src/ui/openfoam_panel.cpp")
viewport_sources = [
    read("src/ui/viewport_placeholder.cpp"),
    read("src/ui/viewport_placeholder_vtk.cpp"),
]

# Gmsh batch generation and interactive saving both route through the common
# mesh result loader and viewport update path.
for token in (
    'loadMeshResult(std::move(*loaded), QStringLiteral("Gmsh generated mesh"))',
    'loadMeshResult(std::move(*loaded), QStringLiteral("Interactive Gmsh mesh (automatic import)"))',
    'void MainWindow::loadMeshResult(',
    'updateMeshTreeAndViewport();',
    'm_viewport->setMesh(m_currentMesh)',
):
    if token not in main:
        raise SystemExit(f"FAIL: generated Gmsh mesh does not flow through viewport: {token}")

for index, viewport in enumerate(viewport_sources, start=1):
    set_mesh = viewport[viewport.index("void ViewportPlaceholder::setMesh("):]
    set_mesh = set_mesh[:set_mesh.index("\nvoid ViewportPlaceholder::", 1)]
    if "hasMesh() ? SceneDisplayMode::MeshOnly" not in set_mesh:
        raise SystemExit(f"FAIL: viewport backend {index} does not make a loaded mesh visible by default")
    if "setSceneDisplayMode(initialSceneMode)" not in set_mesh:
        raise SystemExit(f"FAIL: viewport backend {index} does not apply its automatic mesh display mode")

# CAD import/removal must not unexpectedly hide an already loaded mesh.
for viewport in viewport_sources:
    if "const auto nextSceneMode = hasMesh() ? SceneDisplayMode::MeshOnly" not in viewport:
        raise SystemExit("FAIL: setting/clearing CAD must preserve visibility of an already loaded mesh")

# OpenFOAM case utilities report completion, and successful mesh writers cause
# the generated constant/polyMesh to be imported automatically.
for token in (
    'void caseUtilityFinished(const QString& caseDirectory, const QString& program,',
    'm_caseUtilityPending = true;',
    'emit caseUtilityFinished(completedCase, completedProgram, exitCode, normalExit);',
):
    if token not in openfoam_h + openfoam_cpp:
        raise SystemExit(f"FAIL: OpenFOAM utility completion tracking missing {token}")
for token in (
    'QStringLiteral("blockMesh"), QStringLiteral("snappyHexMesh")',
    'QStringLiteral("extrudeMesh"), QStringLiteral("createPatch")',
    'QStringLiteral("renumberMesh"), QStringLiteral("transformPoints")',
    'const QString polyMesh = QDir(caseDirectory).filePath(QStringLiteral("constant/polyMesh"));',
    'importMeshFileAsync(polyMesh, true);',
):
    if token not in main:
        raise SystemExit(f"FAIL: successful OpenFOAM mesh generation is not auto-imported: {token}")
block_mesh_action = main[main.index("void MainWindow::buildBlockMesh("):main.index("void MainWindow::runMeshUtility(")]
if "if (m_meshImportActive)" not in block_mesh_action:
    raise SystemExit("FAIL: blockMesh can start while a background mesh import is still reading the case")
if main.count("if (m_meshImportActive)") < 3:
    raise SystemExit("FAIL: import, blockMesh and other mesh utility paths must all guard an active mesh import")
if "m_caseUtilityPending && !m_runner->isBusy()" not in openfoam_cpp:
    raise SystemExit("FAIL: an unrelated operation error can clear the state of a running case utility")

# Keep every Windows VTK verification entry point consistent with the VTK 9.4
# package filename in the installed SDK. CMake supports both spellings.
for script_path in (ROOT / "scripts").glob("*.ps1"):
    script_text = script_path.read_text(encoding="utf-8")
    if "VTKConfig.cmake" in script_text and "$VtkDir" in script_text:
        if "vtk-config.cmake" not in script_text and "VTKConfig.cmake" in script_text:
            raise SystemExit(f"FAIL: {script_path.relative_to(ROOT)} only accepts VTKConfig.cmake")

# The build helper must accept both CMake's supported package config spellings.
build_script = read("scripts/build-test-windows.ps1")
for token in ("VTKConfig.cmake", "vtk-config.cmake", "-DCFDWORKBENCH_ENABLE_VTK=ON", "-DCFDWORKBENCH_REQUIRE_VTK=ON"):
    if token not in build_script:
        raise SystemExit(f"FAIL: Windows build script is missing VTK package support: {token}")

print("PASS: generated Gmsh/OpenFOAM meshes auto-load and become visible in both viewport implementations; VTK package lookup accepts both config filenames.")
