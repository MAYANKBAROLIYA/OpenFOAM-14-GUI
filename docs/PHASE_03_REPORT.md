# Phase 3 completion report — OpenFOAM integration

**Application version:** `0.4.0`
**Checkpoint tag:** `v0.4.0-phase3`
**Scope:** WSL2 / Ubuntu / OpenFOAM Foundation 14 detection, process execution, output capture and path conversion.

## Implemented

- Backend-neutral `BackendCommand` and `IProcessBackend` contract in `src/backends/common/process_backend.h`.
- Dependency-free WSL helpers for UTF-16LE/UTF-8 distribution output parsing, WSL distribution/version parsing, OpenFOAM environment-marker parsing, Windows↔WSL path conversion and safe `wsl.exe` argv construction.
- Qt `WslProcessRunner` using asynchronous `QProcess` operations to locate WSL, enumerate distributions, probe Ubuntu/OpenFOAM Foundation 14, execute `foamRun -help`, collect stdout/stderr, report exit status and request command termination.
- OpenFOAM Integration dock with detection, command smoke-test, stop and path-conversion controls.
- Main-window Tools action, View dock toggle, Console/status-bar reporting and startup status text.
- Windows PowerShell verifier for WSL/OpenFOAM preflight, MSVC Debug/Release build/test/deploy and optional launch.
- Updated architecture, integration guide, roadmap, README and cross-chat handoff.

## Portable tests

The portable C++ core compiled on the Linux runner with the available C++ toolchain. Unit/contract tests exercise:

- WSL distribution table parsing, including UTF-16LE fixture bytes and default marker;
- Ubuntu/OpenFOAM probe parsing and incomplete probe rejection;
- Windows drive ↔ WSL mount path conversions;
- WSL UNC ↔ Linux path conversions and distribution mismatch rejection;
- absolute-path and distribution-token validation;
- construction of separate WSL argv elements, including arguments with spaces and shell metacharacters;
- backend-neutral process interface contract;
- existing Phase 0–2 project and UI source contracts.

Final portable validation performed in the development container:

| Configuration | Compiler / mode | Result |
|---|---|---:|
| `linux-core-validation` | GCC 14.2, Debug | 4/4 CTest targets passed |
| `linux-core-release` | GCC 14.2, Release | 4/4 CTest targets passed |
| `build/linux-asan` | GCC 14.2, Debug + AddressSanitizer + UndefinedBehaviorSanitizer | 4/4 CTest targets passed |
| `build/linux-clang` | Clang 17, Debug | 4/4 CTest targets passed |

The direct C++ contract executable reports **72/72 checks passed**. The four CTest targets are the core contract executable plus the Phase 1, Phase 2 and Phase 3 source-structure checks. `git diff --check` also passed.

The final ZIP was extracted into a new directory. The embedded Git repository opened with a clean working tree and all phase tags (`v0.1.0-phase0` through `v0.4.0-phase3`). The extracted source independently configured, built and passed **4/4 CTest targets in Debug and 4/4 in Release**, with the 72/72 C++ contract count reproduced. These portable tests validate the Qt-independent core and source contracts; they do not compile the Windows-only Qt/QProcess application.

## Windows acceptance pending

The current execution environment is Linux and does not provide Windows `wsl.exe`, MSVC 2022 or the Qt 6.12 MSVC Widgets SDK. Therefore, these have **not** been executed here:

- native Windows GUI compilation/linking;
- Qt Widgets startup smoke test for this version;
- WSL distribution detection from the GUI;
- real `foamRun -help` invocation from the GUI;
- live stdout/stderr display and Windows process termination behavior.

The script `scripts/verify-phase3.ps1` is supplied to run those checks on the user's configured Windows 11 system. Do not describe the Windows acceptance test as passed until that script and the manual GUI smoke test succeed.

## Known limitations

- Initial supported environment is Ubuntu-24.04 on WSL2 with OpenFOAM Foundation 14 at `/opt/openfoam14`.
- Stop currently terminates/forces the Windows `wsl.exe` launcher. Reliable process-tree cancellation inside the distribution and graceful simulation stop/restart belong to Phase 7.
- The path converter maps path representations; it does not transfer files or create shared-folder links.
- No case dictionaries, geometry, mesh, physics settings, or simulation are generated/executed in this phase.
- `foamRun -help` is a smoke test only, not benchmark validation.

## Handoff summary

Phase 0–2 project foundation, Qt interface and project management are preserved. Phase 3 adds WSL/OpenFOAM detection and execution as an isolated backend. Start Phase 4 by designing a versioned OpenFOAM case model and validating generated OpenFOAM 14 dictionaries against real utility/solver checks; do not move case-generation logic into the process runner or UI widget.
