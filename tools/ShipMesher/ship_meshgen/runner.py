from __future__ import annotations

import shutil
import subprocess
import time
from pathlib import Path
from typing import Any


class OpenFOAMRunError(RuntimeError):
    pass


def openfoam_tools_available() -> dict[str, str | None]:
    return {name: shutil.which(name) for name in ("blockMesh", "surfaceCheck", "snappyHexMesh", "checkMesh")}


def run_openfoam_pipeline(case_dir: Path, run_surface_check: bool = True, run_check_mesh: bool = True) -> dict[str, Any]:
    """Run OpenFOAM meshing tools in an already initialized OpenFOAM environment."""
    commands: list[tuple[str, list[str], bool]] = [
        ("blockMesh", ["blockMesh", "-case", str(case_dir)], True),
    ]
    if run_surface_check:
        # Open surface edges on the configured half-domain symmetry cut are
        # expected for this model. Capture the report but do not abort solely
        # because surfaceCheck marks the STL as open.
        commands.append(("surfaceCheck", ["surfaceCheck", str(case_dir / "constant" / "triSurface" / "hull.stl")], False))
    commands.append(("snappyHexMesh", ["snappyHexMesh", "-overwrite", "-case", str(case_dir)], True))
    if run_check_mesh:
        commands.append(("checkMesh", ["checkMesh", "-allGeometry", "-allTopology", "-case", str(case_dir)], True))

    available = openfoam_tools_available()
    missing = [name for name, _, required in commands if required and not available.get(name)]
    if missing:
        raise OpenFOAMRunError(
            "OpenFOAM executables were not found in PATH: " + ", ".join(missing) +
            ". Run this from an initialized OpenFOAM Foundation 14 shell."
        )

    logs_dir = case_dir / "logs"
    logs_dir.mkdir(parents=True, exist_ok=True)
    results: list[dict[str, Any]] = []
    for name, command, fatal in commands:
        if not available.get(name):
            results.append({"command": name, "skipped": True, "reason": "Executable not found"})
            continue
        start = time.perf_counter()
        proc = subprocess.run(
            command,
            cwd=case_dir,
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
        )
        elapsed = time.perf_counter() - start
        log_path = logs_dir / f"{name}.log"
        log_path.write_text(
            f"COMMAND: {' '.join(command)}\nEXIT_CODE: {proc.returncode}\nELAPSED_SECONDS: {elapsed:.6f}\n\n"
            + proc.stdout + "\n" + proc.stderr,
            encoding="utf-8",
        )
        item = {
            "command": name,
            "exit_code": proc.returncode,
            "elapsed_seconds": elapsed,
            "log_file": str(log_path),
        }
        results.append(item)
        if proc.returncode != 0 and fatal:
            raise OpenFOAMRunError(
                f"{name} failed with exit code {proc.returncode}. See log: {log_path}"
            )

    return {"commands": results, "executables": available}
