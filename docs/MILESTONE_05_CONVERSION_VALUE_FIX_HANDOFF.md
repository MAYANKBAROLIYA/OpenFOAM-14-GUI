# Milestone 5 — `foamDictionary -value` Conversion Fix Handoff

## Scope

This is a narrowly scoped correction to the M5 Gmsh → OpenFOAM conversion helper in the supplied M11 project. It does not change the numerical solver, mesh format conversion, patch mapping algorithm, cell-zone mapping, checkMesh staging, transactional polyMesh deployment, CAD or GUI layout.

## Root cause confirmed

The embedded conversion script is returned by `renderConversionScript()` in:

`src/backends/openfoam/three_d_case_generator.cpp`

The two readbacks now use the required Foundation 14 value-only output:

```bash
actual_poly_type=$(foamDictionary -entry "$patch_type_entry" -value constant/polyMesh/boundary)
actual_physical_type=$(foamDictionary -entry "$patch_physical_type_entry" -value constant/polyMesh/boundary)
```

Without `-value`, `foamDictionary` returns formatted dictionary output. The script's whitespace/semicolon cleanup can collapse output such as `type wall;` to `typewall`, and similarly to `physicalTypewall`, even though the underlying boundary dictionary value is correctly `wall`.

## Why an existing case stayed stale

The application does not execute the embedded C++ raw string directly. On case generation, `renderFiles()` writes it into the case-local file:

`system/cfdw-convert-gmsh-to-foam.sh`

The GUI later invokes that case-local file with `bash system/cfdw-convert-gmsh-to-foam.sh`. Rebuilding the executable therefore updates the generator for future cases, but does not rewrite scripts already present in existing case directories. This was the reason the C++ source/executable could be updated while the conversion GUI still ran the old commands.

## Permanent update mechanism

`ThreeDCaseGenerator::refreshConversionScript(caseDirectory)` now:

1. Confirms the target is a real, complete, recognized CFD Workbench Foundation 14 M5 imported-mesh case.
2. Confirms the source mesh and the patch/cell-zone manifests are present, non-empty and not symbolic links.
3. Refuses to replace a symbolic-link conversion helper.
4. Atomically rewrites only `system/cfdw-convert-gmsh-to-foam.sh` from the current embedded generator.
5. Checks that both `-value` readback commands are present after the write.

`OpenFoamPanel::convertGmshMesh()` calls this refresh immediately before launching the M5 helper through the existing WSL/OpenFOAM runner. Both new cases and already-generated M5 cases consequently receive the corrected helper. Other case files are not regenerated or overwritten.

## Duplicate path investigation

The supplied source tree has one C++ `renderConversionScript()` implementation and one `renderFiles()` output mapping for `system/cfdw-convert-gmsh-to-foam.sh`. The UI has one M5 execution path that runs this case-local script. `MainWindow` checks the case/helper presence but is not a second script generator. No second embedded copy of the old readback commands was found in source files.

## Changed files

- `src/backends/openfoam/three_d_case_generator.cpp` — corrected both readbacks and added guarded atomic refresh.
- `src/backends/openfoam/three_d_case_generator.h` — declared the refresh operation.
- `src/ui/openfoam_panel.cpp` — refreshes the selected M5 case helper before invoking Bash.
- `tests/three_d_case_generator_tests.cpp` — checks generated commands, stale-case refresh, non-M5 refusal and preservation of unrelated case files.
- `tests/milestone5_conversion_script_mock_test.py` — checks exact generated shell text, verifies the GUI refresh-before-launch wiring, requires `-value` in the runtime mock arguments, and deliberately reproduces the old `typewall` / `physicalTypewall` failure when the flags are removed.
- `README_INSTALL.txt` — documents why existing case scripts needed refresh and the new behavior.

## Verification performed

- Portable Debug CMake/Ninja build: **47/47 build steps passed**.
- Focused CTest selection: **4/4 passed** (`milestone5_3d_case_generation_structure`, `milestone5_conversion_script_mock`, `milestone5_check_mesh_workflow_structure`, `three_d_case_generator_contract`).
- Full portable regression batch excluding the previously intermittent `milestone10_runner_mock_integration`: **38/38 passed**.
- `python3 -m py_compile tests/milestone5_conversion_script_mock_test.py`: passed.
- Direct `python3 tests/milestone5_conversion_script_mock_test.py`: passed.

The mock proves generated-script behavior, argument ordering and failure handling; it is not a real OpenFOAM Foundation 14 conversion run.

## Remaining target-machine check

The available environment did not include the user's Windows MSVC/Qt/VTK GUI toolchain or WSL OpenFOAM Foundation 14 runtime. On the Windows machine, rebuild the Release GUI and run Convert Gmsh Mesh on an existing M5 case without regenerating that case. The OpenFOAM Integration log should report:

`Refreshed the case-local M5 conversion helper from the current application build before execution.`

Then inspect the case file and confirm both lines contain `-value`, and execute the actual Foundation 14 conversion. The original MSH 4.1 → ASCII MSH 2.2 workflow and `gmshToFoam` behavior are unchanged.
