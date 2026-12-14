# OpenFOAM Foundation 14 physics configuration (Phase 6)

Phase 6 adds a Qt-independent configuration service and a Qt Widgets dialog for the initial **incompressible Newtonian `incompressibleFluid`** workflow. It configures an existing case; it does not generate a mesh or launch `foamRun`.

## Supported input and model scope

- Density `rho` in kg/m³ and dynamic viscosity `mu` in Pa·s. The service computes `nu = mu/rho` in m²/s. `nu` is written as the constant kinematic viscosity used by the incompressible case. `rho` is retained in `constant/physicalProperties` as the entered fluid property for traceability / later force reporting; the incompressible pressure field `p` remains kinematic pressure, not Pa.
- Momentum transport: laminar, RAS standard `kEpsilon`, or RAS `kOmegaSST`.
- Uniform vector velocity at all patches assigned the Inlet role, initial internal velocity, uniform kinematic pressure at all Outlet patches, initial internal kinematic pressure, and pressure reference cell/value in the existing SIMPLE or PIMPLE control block.
- Per-patch roles: Inlet, Outlet, no-slip Wall, Symmetry, Empty, or Open (zero-gradient velocity/pressure/turbulence fields). Every patch in the selected case must be assigned exactly once. At least one Inlet and one Outlet are required in this initial external-flow setup.
- All inlet patches share the configured inlet velocity; all outlet patches share the configured outlet kinematic pressure. Independent values per inlet/outlet patch, moving-wall velocities, mass-flow inlets, pressure inlets, cyclic/processor/wedge patches and closed-cavity setups are outside this phase.

## Turbulence initialization

For RAS, the service derives inlet and initial internal values from inlet speed `U`, intensity `I` (fraction, e.g. 0.05 for 5%), length scale `L`, and `C_mu=0.09`:

\[
k=\frac{3}{2}(UI)^2,\qquad
\epsilon=C_\mu^{3/4}\frac{k^{3/2}}{L},\qquad
\omega=\frac{\sqrt{k}}{C_\mu^{1/4}L}.
\]

For `kEpsilon`, it writes `0/k`, `0/epsilon`, `0/nut`; for `kOmegaSST`, it writes `0/k`, `0/omega`, `0/nut`. Wall patches are promoted to the OpenFOAM `wall` mesh type and get compatible wall functions (`kqRWallFunction`, `epsilonWallFunction` or `omegaWallFunction`, and `nutkWallFunction`). The RAS dictionary explicitly selects the Newtonian viscosity model.

## Patch mapping and mesh compatibility

Patch names/types are discovered from `constant/polyMesh/boundary` when present, otherwise from `system/blockMeshDict`. The UI uses that exact patch list. Before writing, the service re-reads the mesh patch list and rejects stale, missing, additional or type-changed patch assignments.

The requested role updates the mesh patch type in the OpenFOAM `boundary` file and, when present, in `blockMeshDict`:

| Role | OpenFOAM mesh patch type | U field | p field |
|---|---|---|---|
| Inlet | `patch` | `fixedValue` | `zeroGradient` |
| Outlet | `patch` | `pressureInletOutletVelocity` | `fixedValue` |
| Wall | `wall` | `noSlip` | `zeroGradient` |
| Symmetry | `symmetryPlane` | `symmetry` | `symmetry` |
| Empty | `empty` | `empty` | `empty` |
| Open | `patch` | `zeroGradient` | `zeroGradient` |

Only designate a patch Empty when it is a front/back plane of a genuinely 2D extruded mesh. Existing Empty patches must retain Empty; processor/cyclic/wedge special patches are rejected rather than rewritten.

## Files written or updated

- `constant/physicalProperties`
- `constant/momentumTransport`
- `0/U`, `0/p`
- RAS only: `0/k`, `0/epsilon` or `0/omega`, and `0/nut`
- `system/fvSchemes` (RAS turbulence convection entries)
- `system/fvSolution` (RAS field linear solvers and pressure reference values)
- `constant/polyMesh/boundary` and/or `system/blockMeshDict` (patch mesh types)

Before installing any new file, existing target files are copied into `.cfdworkbench-backups/phase6-<timestamp>/` with their original relative paths. Writes use temporary files followed by rename; on a write failure, files already replaced are restored from backups on a best-effort basis. The service rejects symbolic-link case/target directories and symbolic-link destination files. The backup is intentionally retained after a successful apply.

## Foundation 14 references

The implementation follows the Foundation 14 User Guide examples and terminology:

- Basic file format and named dimension syntax: <https://doc.cfd.direct/openfoam/user-guide-v14/basic-file-format>
- Backward-facing-step example: `0/U`, `0/p`, `physicalProperties`, RAS `kEpsilon`, turbulence initialization and wall functions: <https://doc.cfd.direct/openfoam/user-guide-v14/backwardstep>
- `fvSolution`, SIMPLE/PIMPLE controls and pressure reference: <https://doc.cfd.direct/openfoam/user-guide-v14/fvsolution>
- Turbulence model selection: <https://doc.cfd.direct/openfoam/user-guide-v14/turbulence>

The Phase 6 WSL script `scripts/validate-phase6-physics.sh` uses Foundation 14 `foamDictionary` to parse required dictionaries and the selected RAS fields/schemes. It can optionally run `checkMesh`. These checks must be run on the target Ubuntu/WSL installation; portable C++ tests do not substitute for OpenFOAM's parser.
