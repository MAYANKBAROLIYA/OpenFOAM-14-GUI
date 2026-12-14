# CFD Workbench — Phase 3 release notes

**Version:** `0.4.0`
**Git tag:** `v0.4.0-phase3`

## Added

- Backend-neutral process command and adapter interface.
- WSL distribution parsing for UTF-8 and UTF-16LE output.
- WSL2 Ubuntu distribution selection and OpenFOAM Foundation 14 environment probing.
- Windows drive / WSL mount and WSL UNC path conversions.
- Safe argument-vector construction for WSL process invocation.
- Asynchronous Qt `QProcess` execution with stdout/stderr, exit state and best-effort stop.
- OpenFOAM Integration dock with environment detection, `foamRun -help`, stop and path conversion.
- Windows Phase 3 preflight/build/test/deployment script.

## Portable validation

- 72/72 C++ contract checks passed.
- GCC 14.2 Debug and Release: 4/4 CTest targets passed in each configuration.
- GCC 14.2 AddressSanitizer + UndefinedBehaviorSanitizer: 4/4 passed.
- Clang 17 Debug: 4/4 passed.
- The release ZIP was freshly extracted; its Git tree and all phase tags were verified, and its Debug and Release builds independently passed 4/4 CTest targets each.

## Validation boundary

Portable C++ parsers, path conversions, command-argument construction and backend interface tests are run in the Linux validation environment. Native Windows Qt/MSVC build, GUI startup and live WSL/OpenFOAM invocation must be verified with `scripts/verify-phase3.ps1` on the target Windows installation.

No OpenFOAM CFD case, mesh or benchmark is generated or validated in this phase.

## Continue with

Read `docs/HANDOFF_CURRENT.md` or `docs/handoffs/PHASE_03_HANDOFF.md`. The next phase is Phase 4 — OpenFOAM case generator.
