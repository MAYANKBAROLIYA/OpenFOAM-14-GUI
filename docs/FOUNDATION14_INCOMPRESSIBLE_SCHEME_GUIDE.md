# OpenFOAM Foundation 14 — Incompressible Finite-Volume Scheme Guide

This note documents the scheme families exposed by CFD Workbench for the `incompressibleFluid` workflow. The list is grouped by equation term and field type; there is no single universal list that is valid for every `fvSchemes` entry.

Primary reference: OpenFOAM Foundation v14 User Guide, §4.5 Numerical schemes:
https://doc.cfd.direct/openfoam/user-guide-v14/fvschemes

## 1. Time derivative — `ddtSchemes`

| Entry | Meaning / use |
|---|---|
| `steadyState` | Removes time derivatives; use with steady SIMPLE. |
| `Euler` | First-order implicit and bounded transient scheme. Robust starting point. |
| `backward` | Second-order implicit; accuracy improves but it can be less bounded. |
| `CrankNicolson 0.9` | Second-order implicit with 0.9 off-centering; common engineering compromise. |
| `CrankNicolson 1` | Pure Crank–Nicolson limit; less numerical damping. |
| `CrankNicolson 0.5` | More Euler-like off-centering. |
| `localEuler` | Local pseudo-time stepping to accelerate a steady solution; not a physical transient integrator. |

The Foundation 14 guide states Euler is the available `d2dt2Schemes` scheme for second time derivatives. `localEuler` must not be mistaken for a physical time-accurate transient scheme.

## 2. Gradient — `gradSchemes`

| Entry | Meaning / use |
|---|---|
| `Gauss linear` | Standard second-order Gauss gradient. |
| `cellLimited Gauss linear 1` | Cell limiter constrains extrapolated face values; useful on poorer meshes. |
| `cellLimited Gauss linear 0.5` | Less aggressive limiting. |
| `leastSquares` | Second-order least-squares gradient. |
| `Gauss cubic` | Higher-order option; the guide notes it mainly in specialised DNS/solid-displacement examples. |

Gradient choices can also be overridden per term, e.g. `grad(U)`, `grad(k)` or `grad(epsilon)`. The global default does not need to be used for every term.

## 3. Momentum convection — `divSchemes`, `div(phi,U)`

These are vector-field schemes for the incompressible momentum equation. They must not be confused with scalar turbulence transport schemes.

| Entry | Meaning / use |
|---|---|
| `Gauss upwind` | First-order, bounded and robust but diffusive. |
| `bounded Gauss upwind` | Adds bounded treatment of the incompressible material derivative; useful for steady convergence. |
| `Gauss linear` | Second-order central interpolation; unbounded and can oscillate. |
| `Gauss linearUpwind grad(U)` | Second-order, upwind-biased; requires `grad(U)`. |
| `Gauss LUST grad(U)` | 75% linear + 25% linearUpwind blend; requires `grad(U)`. |
| `Gauss limitedLinear 1` | Limited linear scheme. |
| `Gauss linearUpwindV grad(U)` | Vector-specific limiter shared across vector components. |
| `Gauss limitedLinearV 1` | Vector-specific limited-linear scheme. |
| `bounded Gauss linearUpwindV grad(U)` | Bounded vector linear-upwind option, suitable for many steady incompressible cases. |
| `bounded Gauss limitedLinearV 1` | Bounded vector limited-linear option. |

`bounded` is a modifier of the Gauss divergence scheme that adds the discrete incompressibility correction to improve boundedness during convergence. It is especially useful for steady-state cases; it is not simply another interpolation order.

## 4. Scalar convection — `divSchemes`, `div(phi,k)`, `div(phi,epsilon)`, `div(phi,omega)`

These apply to transported scalar turbulence fields when a RAS model is active.

| Entry | Meaning / use |
|---|---|
| `Gauss upwind` / `bounded Gauss upwind` | Robust first-order scalar transport. |
| `Gauss limitedLinear 1` / bounded form | Limited scalar transport; a common accuracy/stability compromise. |
| `Gauss vanLeer` | TVD limiter; reduces oscillations while retaining more resolution than upwind. |
| `Gauss vanAlbada` | Smooth TVD limiter. |
| `Gauss linearUpwind limited` | Limited upwind-biased scalar transport. |
| `Gauss LUST grad(field)` | Blended scalar transport where used by the selected model/tutorial. |

Use field-specific `div(phi,k)`, `div(phi,epsilon)` or `div(phi,omega)` entries. Do not place a scalar-only limiter into `div(phi,U)` unless the corresponding vector scheme exists (often denoted by the `V` suffix).

## 5. Laplacian — `laplacianSchemes`

Foundation 14 uses the Gauss form:

`Gauss <interpolationScheme> <snGradScheme>`

Common entries include:

- `Gauss linear corrected`
- `Gauss linear limited corrected 0.33`
- `Gauss linear limited corrected 0.5`
- `Gauss linear orthogonal`
- `Gauss linear uncorrected`

The correction should be selected using mesh non-orthogonality statistics. The guide recommends limited correction when non-orthogonality is high; orthogonal/uncorrected are only suitable for nearly orthogonal meshes.

## 6. Surface-normal gradient — `snGradSchemes`

- `corrected`
- `limited corrected 0.33`
- `limited corrected 0.5`
- `orthogonal`
- `uncorrected`

The 0.33 limiter is more conservative; 0.5 offers more accuracy with less limiting. `orthogonal` and `uncorrected` require very low non-orthogonality.

## 7. Cell-to-face interpolation — `interpolationSchemes`

- `linear` — common default for incompressible cases.
- `cubic` — higher-order alternative seen in specialised cases.

Other interpolation classes may be registered by the installed Foundation build. CFD Workbench leaves the combo editable and includes a local registry inspection command.

## 8. Wall distance — `wallDist`

For turbulence models that require wall distance, CFD Workbench exposes `meshWave`, `Poisson` and `advectionDiffusion`. The installed Foundation 14 runtime remains authoritative for whether a selected method is available in the local build.

## 9. Recommended starting profiles

The profiles only populate individual editable entries; they are not automatic guarantees of convergence or accuracy.

### Robust — bounded first order

- transient `Euler`; steady `steadyState`
- `gradSchemes/default Gauss linear`
- `div(phi,U) bounded Gauss upwind`
- RAS scalar convection `bounded Gauss upwind`
- `laplacianSchemes/default Gauss linear limited corrected 0.5`
- `interpolationSchemes/default linear`
- `snGradSchemes/default limited corrected 0.5`

Use for initial debugging, difficult meshes or strong gradients. Expect additional numerical diffusion.

### Balanced — second order

- transient `Euler`; steady `steadyState`
- `gradSchemes/default leastSquares`
- `div(phi,U) bounded Gauss linearUpwindV grad(U)`
- RAS scalar convection `bounded Gauss limitedLinear 1`
- `laplacianSchemes/default Gauss linear limited corrected 0.33`
- `interpolationSchemes/default linear`
- `snGradSchemes/default limited corrected 0.33`

This is the recommended first higher-resolution profile for incompressible engineering runs, subject to mesh-quality checks.

### High resolution

- transient `backward`; steady `steadyState`
- `gradSchemes/default leastSquares`
- `div(phi,U) Gauss LUST grad(U)`
- RAS scalar convection `Gauss vanLeer`
- `laplacianSchemes/default Gauss linear corrected`
- `interpolationSchemes/default linear`
- `snGradSchemes/default corrected`

Use only after mesh quality and time-step sensitivity are checked. Higher order can expose mesh defects and may need relaxation or time-step reduction.

## 10. Runtime discovery

Foundation 14 deliberately allows a broad selection of schemes; the exact runtime classes and tutorial usage in the installed build are authoritative. In the WSL OpenFOAM environment, compare tutorial entries for the equation term being solved:

```bash
foamSearch "$FOAM_TUTORIALS" fvSchemes ddtSchemes/default
foamSearch "$FOAM_TUTORIALS" fvSchemes gradSchemes/default
foamSearch "$FOAM_TUTORIALS" fvSchemes 'divSchemes/div(phi,U)'
foamSearch "$FOAM_TUTORIALS" fvSchemes 'divSchemes/div(phi,k)'
foamSearch "$FOAM_TUTORIALS" fvSchemes laplacianSchemes/default
foamSearch "$FOAM_TUTORIALS" fvSchemes snGradSchemes/default
```

The Workbench's `Inspect Foundation 14 Numerical Scheme Registry` action runs `foamToC -solver incompressibleFluid -all`. This lists locally compiled runtime-selection types; it is complementary to `foamSearch`, which shows the actual term-specific expressions used in tutorials.

## 11. Not finite-volume schemes

The following are separate `fvSolution` or algorithm settings and must not be
mixed into the `fvSchemes` catalogue:

- linear matrix solvers (e.g. `smoothSolver`, `PBiCGStab`, `GAMG`)
- preconditioners and smoothers
- tolerance and relative tolerance
- SIMPLE/PIMPLE corrector counts
- under-relaxation factors
- pressure reference cell and value

The M13 Solution Controls editor currently exposes SIMPLE/PIMPLE corrector
counts, momentum predictor (PIMPLE), non-orthogonal correctors and pressure
reference cell/value. Other `fvSolution` solver, smoother, tolerance and
relaxation entries are preserved when this editor saves, but are not yet
individually editable in its GUI.
