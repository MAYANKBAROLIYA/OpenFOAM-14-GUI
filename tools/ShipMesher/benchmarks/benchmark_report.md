# ShipMesher v0.1 — local validation and benchmark

## Geometry checks on the supplied STEP file

- STEP import succeeded with CadQuery/OpenCascade.
- The imported assembly contains two coincident solids. The generator uses `solid_index = 0`; it does not merge or heal the duplicate.
- Six planar outer-box faces are excluded; four internal faces are exported as the hull surface.
- Measured hull bounds after conversion to metres: `X=[0, 40]`, `Y=[0, 4.9993]`, `Z=[0, 8]`.
- The exported STL is readable, finite, consistently wound, and contains 944 triangles in this environment.
- Four open boundary edges are present and lie on `Y=0`; this is retained as the half-domain symmetry cut and `Y-min` is written as `symmetryPlane`.
- The requested background domain is `X=[-80,75]`, `Y=[0,35]`, `Z=[-35,25]`, split at `Z=4`.

## ITTC-style domain-clearance diagnostic

The report normalizes distances from the hull bounding box to the far-field boundaries by hull length `L=40 m`. For this exact configuration:

| Boundary | Clearance | Clearance / L |
|---|---:|---:|
| Inlet / upstream | 35.000 m | 0.875 L |
| Outlet / downstream | 80.000 m | 2.000 L |
| Y-max side | 30.001 m | 0.750 L |
| Bottom | 35.000 m | 0.875 L |
| Top | 17.000 m | 0.425 L |

The script flags clearances below `1 L` as advisory only. The ITTC Practical Guidelines describe around one ship length as a typical far-field placement and note that additional distance may be needed, especially for free-surface cases. This is not an ITTC pass/fail certification; perform a domain-size sensitivity check.

## Generated background mesh sizing

| Preset | Nominal background spacing | blockMesh counts `(Nx, Ny, Nz-water, Nz-air)` | Estimated background cells |
|---|---:|---:|---:|
| Coarse | 2.50 m | (62, 14, 16, 9) | 21,700 |
| Medium | 1.50 m | (104, 24, 26, 14) | 99,840 |
| Fine | 1.00 m | (155, 35, 39, 21) | 325,500 |

These are initial structured background cell counts only; they exclude `snappyHexMesh` surface/region refinements and prism layers.

## Controller performance benchmark

Each preset was generated three times. Timings include STEP import, hull-face selection, STL export, dictionary generation and report diagnostics. They exclude `blockMesh` and `snappyHexMesh` execution.

| Preset | Median controller generation time |
|---|---:|
| Coarse | 0.0586 s |
| Medium | 0.0585 s |
| Fine | 0.0583 s |

Timing differences are dominated by CAD/STL processing and runtime noise; they do not indicate that a fine CFD mesh is cheaper. The base cell count is not the final snappy mesh cell count.

## Automated tests

`pytest -q`: **9 passed**. Tests cover configuration validation, coarse/medium/fine cell estimates, STEP extraction, STL bounds/topology checks, blockMesh/snappy dictionary structure, inside-point placement, optional layer thickness conversion for Foundation v14, domain-clearance reporting and JSON config snapshots.

## Not verified in this container

The OpenFOAM Foundation 14 executables `blockMesh`, `surfaceCheck`, `snappyHexMesh` and `checkMesh` are not installed here. No OpenFOAM runtime mesh or mesh-quality result is claimed. Those steps must be run on the target Foundation 14 installation. In particular, validate `snappyHexMesh` with the deliberately open half-hull surface along the symmetry cut.
