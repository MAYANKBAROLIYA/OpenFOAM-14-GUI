# CFD Workbench — Milestone 4 Verification Record

**Date:** 22 November 2026
**Source:** Milestone 4 branch after implementation, before final checkpoint commit.

## Build and test matrix

| Toolchain/configuration | Build | CTest | Scope |
|---|---|---:|---|
| GCC 14.2 Debug | Passed | **27/27** | Full suite |
| GCC 14.2 Release | Passed | **27/27** | Full suite |
| GCC 14.2 ASan + UBSan Debug | Passed | **10/10 selected tests** | C++ core contracts; no claim for full mixed suite |
| Clang 17 Debug | Passed | **11/11 selected tests** | C++ core contracts plus OCP fixture test; no claim for full mixed suite |

New engineering-model executable: **38 checks, 0 failures** in GCC Debug, GCC Release, GCC ASan/UBSan and Clang 17 builds.

Python OCP fixture validation: **5/5 CAD fixtures passed** in complete GCC runs.

## Full GCC CTest composition (27 tests)

The complete GCC Debug and Release suites ran successfully. They cover:

- core and project-store contract;
- independent Python OCP CAD fixture validation;
- prior phase/milestone source-structure guards;
- M4 engineering-model source integration;
- M3 mesh workflow source integration;
- CAD architecture;
- Poiseuille analytical reference formula/source contract;
- CAD, Gmsh meshing and MSH I/O C++ contracts;
- legacy physics-configuration contract;
- new engineering-model setup contract;
- solver execution, monitoring and visualization contracts;
- Linux process-control smoke test.

## M4-specific coverage

The 38 direct checks cover:

1. Discovering physical volume regions from a 3D Gmsh mesh.
2. Preserving physical region name/tag and cell counts.
3. Discovering all named external boundary patches and face counts.
4. Creating default assignments and name-based suggestions.
5. Accepting valid laminar and RAS engineering configurations.
6. Independent velocity-inlet and pressure-outlet values per patch.
7. Round-tripping material, viscosity/density, turbulence, initial conditions, reference conditions, zones and patch values.
8. Revalidating restored model data against the same mesh.
9. Rejecting zero/non-finite material properties and unsafe material identifiers.
10. Rejecting unassigned/missing cell zones, missing/duplicate patches and zero inlet velocity.
11. Rejecting invalid turbulence intensity and invalid pressure-reference cell index.
12. Rejecting changed mesh signatures, ambiguous volume membership, uncovered external faces, physical surface mismatch, wrong-dimensional meshes and OpenFOAM polyMesh input.
13. Rejecting duplicate keys in serialized records.
14. Producing a model summary with derived kinematic viscosity.

## Qt and target-system acceptance boundary

The current portable Linux environment does not provide Qt 6 development files, the Windows/MSVC runtime, the Gmsh executable, WSL2 or OpenFOAM Foundation 14. Consequently the Qt GUI target was disabled for portable builds. The new dialog is included in the native GUI target and its wiring is checked by Python source-structure tests, but it has not been natively compiled or launched in this environment.

Not run: Windows GUI Debug/Release; OCCT-enabled native C++ build; actual Gmsh duct generation; GUI project save/reopen; Foundation 14 `gmshToFoam`; Foundation 14 `checkMesh`; `foamDictionary`; CFD run; physics benchmark.

The full Clang and ASan/UBSan mixed CTest invocations stalled in the command environment when executed as one complete suite. Selected contract subsets were rerun independently and passed. Do not interpret these as full CTest matrix passes.

## Reproduction commands

```bash
# GCC Debug
cmake -S . -B build/m4-debug -DCFDWORKBENCH_BUILD_GUI=OFF -DCFDWORKBENCH_ENABLE_OCCT=OFF -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/m4-debug --parallel 4
ctest --test-dir build/m4-debug --output-on-failure

# GCC Release
cmake -S . -B build/m4-release -DCFDWORKBENCH_BUILD_GUI=OFF -DCFDWORKBENCH_ENABLE_OCCT=OFF -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/m4-release --parallel 4
ctest --test-dir build/m4-release --output-on-failure

# Direct M4 contract
./build/m4-debug/cfdworkbench_engineering_model_tests
```
