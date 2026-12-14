# Milestone 10 package contents

The M10 ZIP is a cumulative source snapshot. It includes the uploaded M9 checkpoint, previous M0–M9 implementation and documentation, Git history, and additive M10 benchmark/validation assets. Generated build trees and temporary run artifacts are not part of the ZIP.

## Added M10 benchmark assets

- `benchmarks/M10/2D/LidDrivenCavity/` — 2D Re=100 cavity, moving top lid, 129-point centreline sampling.
- `benchmarks/M10/3D/SquareDuct/` — fully 3D square duct with 120×24×24 mesh and centreline sampling.
- `benchmarks/M10/2D/DFGCylinderRe20/` — optional Gmsh-based DFG 2D-1 Re=20 cylinder case.
- `benchmarks/M10/config/poiseuillePostProcessingDict` — sampling setup only; existing M9 Poiseuille source case is not changed.
- `benchmarks/M10/reference/` — Ghia Re=100 tables and benchmark manifest.

## Added M10 tools and tests

- `scripts/validate_milestone10.py`
- `scripts/run-milestone10-foundation14.sh`
- `scripts/run-milestone10-dfg-cylinder.sh`
- `scripts/foam_sets_to_csv.py`
- `scripts/compare_ghia_cavity.py`
- `scripts/compare_rectangular_duct.py`
- `scripts/compare_dfg_cylinder.py`
- `scripts/verify-milestone10.sh`
- `scripts/verify-milestone10.ps1`
- `tests/milestone10_benchmark_harness_test.py`
- `tests/milestone10_runner_mock_integration_test.py`

## M10 documents

- `docs/MILESTONE_10_INTEGRATION_AND_VALIDATION.md`
- `docs/MILESTONE_10_VERIFICATION.md`
- `docs/MILESTONE_10_PACKAGE_CONTENTS.md`
- `docs/handoffs/MILESTONE_10_HANDOFF_NEW_CHAT.md`
- `docs/HANDOFF_CURRENT.md` — updated current checkpoint while retaining historical milestone notes.
- `README.md` and `RELEASE_METADATA.txt` — updated to M10.

## Not included

- Build output, installation trees, compiler caches, temporary logs, Python bytecode or actual `validation-results/` from a live solver run.
- No synthetic results are presented as real CFD output.
- No native Windows executable is claimed or included because the Windows/Qt/VTK toolchain was not available during this build.
