# Milestone 3 — 3D Meshing Workflow Guide

## Purpose

Milestone 3 adds the first integrated 3D volume-meshing path to CFD Workbench. It retains the CAD BREP and CFD mesh as separate project objects. Gmsh creates the computational mesh; the Workbench validates and displays it; Foundation 14 `gmshToFoam` and `checkMesh` remain the solver-backend conversion and authoritative mesh-check operations.

## GUI workflow

1. Create or open a `.cfdw` project.
2. Import a closed STEP, STP, IGES, IGS or BREP solid in the Geometry workflow. STL is supported through the dedicated faceted-surface reconstruction script.
3. Select **Geometry → Generate Gmsh Mesh**.
4. Select an existing `gmsh`/`gmsh.exe` executable if it is not on `PATH`.
5. Set minimum/maximum characteristic size, global size factor, curvature sizing, 3D algorithm, element order and optional axis-aligned inlet/outlet classification.
6. Choose an output `.msh` file. Gmsh writes to a temporary path. The Workbench parses and screens the temporary MSH 4.1 ASCII result before replacing the requested output; a rejected result does not replace the prior mesh.
7. Inspect the displayed 3D mesh, cell-family counts, boundary patch names, bounds and local screening warnings.
8. Convert through the existing **Mesh → Convert Gmsh → OpenFOAM** action, then explicitly run **Mesh → Run OpenFOAM checkMesh** in the target Foundation 14 case before solving.

The supplied `examples/meshing/rectangular_duct.geo` is a simple, axis-aligned reference duct with `fluid`, `inlet`, `outlet` and `walls` physical groups.

## Current generated controls

- Gmsh output is pinned to ASCII MSH 4.1.
- 3D algorithms exposed: Delaunay (1), Frontal (4), HXT (10).
- Linear and quadratic element order.
- Optional characteristic-length minimum/maximum, global length scale and curvature-based sizing.
- Optional optimization pass.
- Optional inlet/outlet assignment from the minimum and maximum bounding-box planes of an X, Y or Z axis.

Gmsh's `ShapeFromFile` imports BREP/STEP/IGES through its OpenCASCADE kernel and returns tags for the highest-dimensional imported entities. The generated CAD script checks that a volume exists before creating a fluid physical group. See the [Gmsh reference manual](https://gmsh.info/doc/texinfo/gmsh.html#Other-general-commands) and [t20 import tutorial](https://gmsh.info/doc/texinfo/gmsh.html#t20).

## Physical-group requirements

A solver-oriented 3D mesh must have a named physical group for the fluid volume and named physical surface groups covering **every exterior face**. The Workbench refuses to accept a generated 3D MSH mesh with no physical volume group, volume cells outside a physical volume, no physical boundary groups, unmatched/unnamed exterior faces, multi-patch exterior faces, non-manifold faces or zero/near-zero screened cell volumes. The parser retains multiple physical-group memberships for inspection, but generated solver-ready meshes reject overlapping physical surface groups because OpenFOAM requires exactly one boundary patch per exterior face.

The automatic X/Y/Z classification is intended for simple axis-aligned ducts. For rotated, curved, branched or multi-inlet geometries, create/edit a `.geo` script and define physical surfaces explicitly. Do not rely on bounding-box end detection for general CAD.

## STL restrictions

The generated STL route uses Gmsh surface classification and parametrization (`ClassifySurfaces`, `CreateGeometry`) before creating a volume from the surface loop, following the structure of Gmsh tutorial t13. The STL must be a closed, consistently oriented, suitable single-shell surface. Open, self-intersecting, disconnected or poor-quality STL geometry may fail; repair it or use a properly sewed STEP/IGES/BREP solid. Axis-based inlet/outlet classification is not generated for STL; use a prepared `.geo` script with explicit physical groups.

Reference: [Gmsh tutorial t13 — remeshing an STL without an underlying CAD model](https://gmsh.info/doc/texinfo/gmsh.html#t13).

## Current limitations — do not overstate acceptance

- The GUI settings dialog does not yet expose a 3D inflation/boundary-layer workflow. Supply a validated custom Gmsh `.geo` script or implement a dedicated extrusion/hex-prism workflow in a later increment.
- Local quality checks are preliminary: cell-family classification, corner-node volume screening, face area/degeneracy, connectivity, non-manifold incidence and physical-boundary coverage. They do **not** calculate full skewness, non-orthogonality, aspect ratio, warpage, concavity or signed high-order Jacobian metrics. Foundation 14 `checkMesh` is mandatory before solving.
- High-order surface matching uses corner topology to associate boundary groups. The display/topology reconstruction uses linear corner faces; it does not render curved high-order face geometry accurately.
- Native Gmsh executable invocation, actual generated `.msh` output, `gmshToFoam`, Foundation 14 `checkMesh`, and native Windows Qt/MSVC runtime must be acceptance-tested on the user's Windows/WSL installation. Portable parser/unit tests are not substitutes for those checks.
- The parser accepts ASCII Gmsh 2.2 and 4.x (including MSH 4.1); binary MSH is deliberately rejected. Linear and supported quadratic tetrahedron/hexahedron/prism/pyramid families are screened using corner-node topology. High-order curved geometry is not reconstructed as curved viewport faces.

## Suggested first acceptance test

Use the supplied rectangular duct (`L=2.0 m`, `H=0.20 m`, `W=0.20 m`) with the global axis set to X. Generate a first-order volume mesh with a modest characteristic size. Confirm `fluid`, `inlet`, `outlet`, `walls` groups, import the mesh into the Workbench, convert it with Foundation 14 `gmshToFoam`, run `checkMesh`, and compare the OpenFOAM patch names with the generated physical groups. Save/reopen the project and confirm both CAD and mesh objects are restored.
