# Phase 6 — Verification Record

**Application version:** `0.7.0`
**Release tag:** `v0.7.0-phase6`
**Baseline:** Phase 5 `v0.6.0-phase5` (`2da6663`)

> This record separates portable C++ service evidence from native Windows/Qt, OpenFOAM parser, mesh and solver validation. No CFD benchmark is claimed.

## Repository baseline

The supplied Phase 5 archive was unpacked and inspected before edits. Git was at `2da6663` tagged `v0.6.0-phase5`, the working tree was clean, and the previous Phase 0–5 tags and source history were present. The baseline Linux Debug configuration passed 9/9 CTest tests before Phase 6 changes.

## Phase 6 portable test matrix

| Configuration | Build | CTest | Evidence |
|---|---|---:|---|
| GCC 14.2 Debug | Passed | 11/11 | `linux-core-validation` preset |
| GCC 14.2 Release | Passed | 11/11 | `linux-core-release` preset |
| GCC 14.2 ASan + UBSan Debug | Passed | 11/11 | AddressSanitizer leak detection and UBSan stack traces enabled |
| Clang 17 Debug | Passed | 11/11 | Separate Ninja build directory |

Direct contract executables:

- `cfdworkbench_core_tests`: **104/104** checks passed.
- `cfdworkbench_mesh_io_tests`: **32/32** checks passed.
- `cfdworkbench_physics_configuration_tests`: **51/51** checks passed, zero failures.
- `tests/phase6_physics_configuration_structure_test.py`: passed.
- `bash -n scripts/validate-phase6-physics.sh`: passed.
- `git diff --check`: passed.

The Phase 6 C++ contract tests exercise `nu=mu/rho`, turbulence initialization formulae, laminar/kEpsilon/kOmegaSST dictionary and field output, wall functions, pressure reference entries, blockMesh/polyMesh patch discovery and type updates, dotted patch-name matching, incomplete/stale/unsupported patch rejection, backup creation, and invalid configuration rejection.

### Reproduction commands

Portable Debug and Release:

```bash
cmake --preset linux-core-validation
cmake --build --preset linux-core-validation --parallel
ctest --preset linux-core-validation --output-on-failure

cmake --preset linux-core-release
cmake --build --preset linux-core-release --parallel
ctest --preset linux-core-release --output-on-failure
```

Sanitizer build (GCC):

```bash
cmake -S . -B build/linux-core-asan -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI:BOOL=OFF -DBUILD_TESTING:BOOL=ON \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' \
  -DCMAKE_EXE_LINKER_FLAGS='-fsanitize=address,undefined'
cmake --build build/linux-core-asan --parallel
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=print_stacktrace=1 \
  ctest --test-dir build/linux-core-asan --output-on-failure
```

Clang 17 build:

```bash
cmake -S . -B build/linux-core-clang -G Ninja \
  -DCFDWORKBENCH_BUILD_GUI:BOOL=OFF -DBUILD_TESTING:BOOL=ON \
  -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++
cmake --build build/linux-core-clang --parallel
ctest --test-dir build/linux-core-clang --output-on-failure
```

## Target-machine acceptance still required

The active development container did not include Windows/MSVC 2022, the Qt 6.12 MSVC SDK, WSL2 or OpenFOAM Foundation 14 executables. The following checks are **not verified by this record**:

- Native Windows MSVC 2022 x64 Debug and Release builds of the Qt application.
- `CFDWorkbench.exe --self-test`, actual startup and interactive Physics Setup dialog behaviour.
- Real Foundation 14 `foamDictionary` parsing for laminar, kEpsilon and kOmegaSST configurations.
- Foundation 14 `checkMesh` on a real imported/generated mesh after patch-role changes.
- `foamRun` execution, residuals, convergence, output fields or any CFD benchmark.

PowerShell syntax and native Qt compilation could not be executed here (`pwsh` and Qt 6 Widgets SDK are absent). Source-structure checks are not a substitute for compiling the GUI.

## Target Windows / WSL procedure

1. From PowerShell in the project root, build/test/deploy and launch the application:

   ```powershell
   .\scripts\verify-phase6.ps1 `
     -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
     -Launch
   ```

2. In the application, open a project, select/create a Foundation 14 `incompressibleFluid` case, and import/generate its mesh. Open **Physics → Physics Models & Boundary Conditions…**. Assign every mesh patch and apply a laminar configuration first. Inspect `constant/physicalProperties`, `constant/momentumTransport`, `0/U`, `0/p`, `system/fvSolution`, `system/fvSchemes` and the backup directory.

3. Run the Foundation 14 parser:

   ```powershell
   .\scripts\verify-phase6.ps1 `
     -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
     -ValidateCase `
     -CaseDirectory "C:\path\to\OpenFOAMCase"
   ```

4. Repeat for RAS `kEpsilon` and `kOmegaSST` and confirm the corresponding `0/k`, `0/epsilon` or `0/omega`, and `0/nut` fields parse.

5. If `constant/polyMesh` exists, add `-CheckMesh` to the command. Inspect all warnings and the saved `log.phase6.checkMesh`.

The WSL script can also be invoked directly from the existing Ubuntu 24.04 WSL distribution:

```bash
bash scripts/validate-phase6-physics.sh /path/to/OpenFOAMCase
bash scripts/validate-phase6-physics.sh /path/to/OpenFOAMCase --check-mesh
```

It sources `/opt/openfoam14/etc/bashrc`, confirms Foundation 14, parses the selected dictionaries/fields with `foamDictionary`, and optionally calls `checkMesh`. It does not start `foamRun`.

## Acceptance statement

**Phase 6 portable C++ service implementation is built and tested in four compiler/configuration combinations.** Native Qt/Windows GUI, Foundation 14 parser and `checkMesh` runtime acceptance remain pending on the user's target installation. Solver-run and benchmark validation are not claimed; those belong to later end-to-end verification once the case is parsed and executed.
