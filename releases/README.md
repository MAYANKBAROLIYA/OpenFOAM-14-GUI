# Release checkpoints

Versioned source archives are delivered separately from the working tree. Archives include the Git repository/history but exclude generated build and install outputs.

- Phase 0: `CFDWorkbench_Phase_00.zip` — development foundation, version `0.1.0`, tag `v0.1.0-phase0`.
- Phase 1: `CFDWorkbench_Phase_01.zip` — main application interface, version `0.2.0`, tag `v0.2.0-phase1`.
- Phase 2: `CFDWorkbench_Phase_02.zip` — project management, version `0.3.0`, tag `v0.3.0-phase2`.
- Phase 3: `CFDWorkbench_Phase_03.zip` — WSL/OpenFOAM process integration, version `0.4.0`, tag `v0.4.0-phase3`.
- Phase 4: `CFDWorkbench_Phase_04.zip` — Foundation 14 case generator, version `0.5.0`, tag `v0.5.0-phase4`.
- Phase 5: `CFDWorkbench_Phase_05.zip` — geometry/mesh integration, version `0.6.0`, tag `v0.6.0-phase5`.
- Phase 6: `CFDWorkbench_Phase_06.zip` — incompressible engineering physics configuration, version `0.7.0`, tag `v0.7.0-phase6`.

Each phase has a completion report and a phase-specific handoff in `docs/`. The current cross-chat continuity document is `docs/HANDOFF_CURRENT.md`. Build/install outputs are excluded from source archives. Read each report for the exact distinction between portable tests, Windows acceptance, OpenFOAM parser checks, solver runs and benchmark evidence.
