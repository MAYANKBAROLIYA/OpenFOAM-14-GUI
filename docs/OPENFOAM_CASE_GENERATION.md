# OpenFOAM Foundation 14 case generation

## Scope

Phase 4 adds a Qt-independent case-generation service and a Qt dialog that exposes its initial laminar incompressible channel template. The generated case targets **OpenFOAM Foundation 14** and the `incompressibleFluid` solver module. It does not generate geometry or import meshes; it emits a `blockMeshDict`, and `blockMesh` is run separately through the WSL validation workflow. Full Gmsh and mesh-management integration remains Phase 5.

## Generated case layout

```text
<case>/
├── .cfdworkbench-generated
├── 0/
│   ├── U
│   └── p
├── constant/
│   ├── physicalProperties
│   └── momentumTransport
└── system/
    ├── blockMeshDict
    ├── controlDict
    ├── fvSchemes
    └── fvSolution
```

The generation marker identifies the owning generator, Foundation family/version, template and complete/incomplete generation state. It permits safe regeneration only in a directory previously marked as a CFD Workbench Foundation 14 case. An unmanaged non-empty target directory is refused. The service writes each file through a temporary file and replacement step and preserves unrelated result files when regenerating an owned case.

## Initial template

The first template is a two-dimensional, one-cell-thick rectangular channel extruded through a finite thickness and bounded by `inlet`, `outlet`, `bottomWall`, `topWall`, and `frontAndBack` patches. The front/back patches use `empty` for a 2D planar simulation.

Two boundary-condition modes are supported:

1. **Velocity inlet / pressure outlet:** fixed inlet velocity, zero-gradient pressure at inlet, fixed kinematic pressure at outlet, zero-gradient outlet velocity, no-slip channel walls.
2. **Pressure-driven channel:** fixed inlet and outlet kinematic pressure, zero-gradient velocity at the ends, no-slip channel walls.

The dialog configures channel dimensions, mesh divisions, kinematic viscosity, inlet value, steady/transient time mode, `endTime`, `deltaT`, and write interval. Density is not requested because this initial incompressible formulation uses kinematic pressure and kinematic viscosity.

## Foundation 14 dictionary choices

- `system/controlDict` sets `solver incompressibleFluid;` and time/write controls.
- `constant/physicalProperties` selects `viscosityModel constant;` and defines kinematic `nu`.
- `constant/momentumTransport` selects `simulationType laminar;`.
- `0/U` declares velocity dimensions; `0/p` declares kinematic-pressure dimensions.
- `system/fvSchemes` selects `steadyState` for steady mode or implicit `Euler` for transient mode. Steady convection uses bounded first-order upwind; transient convection uses first-order upwind.
- `system/fvSolution` defines pressure/velocity linear solvers and PIMPLE controls, with steady-state relaxation factors.
- `system/blockMeshDict` defines one structured hex block and the five named patches.

These choices follow Foundation 14 files and guide material, including the official `incompressibleFluid` cylinder tutorial and the official solution-control examples. The Foundation 14 tutorial uses `incompressibleFluid` in `controlDict`, constant kinematic viscosity in `physicalProperties`, `simulationType laminar` in `momentumTransport`, and the corresponding U/p field dimensions and PIMPLE controls:

- [Foundation 14 physicalProperties tutorial](https://github.com/OpenFOAM/OpenFOAM-14/blob/master/tutorials/incompressibleFluid/cylinder/constant/physicalProperties)
- [Foundation 14 momentumTransport tutorial](https://github.com/OpenFOAM/OpenFOAM-14/blob/master/tutorials/incompressibleFluid/cylinder/constant/momentumTransport)
- [Foundation 14 controlDict tutorial](https://github.com/OpenFOAM/OpenFOAM-14/blob/master/tutorials/incompressibleFluid/cylinder/system/controlDict)
- [Foundation 14 fvSchemes tutorial](https://github.com/OpenFOAM/OpenFOAM-14/blob/master/tutorials/incompressibleFluid/cylinder/system/fvSchemes)
- [Foundation 14 fvSolution tutorial](https://github.com/OpenFOAM/OpenFOAM-14/blob/master/tutorials/incompressibleFluid/cylinder/system/fvSolution)
- [Foundation 14 user guide: solution and algorithm control](https://doc.cfd.direct/openfoam/user-guide-v14/fvsolution)

The official guide describes the supported `GAMG`, `smoothSolver`, PIMPLE and relaxation controls; a Foundation 14 planar-contraction tutorial also demonstrates the GAMG/DIC combination used by this template.

## Structural validation versus OpenFOAM validation

`OpenFoamCaseGenerator::validateGeneratedCase()` performs local checks: required files, FoamFile object labels, balanced dictionary delimiters, expected solver/physics keys, named patch coverage and completion marker. It is a useful early error detector, **not a full OpenFOAM dictionary parser**.

The authoritative validation script is `scripts/validate-openfoam-case.sh`. In an Ubuntu 24.04 WSL2 environment with OpenFOAM Foundation 14 installed at `/opt/openfoam14`, it:

1. sources `/opt/openfoam14/etc/bashrc` and verifies `WM_PROJECT_VERSION=14`;
2. uses `foamDictionary` to read the selected solver, laminar model and viscosity;
3. runs `blockMesh`;
4. runs `checkMesh`;
5. optionally runs `foamRun` when invoked with `--run`.

Windows orchestration is provided by `scripts/verify-phase4.ps1`. Run it from PowerShell on the target Windows installation. It delegates the Windows MSVC/Qt and WSL preflight to the existing Phase 3 verifier. Use `-ValidateExample` to run `foamDictionary`, `blockMesh` and `checkMesh` in WSL; add `-RunSolver` only when you intend to run the full reference simulation.

## Poiseuille analytical reference

`examples/PoiseuilleChannel` is a pressure-driven steady laminar 2D channel case generated by the same C++ generator. The chosen values are:

| Parameter | Value |
|---|---:|
| Length, L | 2.0 m |
| Height, H | 0.02 m |
| Extrusion thickness | 0.001 m |
| Cells | 400 × 40 × 1 |
| Kinematic viscosity, nu | 1.0e-5 m²/s |
| Inlet kinematic pressure | 0.06 m²/s² |
| Outlet kinematic pressure | 0 m²/s² |
| Hydraulic diameter, Dh = 2H | 0.04 m |

For ideal fully developed laminar plane-Poiseuille flow, with kinematic pressure drop `deltaP = Δp/ρ`,

\[
U_x(y)=\frac{\Delta p/\rho}{2\nu L}y(H-y),\quad
\bar U=\frac{(\Delta p/\rho)H^2}{12\nu L},\quad
U_{max}=1.5\bar U.
\]

This gives analytical `Ubulk = 0.1 m/s`, `Umax = 0.15 m/s`, and `Re_Dh = Ubulk*Dh/nu = 400`. The supplied `reference_profile.csv` contains 201 values generated directly from this closed-form expression. `scripts/compare_poiseuille.py` compares a CSV exported from a CFD result (columns `y_m`, `Ux_m_per_s`) against the formula and reports profile L2, bulk velocity and peak velocity errors. For centre-cell exports that do not include wall-face samples, the comparator adds the known no-slip zero-velocity endpoints before integrating the bulk velocity; the input profile must cover the near-wall regions.

**The supplied CSV is analytical reference data, not OpenFOAM output.** The automatic CTest compares this analytical file against the same formula as a test of reference generation and comparison-script behavior; it is not an independent CFD benchmark. A real solver benchmark requires running `blockMesh`, `checkMesh` and `foamRun`, exporting a centreline profile from the computed result (preferably away from inlet/outlet development regions), and comparing the exported CFD CSV with `compare_poiseuille.py`. Record the actual mesh report, solver completion, continuity/residual behaviour, sample location and comparison errors before reporting benchmark validation.

## Current limitations

- Only a 2D laminar incompressible channel template is generated.
- No turbulence models, compressible flows, rotating zones, multiphase models or arbitrary geometry.
- The GUI dialog writes dictionaries but does not launch `blockMesh`; that mesh workflow is Phase 5.
- The structural validator is not a substitute for `foamDictionary` or the OpenFOAM runtime.
- Windows/WSL authoritative checks and the actual Poiseuille CFD run must still be performed on the user's configured machine.
