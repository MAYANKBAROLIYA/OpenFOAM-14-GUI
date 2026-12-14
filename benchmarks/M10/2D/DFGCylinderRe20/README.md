# DFG 2D-1 cylinder benchmark — Re=20 (optional M10 case)

This is an optional engineering benchmark using the Schäfer–Turek / FeatFlow
DFG 2D-1 configuration. It complements the mandatory Poiseuille, cavity and
3D duct cases. It is kept separate because it requires WSL Gmsh and Foundation
14 `gmshToFoam`, not just `blockMesh`.

## Model

| Quantity | Value |
|---|---:|
| Domain | `[0, 2.2] × [0, 0.41] m` minus a circle |
| Cylinder centre | `(0.2, 0.2) m` |
| Cylinder diameter | `0.1 m` |
| Extrusion | `0.001 m`, one layer, `frontAndBack empty` |
| Mean inlet speed | `0.2 m/s` |
| Parabolic inlet maximum | `0.3 m/s` |
| Kinematic viscosity | `0.001 m²/s` |
| Reynolds number | `Umean D / nu = 20` |
| Solver | Foundation 14 `incompressibleFluid`, steady SIMPLE |

The parabolic inlet is applied by `codedFixedValue`. The cylinder is a separate
wall patch so `forceCoeffs` can integrate its surface forces. The force
coefficient reference uses `Aref = D × span` and `lRef = D`.

## Published reference values

From the DFG/FeatFlow stationary Re=20 benchmark:

- Drag coefficient `Cd = 5.57953523384`
- Lift coefficient `Cl = 0.010618948146`
- Pressure difference `p(0.15,0.2) - p(0.25,0.2) = 0.11752016697`

These are external reference values, not CFD output. See the FeatFlow benchmark
reference linked in the M10 validation report. Screening limits are 5% for Cd
and pressure difference and an absolute 0.005 for Cl; they are engineering
screening thresholds, not a replacement for mesh-convergence studies.

## Run

From Ubuntu-24.04/WSL with Foundation 14 and Gmsh installed:

```bash
bash scripts/run-milestone10-dfg-cylinder.sh
```

The runner creates an isolated `/tmp` case copy, generates an ASCII MSH 2.2
mesh, imports it through `gmshToFoam`, assigns nested boundary patch types via
Foundation 14 `foamDictionary` paths, runs `checkMesh`, `foamRun` and
`foamPostProcess`, and saves logs and results under
`validation-results/M10/dfg-cylinder-*`. It never edits this source case.

The Gmsh geometry and OpenFOAM dictionaries are supplied but have not been run
in this container because Gmsh and OpenFOAM Foundation 14 are unavailable.
Therefore, this is an included optional benchmark definition, not a claimed
validated cylinder result. Review `checkMesh`, convergence and force histories
on the target machine.
