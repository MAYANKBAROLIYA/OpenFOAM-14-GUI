# Change report — integrated Phase B–F

See `docs/handoffs/PHASE_B_TO_F_FINAL_HANDOFF.md` for the complete handoff, scope map, target-machine acceptance steps and limitations.

Notable corrections in this integrated delivery:

- Root-level function-object entries are now generated for Foundation 14 `foamPostProcess -dict` dictionaries; no extra `functions {}` wrapper is emitted.
- The same dictionary contract is used by the 2D cavity sampler and all M10 sample cases.
- The M9 post-processing test, M10 benchmark harness and Phase B–F integrated acceptance test explicitly guard this structure.
- Project mode changes now move the `ddtSchemes` default to a compatible Euler/steadyState choice when necessary.

Portable Linux Debug and Release core builds and all 49 CTest tests pass in each configuration. Windows GUI and real Foundation 14 runtime acceptance remain target-machine checks, as recorded in the handoff.
