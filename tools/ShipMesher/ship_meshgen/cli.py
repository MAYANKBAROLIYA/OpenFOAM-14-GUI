from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

from .config import load_config, validate_config
from .generator import generate_case


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Generate a parameterized ship CFD meshing case for OpenFOAM Foundation 14."
    )
    parser.add_argument("--config", required=True, help="Path to the meshing JSON configuration.")
    parser.add_argument("--preset", choices=("coarse", "medium", "fine"), help="Override mesh preset.")
    parser.add_argument("--output-dir", help="Override generated case directory.")
    parser.add_argument("--run", action="store_true", help="Run blockMesh, surfaceCheck, snappyHexMesh and checkMesh.")
    parser.add_argument("--json-events", action="store_true", help="Emit progress events as JSON lines for GUI/QProcess integration.")
    args = parser.parse_args(argv)

    try:
        config, _ = load_config(args.config)
        if args.preset:
            config["mesh"]["preset"] = args.preset
        validate_config(config)

        def progress(event: str, payload: dict[str, Any]) -> None:
            if args.json_events:
                print(json.dumps({"event": event, **payload}), flush=True)
            elif event == "stage":
                print(f"[ShipMesher] {payload.get('name')}", flush=True)
            elif event == "complete":
                print(f"[ShipMesher] Generated: {payload.get('case_directory')}", flush=True)

        report = generate_case(
            config,
            output_dir=args.output_dir,
            run_openfoam=True if args.run else None,
            progress=progress,
        )
        print(json.dumps({
            "status": "success",
            "case_directory": report["case_directory"],
            "preset": report["preset"],
            "base_cell_count_estimate": report["background_mesh"]["base_cell_count_estimate"],
            "triangle_count": report["geometry"]["triangle_count"],
            "domain_clearance_over_L": report["domain_assessment"]["clearance_over_reference_length"],
            "generation_seconds": report["generation_seconds"],
            "runtime_openfoam_validation": report["runtime_openfoam_validation"],
        }, indent=2))
        return 0
    except Exception as exc:
        error = {"status": "error", "message": str(exc)}
        print(json.dumps(error, indent=2), file=sys.stderr, flush=True)
        return 2
