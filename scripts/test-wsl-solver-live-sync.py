#!/usr/bin/env python3
"""Exercise the production WSL solver wrapper with a fake solver on a spaced path.

This is a local Bash integration test, not a WSL/OpenFOAM installation test.
It verifies that staged force tables and completed U/p time directories become
visible in the original case before the fake foamRun process exits.
"""
from __future__ import annotations

import ast
import re
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/backends/openfoam/wsl_utils.cpp").read_text(encoding="utf-8")
start = source.find("static const std::string wrapper =", source.find("buildWslSolverLaunchArguments"))
end = source.find("std::vector<std::string> result", start)
if start < 0 or end < 0:
    raise SystemExit("FAIL: production WSL solver wrapper was not found")
expression = source[start:end]
raw_match = re.search(r'R"CFDW\((.*?)\)CFDW";', expression, re.DOTALL)
if not raw_match:
    raise SystemExit("FAIL: production WSL solver wrapper is not the expected raw-string form")
wrapper = raw_match.group(1)

bash = shutil.which("bash")
if not bash:
    raise SystemExit("SKIP: bash is unavailable")

with tempfile.TemporaryDirectory(prefix="CFDW Live Sync Test ") as temporary:
    root = Path(temporary)
    case = root / "Project With Spaces" / "Cylinder Case"
    fake_bin = root / "fake-openfoam-bin"
    bashrc = root / "openfoam-bashrc"
    pid_file = case / ".cfdworkbench" / "foamRun.pid"
    case.mkdir(parents=True)
    fake_bin.mkdir()
    (case / "system").mkdir()
    (case / "system/controlDict").write_text("solver incompressibleFluid;\n", encoding="utf-8")
    (case / "constant").mkdir()
    (case / "0").mkdir()
    (case / "0/U").write_text("initial U\n", encoding="utf-8")
    (case / "0/p").write_text("initial p\n", encoding="utf-8")

    fake_solver = fake_bin / "foamRun"
    fake_solver.write_text(
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        "mkdir -p postProcessing/cfdwForceCoeffs/0 0.1\n"
        "printf '# Time Cm Cd Cl\\n0 0 0 0\\n' > postProcessing/cfdwForceCoeffs/0/coefficient.dat\n"
        "printf 'field U at 0.1\\n' > 0.1/U\n"
        "printf 'field p at 0.1\\n' > 0.1/p\n"
        "sleep 3\n"
        "printf '0.1 0.01 1.2 0.03\\n' >> postProcessing/cfdwForceCoeffs/0/coefficient.dat\n"
        "sleep 4\n",
        encoding="utf-8",
    )
    fake_solver.chmod(0o755)
    bashrc.write_text(f'export PATH="{fake_bin}:$PATH"\n', encoding="utf-8")

    process = subprocess.Popen(
        [bash, "-c", wrapper, "cfdworkbench", str(bashrc), str(case), str(pid_file), "foamRun"],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    table = case / "postProcessing/cfdwForceCoeffs/0/coefficient.dat"
    live_time = case / "0.1"
    saw_live_table = False
    saw_live_fields = False
    deadline = time.monotonic() + 8.0
    while time.monotonic() < deadline and process.poll() is None:
        saw_live_table = table.is_file() and "0.1 0.01 1.2 0.03" in table.read_text(encoding="utf-8")
        saw_live_fields = (live_time / "U").is_file() and (live_time / "p").is_file()
        if saw_live_table and saw_live_fields:
            break
        time.sleep(0.15)

    # The fake solver is deliberately kept alive for seven seconds; successful
    # observation while Popen.poll() is None proves pre-exit copy-back.
    still_running_when_visible = process.poll() is None
    try:
        stdout, stderr = process.communicate(timeout=12)
    except subprocess.TimeoutExpired:
        process.kill()
        stdout, stderr = process.communicate()
        raise SystemExit("FAIL: staged solver wrapper did not terminate")

    if process.returncode != 0:
        raise SystemExit(f"FAIL: production wrapper exited {process.returncode}\n{stdout}\n{stderr}")
    if not (saw_live_table and saw_live_fields and still_running_when_visible):
        raise SystemExit(
            "FAIL: live outputs were not visible in the original spaced case before solver exit\n"
            f"table={saw_live_table}, fields={saw_live_fields}, process_alive={still_running_when_visible}\n"
            f"stdout:\n{stdout}\nstderr:\n{stderr}"
        )

    final_text = table.read_text(encoding="utf-8")
    if "0.1 0.01 1.2 0.03" not in final_text:
        raise SystemExit("FAIL: final postProcessing table lost the newly written coefficient row")

print("PASS: actual production Bash wrapper exposes a new Cd/Cl/Cm row and complete U/p time directory in the original spaced case before fake foamRun exits.")
