# CFD Workbench — Phase 4 release notes

**Version:** `0.5.0`
**Git tag:** `v0.5.0-phase4`

## Added

- Qt-independent OpenFOAM Foundation 14 channel-case generator.
- Velocity-driven and pressure-driven boundary modes; steady and transient time schemes.
- Generated `0/U`, `0/p`, `physicalProperties`, `momentumTransport`, `controlDict`, `fvSchemes`, `fvSolution` and `blockMeshDict`.
- Safe generator marker and unmanaged-directory overwrite protection.
- Main-window Generate OpenFOAM Case action and typed settings dialog.
- Generated Poiseuille channel example and analytical CSV comparison tool.
- WSL-side `foamDictionary`, `blockMesh`, `checkMesh` and optional `foamRun` validation script.
- Windows Phase 4 verifier and handoff documentation.

## Validation boundary

Portable core and source checks are run in Debug/Release and the final report records their exact results. The analytical reference CSV is not OpenFOAM output. No solver benchmark is claimed until the user's WSL OpenFOAM 14 run and comparison against an exported CFD field have succeeded. Native Windows Qt/MSVC acceptance also remains pending until executed on the configured Windows machine.

## Handoffs

Read `docs/HANDOFF_CURRENT.md` and `docs/handoffs/PHASE_04_HANDOFF.md`. Next is Phase 5 — geometry and mesh integration.
