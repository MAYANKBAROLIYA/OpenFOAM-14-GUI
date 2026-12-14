# CFD Workbench — Milestone 5 Final Integration Package

**Application:** CFD Workbench 0.8.0  
**Git branch:** `milestone-5-3d-openfoam-case-generation`  
**Git HEAD retained:** `5bc8e00055b680b6c61c575bc80ee798a2536a21`  
**Milestone:** M5 — OpenFOAM 3D case generation and Check Mesh workflow

## Delivered M5 workflow

The integrated M5 source contains the Check Mesh workflow repair:

1. Validate the selected OpenFOAM case root and source Gmsh mesh.
2. Resolve the selected project/case paths and convert Windows paths for WSL execution.
3. Prepare the case structure and `system/controlDict`.
4. Convert Gmsh 4.1 to an ASCII MSH 2.2 staging file when needed, preserving the original MSH 4.1 source.
5. Run `gmshToFoam` on the staged mesh.
6. Verify the generated `constant/polyMesh` files before mesh checking.
7. Run `checkMesh -allTopology -allGeometry` only after conversion/mesh preflight.
8. Capture the command output and distinguish failure, warnings, inconclusive output and clean completion.

The Check Mesh action does not launch `foamRun`.

## Preservation

- The uploaded M5 Git branch, HEAD, historical commits and tags are retained.
- The pre-existing uncommitted M5 worktree changes are retained.
- Existing CAD, Qt, Gmsh, M4 engineering-model, solver and visualization source is retained.
- The existing OpenCASCADE implementation remains enabled by default.
- No numerical solver implementation is changed as part of the Check Mesh repair.

## Windows build/deployment corrections in this package

The user's clean extraction initially configured without `OpenCASCADE_DIR`; this disabled native CAD at configure time even though OCCT 7.9.3 was installed. `cmake/ProjectSettings.cmake` now automatically discovers the known OCCT 7.9.3 installation at:

`C:/opencascade-7.9.3-vc14-64/opencascade-7.9.3-vc14-64/cmake`

An explicitly configured valid `OpenCASCADE_DIR` still takes precedence.

The CAD geometry CTest now copies the complete OCCT runtime DLL set beside its own test executable and launches with the test executable directory, OCCT bin directory, Qt bin directory and inherited system PATH. This is intentional: CTest launches each test process independently, so deploying DLLs only beside `CFDWorkbench.exe` is insufficient.

The Qt startup smoke test launches with the application-local DLL directory and application-local `platforms` directory. The offscreen platform plugin (`qoffscreen.dll` or its Debug-suffixed variant) is explicitly copied from the configured Qt kit alongside the platform plugin deployed by `windeployqt`. The test's PATH includes the application directory and Qt/OCCT runtime directories. This addresses the runtime-deployment gaps revealed by the user's previous Windows CTest run; the updated Windows run is still required to confirm the fix on the target machine.

The M0 provenance metadata preserves the original uploaded Git baseline (`586ed96`, tag `v0.8.0-phase7`) while separately identifying the M5 integration branch and tag. This resolves the stale M0 structural-test expectation without rewriting Git history.

## Verification performed for this final package

On the available Linux validation host, with GUI deliberately disabled and OCCT native C++ integration unavailable:

- Fresh Debug configure: passed.
- Debug core build: passed.
- Debug CTest: **32/32 passed**.
- Fresh Release configure: passed.
- Release core build: passed.
- Release CTest: **32/32 passed**.
- M5 conversion shell mock: passed as part of CTest.
- M5 Check Mesh workflow structure test: passed as part of CTest.
- M0 consolidation/provenance structure test: passed as part of CTest.
- Windows runtime deployment structure test: **6/6 checks passed** as part of CTest.

On the user's Windows workstation, the earlier integrated candidate was configured with OpenCASCADE 7.9.3 enabled and the complete MSVC Debug GUI/core/test targets compiled successfully. That earlier candidate's CTest run exposed OCCT/Qt runtime DLL discovery failures and the stale M0 metadata assertion. The final v2 package adds per-test OCCT deployment, an app-local offscreen Qt plugin and the corrected M0 baseline metadata. The user attempted to extract the earlier final ZIP by entering the PowerShell-only `Expand-Archive` cmdlet directly in CMD; CMD rejected it, so the subsequent test run did not use that earlier final ZIP. The v2 Windows CMake/runtime changes have not yet been re-run on the user's machine.

## Engineering validation boundary

The supplied handoff records successful manual Gmsh 4.1 → MSH 2.2 → `gmshToFoam` conversion under OpenFOAM Foundation 14, with the expected 966 tetrahedral cells, 516 boundary faces and `walls` patch. It also records the 72-cell small-determinant warning and explains its face-area-tensor origin. That warning is not suppressed.

The final GUI-driven Check Mesh workflow has not yet been observed succeeding on the user's Windows + WSL2 installation. Therefore, this package is source-integrated and portable-regression-tested, but a claim of full end-to-end Windows GUI/WSL acceptance would be premature. The remaining acceptance action is one Windows Debug/Release CTest run followed by one real GUI Check Mesh run on the existing test project.

## Windows commands for the final package

From CMD, invoke PowerShell explicitly to extract the root-level ZIP over the existing project directory (replace the ZIP filename if using a different download name):

```bat
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "Expand-Archive -LiteralPath '%USERPROFILE%\Downloads\CFDWorkbench_M5_Final_Integrated_v2.zip' -DestinationPath 'C:\CFDWorkbench_M5_CheckMesh_Integrated' -Force"
```

Then run from the project root:

```bat
cd /d C:\CFDWorkbench_M5_CheckMesh_Integrated
cmake --preset windows-msvc2022
cmake --build --preset windows-debug --clean-first --parallel 4
ctest --preset windows-debug
cmake --build --preset windows-release --clean-first --parallel 4
ctest --preset windows-release
```

The CMake configure step now discovers the known OCCT 7.9.3 installation automatically, provided it remains at the recorded path. No manual PATH edit or OCCT reinstall should be required.

After tests pass, launch `build\windows-msvc2022\Debug\CFDWorkbench.exe`, open the existing M5 project, and execute Check Mesh. Preserve the generated log and checkMesh report as the final Foundation 14 acceptance evidence.


## 22 November 2026 — latest dialog/closed-domain follow-up

The current source snapshot includes a focused follow-up for the Windows GUI issue discovered after the first 30/30 Windows CTest run:

- The 3D Engineering Model Setup dialog now fits within the active screen's available geometry. Its form scrolls, while the existing Save Engineering Model/Cancel footer remains visible outside the scroll area.
- No-slip walls default to stationary velocity `(0,0,0)`; suggested velocity inlets retain a `(1,0,0)` starter velocity.
- Laminar closed domains with wall/symmetry boundaries can be saved and passed to the M5 case generator without inventing an inlet/outlet pair. One-sided inlet/outlet assignments remain rejected; RANS initialization still requires a velocity inlet.
- New regression tests cover the one-patch `walls` configuration, closed-domain case generation, wall defaults, screen-aware dialog sizing and footer placement.

Latest portable revalidation on GCC 14.2: Debug build and CTest **31/31 passed**; Release build and CTest **31/31 passed**. GUI was disabled and OpenCASCADE was not available on this Linux host, so the new Qt dialog sizing change has not been compiled here.

The user has independently reported a Windows CTest result of **30/30 passed** on the immediately preceding source snapshot and provided a screenshot confirming the standalone application, CAD import, Gmsh mesh import and OpenFOAM Foundation 14 detection. The updated dialog/closed-domain source must now be rebuilt on Windows, followed by saving the all-wall engineering model, generating its case and running the real MSH conversion plus `checkMesh` through WSL. Until that is done, the M5 real GUI/solver-mesh acceptance gate remains open.

Detailed follow-up: `docs/MILESTONE_05_DIALOG_AND_CLOSED_DOMAIN_FIX.md`.


## Follow-up after the observed Foundation 14 path abort (22 November 2026)

The user's real output showed Gmsh successfully exporting MSH 2.2, followed by `gmshToFoam` aborting in `fileName::stripInvalid()` because the case working directory was under `/mnt/c/Users/MAYANK BAROLIYA/...`. The mesh was not imported, so this was not a `checkMesh` quality verdict.

The latest source fixes this by executing M5 conversion commands from a temporary WSL Linux filesystem case beneath `/tmp/cfdw-m5-convert.XXXXXX`, then committing validated `polyMesh` and MSH2 files back to the persistent case only after checkMesh succeeds. A separate generated helper stages already-converted M5 cases beneath `/tmp` for later checkMesh. The original MSH 4.1 remains untouched; previous polyMesh is protected by rollback; legacy non-M5 direct checkMesh execution remains unchanged.

Latest portable validation after this fix: GCC 14.2 Debug CTest **31/31 passed**; Release CTest **31/31 passed**; `git diff --check` passed. The space-path regression mock deliberately uses a case directory containing spaces. These builds have GUI disabled and do not include the user's actual Windows/WSL Foundation 14 runtime. The updated source must be built on Windows, the M5 case regenerated to deploy the helper scripts, and the real GUI-driven Foundation 14 conversion/checkMesh output reviewed before M5 is accepted.

See `docs/MILESTONE_05_WSL_CASE_PATH_SPACES_FIX.md`.
