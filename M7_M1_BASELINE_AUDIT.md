# M7 Completion — M1 Source Preservation and Baseline Audit

## Source of truth
- Working checkpoint: `CFDWorkbench_M7_Workspace_Candidate.zip`
- Candidate archive SHA-256 at audit time: `fe8802d7091eb506acdbe61f35f232d0bde5067c39dbc921c61a36b50ddb3f9e`
- Upstream source archive SHA-256 is recorded in `M7_IMPLEMENTATION_REPORT.md`.
- Working copy: `cfdw_m7_completion/source/cfdw_m7_work`.
- No `.git` metadata exists in the candidate package. The candidate ZIP remains untouched.
- Source tree fingerprint before completion changes: `78594b3316e051f538d73fa6739f70cb304b1487544291c048ac4fff24d02f31` (build directory excluded).

## Baseline environment
- Linux x86_64, CMake 3.31.6.
- Qt 6 SDK: not installed.
- VTK SDK: not installed.
- OpenCASCADE SDK: not installed.
- OpenFOAM Foundation 14 (`foamRun`, `paraFoam`): not installed.
- Windows MSVC 2022 environment: not available in this runner.

## Baseline tests
- Existing Linux core-validation build tree was present and the complete CTest suite was rerun.
- CTest: **46/46 passed**, 0 failed, 0 not-run.
- Benchmark harness and mock runner tests passed as automated tests; they are not real CFD simulations.
- Native GUI compilation, interactive GUI runtime, Foundation 14 dictionary parsing, and actual CFD benchmark execution cannot be claimed in this environment.

## Key findings
1. M7 candidate central tab workspace and Console/Simulation Progress bottom panel are already present in source.
2. `Engineering Physics` legacy all-in-one action still routed to `configurePhysics("all")`; this explains the multi-tab modal in the user's screenshot. It must be removed from normal workflow and each tree task must open only its own editor page.
3. The 3D `EngineeringModelSetupDialog` also contains multiple editor pages in a single tabbed dialog; Materials and Fluid Models are combined and need separate task routing.
4. Current Foundation 14 turbulence model enum supports Laminar, kEpsilon and kOmegaSST. Standard `kOmega` is absent even though it is a documented Foundation 14 incompressible RAS option.
5. ParaView integration is absent from the application utility allowlist and Results menu/tree.
6. Solver stop handling exists in the WSL process runner; however, the completion handler performs the final post-processing refresh only on successful completion. A user-stopped partial run should also refresh latest results and retain accessible playback for the written partial time directories.
7. Live snapshots are polled in the background reader path; live update, manual time pinning, and file-write completion still require runtime testing on the user's Windows/WSL machine.
8. VTK velocity rendering improvements exist in source but are not runtime-validated against the cylinder case.

## M1 gate
**Passed for source preservation and portable baseline.** Native target-machine validation remains a later release gate.
