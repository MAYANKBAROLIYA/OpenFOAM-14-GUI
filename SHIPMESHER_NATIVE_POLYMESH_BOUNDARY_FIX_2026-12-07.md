# ShipMesher / snappyHexMesh native polyMesh boundary compatibility fix

Date: 2026-12-07
Baseline: user-provided `benchmarks (2).zip` source archive (CFD Workbench 0.8.0)

## Root cause

The ShipMesher workflow creates a mesh-preparation workspace. After `blockMesh` and `snappyHexMesh`, CFD Workbench reads `constant/polyMesh` as a native OpenFOAM mesh. The native OpenFOAM `boundary` dictionary identifies each patch by its patch name, polyPatch type, start face and face count. It does not contain Gmsh physical tags.

The native-mesh branch in `discoverMeshModelDefinitions()` already represented this correctly by creating boundary-patch definitions with `physicalTag == 0`. However, `serializeEngineeringModelConfiguration()` persisted that value and `deserializeEngineeringModelConfiguration()` rejected every value `<= 0`. Consequently, the Engineering Model could be discovered and shown in the Boundary Conditions dialog, but failed when saved project metadata was deserialized during project restore or case generation:

`Invalid boundary-patch physical tag.`

## Code changes

1. **Native physical-tag sentinel:** `physicalTag == 0` is now documented and accepted as “not applicable” for native OpenFOAM polyMesh patches. Negative tags and values outside the supported integer range remain invalid.
2. **Gmsh validation remains strict:** the deserializer is intentionally not the final authority for mesh identity. `validateEngineeringModelConfiguration()` compares saved tags against the selected mesh definitions. Gmsh meshes still have positive physical tags, so a zero-tag Gmsh assignment fails mesh-aware validation.
3. **Native project round-trip:** regression coverage loads the native OpenFOAM cube fixture, creates an Engineering Model, serializes/deserializes it, and validates it against the same native mesh.
4. **Multiple snappyHexMesh-style patches:** regression coverage models six separate named native patches (`waterinlet`, `airinlet`, `outlet`, `symmetry`, `bottom`, `hull`) and verifies that every no-Gmsh-tag patch survives project round-trip and validates.
5. **All physics routes:** the unified workflow regression now uses a deserialized native-mesh Engineering Model before testing native single-phase, VOF and Eulerian generation.
6. **Dialog explanation:** the Engineering Model dialog now describes native OpenFOAM polyMesh as named patch-based input and explains that no Gmsh physical-volume tags are synthesized.
7. **MSVC warning cleanup:** renamed the nested polyMesh file-size `error_code` in `solver_execution.cpp` to avoid shadowing the outer `sizeError` variable.
8. **MSVC path conversion guard:** the provided baseline already contains `.generic_string()` for native-polyMesh required-file paths in both `vof_case_generator.cpp` and `eulerian_case_generator.cpp`. A source regression assertion was added so these explicit conversions are not accidentally removed.

## Validation performed

Portable build:

```text
cmake -S . -B <build> -DCFDWORKBENCH_BUILD_GUI=OFF -DBUILD_TESTING=ON -DCMAKE_BUILD_TYPE=Release
cmake --build <build> --parallel 3
```

Result: **all configured portable C++ core and test targets built successfully**.

CTest:

- Tests 1–71: **71/71 passed**.
- Test 72 (`milestone10_runner_mock_integration`): **1/1 passed** separately because it is the longer runner integration check.
- Total: **72/72 passed**.
- The focused native engineering-model and unified case-generation tests passed, including the native save/reopen path and native single-phase/VOF/Eulerian case-generation paths.

The archive contains a historical `build-windows.log` whose C2665 diagnostic shows a path object being appended to a string vector. The source files in this baseline already use `.generic_string()` at those two locations; this is now guarded by a regression check. The log should not be treated as evidence that the current source still has that exact line of code.

## Not validated in this environment

- Native Windows MSVC 2022 + Qt 6.12 + VTK 9.4 GUI compilation and launch.
- Running ShipMesher, `blockMesh`, `snappyHexMesh`, `checkMesh`, or an OpenFOAM Foundation 14 solver against the user's actual hull case.
- OpenCASCADE CAD runtime; the portable Linux configure did not find OpenCASCADE and explicitly disabled native CAD import.

The native OpenFOAM fixture plus synthetic multi-patch case validates the relevant reader/model/persistence/case-generation contract. A Windows rebuild and one actual `checkMesh` on the user's ShipMesher output remain the final target-machine acceptance steps.
