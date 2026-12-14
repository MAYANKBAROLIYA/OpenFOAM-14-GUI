#!/usr/bin/env python3
"""Structural regression guard for the additive M9 post-processing workspace."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    candidate = ROOT / path
    assert candidate.is_file(), f"missing required M9/M8 source file: {path}"
    return candidate.read_text(encoding="utf-8")


def require(source: str, fragment: str, context: str) -> None:
    assert fragment in source, f"{context}: missing {fragment!r}"


core_h = read("src/backends/openfoam/post_processing.h")
core_cpp = read("src/backends/openfoam/post_processing.cpp")
ui_h = read("src/ui/post_processing_widgets.h")
ui_cpp = read("src/ui/post_processing_widgets.cpp")
monitor_cpp = read("src/ui/solver_monitoring_widgets.cpp")
runner = read("src/ui/openfoam_panel.cpp")
runner_h = read("src/ui/openfoam_panel.h")
main_cpp = read("src/app/main_window.cpp")
viewport_h = read("src/ui/results_viewport.h")
viewport_stub = read("src/ui/results_viewport_stub.cpp")
viewport_vtk = read("src/ui/results_viewport_vtk.cpp")
cmake = read("CMakeLists.txt")
project_settings = read("cmake/ProjectSettings.cmake")

# Data ingestion, measurements, exports and generated Foundation 14 function objects.
for fragment in (
    "    PointProbe,", "    LineProbe,", "    SurfaceIntegral,", "    VolumeIntegral,",
    "    Force,", "    BoundaryFlow,", "    FlowBalance,", "    ResidualHistory,", "    ContinuityHistory,",
    "    PressureDrop,", "PostProcessingTableReadLimits",
    "writeOpenFoamPostProcessingSetup", "appendOpenFoamSolverLogTables",
    "appendPressureDropTable", "appendFlowBalanceTable", "calculateColumnStatistics",
    "comparePostProcessingTimeSamples", "writePostProcessingTableCsv",
    "writePostProcessingDatasetCsv", "writePostProcessingHtmlReport",
    "ResultantForceSample", "calculateResultantForces",
):
    require(core_h, fragment, "M9 core contract")
for fragment in (
    "type probes;", "type sets;", "operation volAverage;", "operation volIntegrate;",
    "Cumulative linear-solver iterations", "areaNormalIntegrate",
    "operation areaAverage;", "operation areaIntegrate;", "areaNormalIntegrate", "orientedSum",
    "type forceCoeffs;", "type forces;", "foamPostProcess -dict",
    "mktemp -d /tmp/cfdw-m9-post", "postProcessing/cfdw*",
    'cfdwPressureDrop" << entry.first',
):
    require(core_cpp, fragment, "Foundation 14 post-processing generator")
post_renderer = core_cpp.split("std::string renderPostProcessingDictionary(", 1)[1].split("std::string renderPostProcessingRunner(", 1)[0]
assert '\\nfunctions\\n{\\n' not in post_renderer, "Foundation 14 post-processing generator must not contain a nested functions wrapper"

# GUI actions and analytical controls.
for fragment in (
    "postProcessingConfigureSetup", "postProcessingRunFunctions",
    "postProcessingXColumnSelector", "postProcessingColumnSelector",
    "postProcessingCompareTimes", "postProcessingTimeScope",
    "postProcessingTimeSlider", "postProcessingExportSelectedCsv",
    "postProcessingExportAllCsv", "postProcessingExportPlotImage",
    "postProcessingExportReport", "Other histories", "configureAndGenerateSetup",
    "runConfiguredPostProcessing", "compareSelectedTimes",
    "appendOpenFoamSolverLogTables", "appendPressureDropTable",
    "writePostProcessingTableCsv", "writePostProcessingDatasetCsv",
    "writePostProcessingHtmlReport", "QTimer",
):
    require(ui_cpp, fragment, "M9 Qt workspace")
require(ui_h, "PostProcessingWidget", "M9 Qt workspace header")
require(ui_h, "m_xColumnSelector", "M9 independent-variable selector")
require(ui_cpp, "previousX", "M9 preserves the user-selected x axis across refreshes")
require(ui_cpp, "previousY", "M9 preserves the user-selected quantity across refreshes")
require(core_cpp, '"CmRoll", "CmPitch", "CmYaw"', "M9 forceCoeffs component labels")
require(core_cpp, 'expanded.push_back(name + "x")', "M9 expands vector field components")


# Dimensional resultant force display is derived from the actual forces.dat
# XYZ pressure/viscous/optional porous vectors. Cd/Cl-only tables must not be
# promoted to dimensional force values.
require(core_h, "pressure + viscous + porous", "M9 actual force-resultant contract")
require(core_cpp, 'columnIndex(table, std::string("Pressure F")', "M9 actual pressure XYZ extraction")
require(core_cpp, 'columnIndex(table, std::string("Viscous F")', "M9 actual viscous XYZ extraction")
require(core_cpp, 'columnIndex(table, std::string("Porous F")', "M9 optional porous XYZ extraction")
require(core_cpp, "sample.magnitude = std::hypot", "M9 resultant vector magnitude")
for fragment in (
    "calculateResultantForces(data)", "Total Fx (N)", "Total Fy (N)",
    "Total Fz (N)", "|F| (N)",
    "no complete pressure and viscous force-vector records were found",
    "Cd/Cl coefficients are not converted into estimated forces",
):
    require(monitor_cpp, fragment, "M9 actual resultant force monitor")

# Existing WSL /tmp case staging and utility completion integration.
require(runner_h, "runPostProcessingUtility", "OpenFOAM utility integration")
require(runner_h, "postProcessingUtilityFinished", "OpenFOAM utility signal")
require(runner, "runPostProcessingUtility", "OpenFOAM utility runner")
require(runner, "m_postProcessingUtilityPending", "OpenFOAM utility pending state")

# M9 post-processing and transient playback are pages in the central workspace,
# never a large independent dock that competes with the graphics viewport.
require(main_cpp, "new PostProcessingWidget(m_resultsViewport, m_openFoamPanel", "MainWindow M9 central tab")
require(main_cpp, "Data Reports", "MainWindow M9 central data reports tab")
require(main_cpp, "setWorkspaceTab(QStringLiteral(\"dataReports\"))", "MainWindow M9 data reports tab routing")
require(main_cpp, "addResultPage(QStringLiteral(\"animation\"), QStringLiteral(\"Animation\"))", "M7 animation page contains the shared results viewport")
require(main_cpp, "m_postProcessingWidget->animationControlsWidget()", "M7 animation controls are moved into the animation viewport page")
for fragment in ("timeStepCount()", "currentTimeStep()", "selectTimeStep(int index)"):
    require(viewport_h, fragment, "M8 transient ResultsViewport contract")
    require(viewport_stub, fragment.split("(")[0], "M8 non-VTK viewport implementation")
    require(viewport_vtk, fragment.split("(")[0], "M8 VTK viewport implementation")

# M8 and M9 source/test registrations remain in the same build.
require(cmake, "src/ui/post_processing_widgets.cpp", "GUI build integration")
require(project_settings, "src/backends/openfoam/post_processing.cpp", "core build integration")
require(cmake, "milestone8_visualization_structure_test.py", "M8 regression retained")
require(cmake, "milestone9_post_processing_structure_test.py", "M9 regression registered")

# Exercise the emitted WSL runner with a fake foamPostProcess executable. This
# validates whitespace-safe staging and selective copy-back without claiming
# to execute OpenFOAM itself. On Windows builders without Bash, retain the
# portable source-contract checks and leave WSL runtime validation to the user.
def bash_compatible_path(path: Path, bash: str) -> str:
    """Translate a native Windows path for WSL Bash or Git Bash."""
    if os.name != "nt":
        return str(path)

    bash_executable = Path(bash).resolve()
    bash_identity = str(bash_executable).replace("\\", "/").lower()
    if "/git/" in bash_identity or "\\git\\" in str(bash_executable).lower():
        cygpath = shutil.which("cygpath")
        if not cygpath:
            raise RuntimeError("Git Bash was found, but cygpath is unavailable")
        converted = subprocess.run([cygpath, "-u", str(path)], check=True,
                                    text=True, capture_output=True)
        return converted.stdout.strip()

    # Windows bash.exe is normally WSL. Ask the selected WSL environment to
    # translate the path instead of passing C:\... directly to Bash.
    wsl = shutil.which("wsl.exe") or shutil.which("wsl")
    if wsl:
        distribution = os.environ.get("CFDWORKBENCH_WSL_DISTRIBUTION", "Ubuntu-24.04")
        converted = subprocess.run([wsl, "-d", distribution, "--exec", "wslpath", "-a", str(path)],
                                   check=True, text=True, capture_output=True)
        return converted.stdout.strip()

    raise RuntimeError(
        "Cannot translate a Windows path for Bash: install/use WSL (wslpath) "
        "or Git Bash (cygpath)."
    )


bash = shutil.which("bash")
if bash:
    start_token = 'return R"script('
    end_token = ')script";'
    start = core_cpp.index(start_token) + len(start_token)
    end = core_cpp.index(end_token, start)
    runner_script = core_cpp[start:end]
    with tempfile.TemporaryDirectory(prefix="cfdw m9 runner contract ") as temp_root:
        temp = Path(temp_root)
        case = temp / "case path with spaces"
        fake_bin = temp / "fake bin"
        (case / "system").mkdir(parents=True)
        (case / "constant").mkdir()
        (case / "0").mkdir()
        (case / "system" / "cfdworkbenchPostProcessingDict").write_text("cfdwMock { type mockFunction; }\n", encoding="utf-8")
        (case / "system" / "controlDict").write_text("application incompressibleFluid;\n", encoding="utf-8")
        (case / "constant" / "physicalProperties").write_text("rho 1;\n", encoding="utf-8")
        (case / "postProcessing" / "existingKeep" / "1").mkdir(parents=True)
        (case / "postProcessing" / "existingKeep" / "1" / "keep.dat").write_text("original\n", encoding="utf-8")
        fake_bin.mkdir()
        mock = fake_bin / "foamPostProcess"
        mock_script = (
            "#!/usr/bin/env bash\nset -euo pipefail\n"
            "[[ \"$PWD\" == /tmp/cfdw-m9-post.* ]]\n"
            "[[ -s system/cfdworkbenchPostProcessingDict ]]\n"
            "mkdir -p postProcessing/cfdwMock/1 postProcessing/notWorkbench/1\n"
            "printf '1 42\n' > postProcessing/cfdwMock/1/value.dat\n"
            "printf 'must-not-copy\n' > postProcessing/notWorkbench/1/value.dat\n"
        )
        # Windows text-mode writes translate LF to CRLF. These files are run by
        # Linux Bash through WSL, so preserve Unix LF bytes and valid shebangs.
        mock.write_bytes(mock_script.encode("utf-8"))
        mock.chmod(0o755)
        script = case / "system" / "cfdw-postprocess.sh"
        # This is a Bash script executed by Ubuntu through WSL. Do not let
        # Windows text-mode I/O introduce CRLF line endings.
        script.write_bytes(runner_script.encode("utf-8"))
        script.chmod(0o755)
        environment = os.environ.copy()
        environment["PATH"] = str(fake_bin) + os.pathsep + environment.get("PATH", "")
        if os.name == "nt" and "windowsapps" in str(Path(bash).resolve()).lower():
            wsl = shutil.which("wsl.exe") or shutil.which("wsl")
            if not wsl:
                raise RuntimeError("WSL Bash launcher was found but wsl.exe is unavailable")
            wsl_case = bash_compatible_path(case, bash)
            wsl_script = bash_compatible_path(script, bash)
            wsl_fake_bin = bash_compatible_path(fake_bin, bash)
            wsl_mock = bash_compatible_path(mock, bash)
            linux_path = f"{wsl_fake_bin}:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
            distribution = os.environ.get("CFDWORKBENCH_WSL_DISTRIBUTION", "Ubuntu-24.04")
            subprocess.run([wsl, "-d", distribution, "--exec", "chmod", "+x", wsl_mock],
                           check=True, text=True, capture_output=True, timeout=20)
            command = [wsl, "-d", distribution, "--cd", wsl_case, "--exec", "env", f"PATH={linux_path}",
                       "bash", wsl_script]
            completed = subprocess.run(command, env=environment, text=True,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
        else:
            completed = subprocess.run([bash, bash_compatible_path(script, bash)], cwd=case, env=environment,
                                       text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=15)
        assert completed.returncode == 0, f"M9 mock runner failed: {completed.stdout}\n{completed.stderr}"
        assert (case / "postProcessing" / "cfdwMock" / "1" / "value.dat").is_file(), "M9-owned output was not copied back"
        assert not (case / "postProcessing" / "notWorkbench").exists(), "non-M9 output was copied back"
        assert (case / "postProcessing" / "existingKeep" / "1" / "keep.dat").read_text() == "original\n", "existing results were changed"
        assert (case / "system" / "controlDict").read_text() == "application incompressibleFluid;\n", "controlDict was changed"

print("M9 post-processing structure and mock runner contract: all checks passed.")
