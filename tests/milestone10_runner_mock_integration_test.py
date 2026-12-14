#!/usr/bin/env python3
"""Exercise the complete M10 runner with deterministic fake Foundation tools.

This validates staging, command ordering, result copy-back, profile extraction,
reference comparators and audit generation. It is explicitly not a CFD run.
"""
from __future__ import annotations

import csv
import faulthandler
import json
import os
import signal
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

faulthandler.dump_traceback_later(40, repeat=True)

ROOT = Path(__file__).resolve().parents[1]
RUNNER = ROOT / "scripts/run-milestone10-foundation14.sh"


def bash_compatible_path(path: Path) -> str:
    """Translate a native Windows path for WSL Bash or Git Bash."""
    if os.name != "nt":
        return str(path)

    bash = shutil.which("bash")
    bash_identity = str(Path(bash).resolve()).replace("\\", "/").lower() if bash else ""
    if "/git/" in bash_identity:
        cygpath = shutil.which("cygpath")
        if not cygpath:
            raise RuntimeError("Git Bash was found, but cygpath is unavailable")
        converted = subprocess.run([cygpath, "-u", str(path)], check=True,
                                    text=True, capture_output=True)
        return converted.stdout.strip()

    wsl = shutil.which("wsl.exe") or shutil.which("wsl")
    if wsl:
        distribution = os.environ.get("CFDWORKBENCH_WSL_DISTRIBUTION", "Ubuntu-24.04")
        converted = subprocess.run([wsl, "-d", distribution, "--exec", "wslpath", "-a", str(path)],
                                   check=True, text=True, capture_output=True)
        return converted.stdout.strip()

    raise RuntimeError("Cannot translate Windows path for Bash; WSL or Git Bash is required")


FAKE_TOOL = r'''#!/usr/bin/env python3
from __future__ import annotations
import csv
import math
import os
import re
import sys
from pathlib import Path

name = Path(sys.argv[0]).name
repo = Path(os.environ["CFDWORKBENCH_M10_SOURCE"])
if name == "blockMesh":
    print("Create mesh for time = 0")
elif name == "checkMesh":
    text = (Path("system/blockMeshDict").read_text(errors="replace")
            if Path("system/blockMeshDict").is_file() else "")
    cells = re.search(r"\((\d+)\s+(\d+)\s+(\d+)\)\s+simpleGrading", text)
    count = math.prod(map(int, cells.groups())) if cells else 1
    print(f"Checking topology...\ncells: {count}\nMesh OK.")
elif name == "foamRun":
    Path("8000").mkdir(exist_ok=True)
    print("Time = 8000\nEnd")
elif name == "foamPostProcess":
    dictionary = Path("system/cfdworkbenchPostProcessingDict").read_text()
    out = Path("postProcessing/cfdwLineSamples/8000")
    out.mkdir(parents=True, exist_ok=True)
    if "poiseuilleMidPlane" in dictionary:
        path = out / "poiseuilleMidPlane_U.xy"
        with path.open("w") as stream:
            for i in range(81):
                y = 0.02 * i / 80
                ux = 0.06 / (2 * 1e-5 * 2.0) * y * (0.02-y)
                stream.write(f"{y:.14g} {ux:.14g} 0 0\n")
    elif "uCentreline" in dictionary:
        refs = {}
        for component, coord_name, value_name in (
            ("uCentreline", "y_over_L", "u_over_Ulid"),
            ("vCentreline", "x_over_L", "v_over_Ulid"),
        ):
            filename = "ghia_re100_u.csv" if component == "uCentreline" else "ghia_re100_v.csv"
            with (repo / "benchmarks/M10/reference" / filename).open(newline="") as source:
                rows = list(csv.DictReader(source))
            points = sorted((float(row[coord_name]), float(row[value_name])) for row in rows)
            def interp(x, points=points):
                if x <= points[0][0]: return points[0][1]
                if x >= points[-1][0]: return points[-1][1]
                for (x0, y0), (x1, y1) in zip(points, points[1:]):
                    if x0 <= x <= x1:
                        q = (x-x0)/(x1-x0)
                        return y0 + q*(y1-y0)
                return points[-1][1]
            refs[component] = (out / f"{component}_U.xy", interp)
        with refs["uCentreline"][0].open("w") as stream:
            for i in range(129):
                y = i / 128
                stream.write(f"{y:.14g} {refs['uCentreline'][1](y):.14g} 0 0\n")
        with refs["vCentreline"][0].open("w") as stream:
            for i in range(129):
                x = i / 128
                stream.write(f"{x:.14g} 0 {refs['vCentreline'][1](x):.14g} 0\n")
    elif "midDuct" in dictionary:
        sys.path.insert(0, str(repo / "scripts"))
        from compare_rectangular_duct import exact_velocity
        path = out / "midDuct_U.xy"
        with path.open("w") as stream:
            for i in range(101):
                y = 0.02 * i / 100
                ux = exact_velocity(y, 0.01, 0.02, 0.02, 1e-5, 0.06, 2.0)
                stream.write(f"{y:.14g} {ux:.14g} 0 0\n")
    else:
        raise SystemExit("unrecognized postProcessing dictionary")
    print("End")
else:
    raise SystemExit(f"unexpected fake tool {name}")
'''


class M10RunnerMockIntegrationTests(unittest.TestCase):
    def test_full_runner_stages_copies_compares_and_audits_all_cases(self) -> None:
        with tempfile.TemporaryDirectory(prefix="cfdw-m10-mock-") as temporary:
            temp = Path(temporary)
            fake_bin = temp / "bin"
            fake_bin.mkdir()
            for tool in ("blockMesh", "checkMesh", "foamRun", "foamPostProcess"):
                executable = fake_bin / tool
                # The fake tools execute inside Ubuntu/WSL. Keep Unix LF
                # line endings so their /usr/bin/env shebangs remain valid.
                executable.write_bytes(FAKE_TOOL.encode("utf-8"))
                executable.chmod(0o755)

            output = temp / "artifacts"
            env = os.environ.copy()
            env.update({
                "PATH": str(fake_bin) + os.pathsep + env.get("PATH", ""),
                "WM_PROJECT_VERSION": "14",
                "WM_PROJECT": "OpenFOAM",
                # This is a deterministic mock integration test, not a real
                # OpenFOAM invocation. Do not source the host Foundation bashrc,
                # which prepends real solver binaries ahead of our fake tools.
                "CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV": "1",
                "CFDWORKBENCH_M10_SOURCE": str(ROOT),
                "CFDWORKBENCH_M10_OUTPUT": str(output),
            })
            self.assertIn("CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV", RUNNER.read_text(encoding="utf-8"))
            self.assertEqual(env["CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV"], "1")
            print("[mock-test] launching full fake Foundation runner", file=sys.stderr, flush=True)
            if os.name == "nt" and "windowsapps" in str(Path(shutil.which("bash") or "").resolve()).lower():
                wsl = shutil.which("wsl.exe") or shutil.which("wsl")
                if not wsl:
                    raise RuntimeError("WSL Bash launcher was found but wsl.exe is unavailable")
                wsl_root = bash_compatible_path(ROOT)
                wsl_runner = bash_compatible_path(RUNNER)
                wsl_fake_bin = bash_compatible_path(fake_bin)
                wsl_output = bash_compatible_path(output)
                linux_path = f"{wsl_fake_bin}:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"
                distribution = os.environ.get("CFDWORKBENCH_WSL_DISTRIBUTION", "Ubuntu-24.04")
                wsl_tools = [bash_compatible_path(fake_bin / tool) for tool in
                             ("blockMesh", "checkMesh", "foamRun", "foamPostProcess")]
                subprocess.run([wsl, "-d", distribution, "--exec", "chmod", "+x", *wsl_tools],
                               check=True, text=True, capture_output=True, timeout=20)
                command = [
                    wsl, "-d", distribution, "--cd", wsl_root, "--exec", "env",
                    f"PATH={linux_path}",
                    "WM_PROJECT_VERSION=14",
                    "WM_PROJECT=OpenFOAM",
                    "CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV=1",
                    f"CFDWORKBENCH_M10_SOURCE={wsl_root}",
                    f"CFDWORKBENCH_M10_OUTPUT={wsl_output}",
                    "bash", wsl_runner, "--only", "all",
                ]
                process = subprocess.Popen(
                    command, env=env, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    start_new_session=False,
                )
            else:
                process = subprocess.Popen(
                    ["bash", bash_compatible_path(RUNNER), "--only", "all"], cwd=ROOT, env=env,
                    text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    start_new_session=(os.name != "nt"),
                )
            try:
                stdout, _ = process.communicate(timeout=60)
                print("[mock-test] runner process exited", file=sys.stderr, flush=True)
            except subprocess.TimeoutExpired as exc:
                # Kill the entire process group: the runner uses pipelines with
                # tee, so killing only the Bash parent can leave a child holding
                # the captured stdout pipe open and make test cleanup hang.
                if os.name != "nt":
                    os.killpg(process.pid, signal.SIGKILL)
                else:
                    process.kill()
                stdout, _ = process.communicate(timeout=10)
                partial = exc.output or ""
                if isinstance(partial, bytes):
                    partial = partial.decode(errors="replace")
                self.fail("M10 mock runner timed out after 60 s. Captured output:\n" + str(partial) + str(stdout))
            result = subprocess.CompletedProcess(process.args, process.returncode, stdout, None)
            print("[mock-test] validating runner output and generated artifacts", file=sys.stderr, flush=True)
            self.assertEqual(result.returncode, 0, msg=result.stdout)
            self.assertIn("M10 run artifacts saved to:", result.stdout)
            runs = sorted(output.glob("run-*"))
            self.assertEqual(len(runs), 1)
            run_root = runs[0]
            audit = json.loads((run_root / "openfoam-run-audit.json").read_text())
            self.assertEqual(audit["status"], "PASS")
            self.assertEqual({case["name"] for case in audit["cases"]},
                             {"poiseuille", "cavity", "duct"})
            self.assertTrue(all(case["profile_comparison_passed"] for case in audit["cases"]))
            self.assertTrue((run_root / "M10_RUN_SUMMARY.md").is_file())
            self.assertTrue((run_root / "cavity/u-profile.csv").is_file())
            self.assertTrue((run_root / "cavity/v-profile.csv").is_file())
            self.assertTrue((run_root / "poiseuille/profile.csv").is_file())
            self.assertTrue((run_root / "duct/profile.csv").is_file())
            print("[mock-test] all generated artifacts validated", file=sys.stderr, flush=True)


if __name__ == "__main__":
    unittest.main(verbosity=2)
