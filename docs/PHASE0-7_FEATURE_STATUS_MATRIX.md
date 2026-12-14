# CFD Workbench Phases 0–7 — requirement-by-requirement status

This matrix is a historical requirements map. The latest Phase 6/7 changes and validation supersede its original Phase 6/7 delivery status; see `PHASE6-7_COMPLETION_HANDOFF.md` and `PHASE6-7_VALIDATION_RESULTS.md`. “Portable pass” means the C++ core, test or static source contract ran in this host. It does **not** mean the Windows Qt application or Foundation 14 solver ran.

## Critical requirements and OpenFOAM-native workflow

| Requested feature | Current implementation | Evidence / status |
|---|---|---|
| Preserve the updated single-phase solver and GUI path | Existing single-phase generator, solver dispatch and monitor path remain; VOF/Eulerian dispatch only occurs for explicitly selected models | Portable regression tests pass; Windows target runtime not available |
| Implement incrementally without rewrite | Separate model data, VOF generator and Eulerian generator; common project, mesh, process, monitor and results services reused | Source layout and contracts pass |
| Foundation 14 names and syntax | VOF `incompressibleVoF`; Eulerian `multiphaseEuler`; both use `foamRun` with native `solver` selector | Matched against Foundation 14 source/tutorial dictionary references; runtime parser not installed here |
| Use native dictionaries, not replacement formats | Native fields and dictionaries generated under `0/`, `constant/`, `system/`; Workbench metadata is supplemental | Generator contract tests pass |
| Native case-tree/editor access | Existing case browser/editor remains the route to inspect/edit generated native dictionaries | Source integration contract passes; interactive GUI not built here |
| Ordinary Ubuntu-runnable OpenFOAM case | Generator writes ordinary OpenFOAM files, `controlDict` solver module and fields; target scripts run `foamRun` | Portable structural checks pass; actual Foundation14 launch pending |
| Preserve unrelated/user-edited files | Staging, ownership markers, backup/restore, preserve-unowned-files logic and stale phase cleanup | Generator tests pass; target filesystem/GUI review pending |
| Separate project model selection | Single-phase, VOF and Eulerian are independent persisted model selections | Serialization, old-schema and UI-source tests pass |
| Backward compatibility | Old project simulation setup schema 1–6 loads with prior defaults; schema 7 adds pressure monitor-field persistence | Core serialization tests pass |
| No unsupported solver controls exposed | Eulerian UI restricts offered closures to implemented Foundation14 models; RAS/LES and unsupported closure options are not offered | Source structure and configuration validation pass |

## Phase 0 — source audit and baseline lock

| Requirement | Status | Evidence / limitation |
|---|---|---|
| Inspect version, build system, tree and test suite | Complete | M17.3 / Workbench 0.8.0 source audit; CMake, core, Qt source, docs and tests inspected |
| Identify existing single-phase path | Complete | 3D generator, project persistence, solver execution, monitoring, native dictionary and VTK paths mapped |
| Baseline lock before edits | Complete within available source baseline | User-confirmed single-phase state; portable Debug/Release tests recorded; no target Foundation14 runtime on this host |
| Verify Foundation14 solvers and dictionary structures | Source/tutorial-level verification complete | Official Foundation14 source/tutorial references reviewed; user's installed WSL tree unavailable for executable query |
| Baseline inventory and change plan | Complete | Included in `docs/PHASE0-7_HANDOFF.md` and this tree |

## Phase 1 — multiphase model foundation

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Single-phase, VOF, Eulerian models | Three independent model enum/configurations and project selector | Tests pass |
| Backward-compatible persistence | Versioned multiphase model blob and schema-7 monitor setup; legacy defaults retained | Tests pass |
| Phase-specific properties | VOF two incompressible phase properties; Eulerian 2–8 phase material and thermo settings | Tests pass |
| Phase interactions | Eulerian drag, virtual mass, optional heat transfer and surface tension selection | Tested for supported options |
| Solver/mesh/patch/field validation | Generator/preflight validates model selection, 3D volume mesh, patch roles, phase counts/properties and required field structure | Portable tests pass; native runtime validation pending |
| Workbench UI | Model selection, VOF and Eulerian setup editors integrated in MainWindow source | Static source contract passes; no Qt/Windows GUI build here |
| No incomplete runnable case | Case generation is implemented in its dedicated VOF/Eulerian phases, not in the foundation model-only stage | Phase separation reflected in code |

## Phase 2 — VOF case generation

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Foundation14 VOF solver | `incompressibleVoF` module via `foamRun` | Foundation14 source reference checked; target install unavailable |
| Solver fields | `alpha.<phase>`, `U`, `p_rgh` | Generator tests pass |
| Phase properties / gravity | Native `phaseProperties`, phase physical-property dictionaries and `constant/g` | Generator tests pass |
| Interface controls | MULES, alpha correctors/subcycles, compression, `maxAlphaCo` and supported controls | Generator tests pass |
| Initial volume fraction | Uniform and box-zone alpha initialization | Generator tests pass |
| Patch conditions | Patch roles mapped to supported alpha conditions; explicit alpha patch overrides represented in model data and native dictionary editing remains available | Generator tests pass; GUI does not yet expose a per-patch alpha override editor |
| Native system/constant tree | `fvSchemes`, `fvSolution`, `controlDict`, phase props and diagnostics | Generator tests pass |
| Safe preflight/update | Validation, stage/commit, case backup/restore and preservation of unrelated files | Generator tests pass |
| Actual VOF run | Not executed in this host | Foundation14 runtime pending |

## Phase 3 — VOF validation and integration

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Hydrostatic/static-interface test | Validation procedure documented; no numerical acceptance result generated here | Pending target machine |
| Transport/dam-break test | Validation procedure documented; no numerical acceptance result generated here | Pending target machine |
| Alpha bounds and phase-volume conservation | Native diagnostic function objects and output checking included | Generator/source tests pass; numerical conservation pending |
| Solver execution/time-step/log/monitor integration | Uses existing WSL runner and model-specific monitored fields (`p_rgh`, `U`, `alpha.<phase>`) | Portable contracts pass; runtime pending |
| Results fields and visualization | Alpha scalar/phase-fraction workspace and field discovery | Source contract/core discovery pass; Qt/VTK runtime pending |
| Animation | Alpha can be selected over saved time directories; live results wait for alpha, U and pressure fields before declaring a frame complete | Frame-gating tests pass; interactive playback pending |
| Reference comparison / refinement | Criteria documented in handoff | No actual CFD values available; pending target machine |

## Phase 4 — Eulerian model foundation and generation

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Foundation14 Eulerian solver | `multiphaseEuler` via `foamRun` | Foundation14 source/tutorial reference checked; target binary unavailable |
| Separate from VOF | Separate configuration, fields, generator, dispatch, metadata and controls | Tests pass |
| Phase-specific properties | Density/EOS/thermo/transport inputs and constant diameter model | Tests pass |
| Phase interactions | Schiller–Naumann drag, constant-coefficient virtual mass, optional Ranz–Marshall heat transfer and optional constant pair surface tension | Native dictionary structure tests pass |
| Native phase fields | `alpha.<phase>`, `U.<phase>`, `e.<phase>`, common `p_rgh` | Tests pass |
| Patch boundary handling | Alpha, energy, velocity and pressure boundary fields generated from mesh patch roles; native field editor allows per-patch edits | Structural checks pass; phase-specific inlet mixture editor is not implemented |
| Phase packing and residual fractions | Native `alphaMax` and `residualAlpha` | Foundation14 source key check and tests pass |
| Solver controls | Transient PIMPLE plus Foundation14 phase-flow correction settings | Dictionary contract tests pass |
| Unsupported models | RAS/LES, interphase mass transfer, population balance, lift, wall lubrication and turbulent dispersion not activated/exposed by current generator | Explicitly limited, not silently claimed |

## Phase 5 — Eulerian validation and integration

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Small verification case procedure | Target script checks Foundation14, `multiphaseEuler`, `checkMesh`, `foamRun`, saved phase fields and diagnostics | Script syntax and mocked script flow pass |
| Actual solver execution | Not run because Foundation14/WSL unavailable | Pending target machine |
| Phase fraction bounds/continuity/conservation | Per-phase alpha bound and volume diagnostics configured; script checks existence only | Numerical acceptance pending |
| Launch/stop/log/monitor integration | Uses existing solver process path, phase field monitor setup and `alphaRhoPhi.<phase>` flow metrics | Portable source/core tests pass; actual case pending |
| Results visualization | Phase alpha, U, e/T and p_rgh field discovery and scalar/vector routing | Source contract passes; actual VTK load pending |
| Regression for single-phase and VOF | Both included in 58-test Debug and Release matrices | 58/58 each |

## Phase 6 — shared workflow and regression

| Requirement | Current implementation | Evidence / status |
|---|---|---|
| Unified selection and case tree | Three-model selection; saved 2D extrusion dispatch to VOF/Eulerian; native dictionary access retained | See Phase 6/7 handoff; 60/60 Debug and Release |
| Correct solver/preflight/monitor/post-processing route | `incompressibleVoF` and `multiphaseEuler` dispatch; Eulerian marker lifecycle; p_rgh and per-phase flux monitors | Portable tests pass; native runtime pending |
| Switch model without cross-contamination | Separate markers/configurations/fields, stale phase cleanup and backup transaction | Generator tests pass |
| Old project open/save/reopen | Backward-compatible project model serialization | Core tests pass; Windows GUI workflow pending |
| Full regression | Debug 60/60 and Release 60/60 | Complete portable test matrix passes; details in Phase 6/7 validation results |
| Feature matrix / limitations | Handoff and this matrix | Complete |

## Phase 7 — final distribution

| Requirement | Current state | Why not complete |
|---|---|---|
| Root-level source overlay and Windows build/test workflow | Delivered for extraction over the existing source folder | Final friend installer remains gated on target GUI + Foundation14 solver acceptance |
| Development tools excluded | Not yet packaged as friend release | Current ZIP is source development package, not installation bundle |
| Clean Windows/WSL test | Not run | No Windows/MSVC/Qt/WSL/Foundation14 target is available in this host |

## Final release gate

The current deliverable is a tested **development source package**, not a fully validated multiphase product. Do not mark Phase 3 or Phase 5 as numerically validated and do not mark Phase 7 complete until the actual Foundation14 VOF and Eulerian cases, Qt/VTK animation, and legacy single-phase target regression pass on Windows/WSL. Numerical acceptance must include phase conservation, reference comparison, and mesh/time-step sensitivity, not merely a successful process exit.
