> Scope note: this document describes the original Phase 5 mesh-import scope. The later independent CAD geometry workflow is documented in `docs/CAD_GEOMETRY_PREVIEW.md`; CAD import/display uses OpenCASCADE and remains separate from this mesh-import service.

# Geometry and mesh integration conventions

## Mesh import service

The Qt-independent public API lives in `src/mesh/mesh_io.h`:

```cpp
cfdworkbench::mesh::MeshLoadResult gmsh =
    cfdworkbench::mesh::readGmsh("mesh.msh");

cfdworkbench::mesh::MeshLoadResult polyMesh =
    cfdworkbench::mesh::readOpenFoamPolyMesh("case/constant/polyMesh");
```

Each result contains `MeshData`, a `MeshStatistics` snapshot and human-readable warnings. `MeshData` stores point coordinates, Gmsh elements or OpenFOAM polyMesh faces, boundary patch names/types and cell count. The import service has no Qt dependency, so parser tests run on portable build hosts.

### Gmsh support

- Accepted: ASCII MSH 2.2 and ASCII MSH 4.x. The test matrix includes 2.2 2D, 2.2 tetrahedral 3D and 4.1 block-based meshes.
- Common elements: line, triangle, quadrilateral, tetrahedron, hexahedron, prism, pyramid and selected second-order variants.
- Physical names and tags are retained for elements in the boundary dimension (`topological_dimension - 1`). In MSH 4.x, the physical tag is obtained from the owning entity.
- For second-order element families, connectivity is reduced to corner nodes for display. Curved/high-order geometry is not reconstructed.
- Binary MSH and unsupported type codes fail with an explicit error. Re-export through Gmsh as ASCII MSH 4 before importing.

### OpenFOAM support

Select the `constant/polyMesh` directory. The reader requires these uncompressed ASCII files:

- `points`: coordinates;
- `faces`: polygon point-index lists;
- `owner`: owner cell for every face;
- `neighbour`: neighbour labels for internal faces;
- `boundary`: patch name, type, `startFace` and `nFaces`.

Patch face ranges are applied to the face list. A boundary range outside the face array, one overlapping the internal-face range, or overlapping another patch is rejected. Owner/neighbour counts are checked against the face array. Binary and compressed (`*.gz`) mesh files are not supported by this reader.

## Gmsh-to-OpenFOAM conversion

The application does not implement a second mesh converter. It calls the OpenFOAM Foundation 14 `gmshToFoam` utility in WSL2 using the existing `WslProcessRunner`. The Windows-side file and case directory are mapped to Linux paths by the Phase 3 `windowsPathToWsl` helper. `gmshToFoam` writes into the case selected by the user; the case must already contain a `system/` directory.

The manual equivalent from Ubuntu WSL2 is:

```bash
source /opt/openfoam14/etc/bashrc
cd /path/to/OpenFOAMCase
gmshToFoam /path/to/mesh.msh
checkMesh
```

Or from the repository root in WSL:

```bash
bash scripts/validate-gmsh-to-openfoam.sh \
  /path/to/OpenFOAMCase /path/to/mesh.msh
```

The Windows orchestrator accepts a real case and mesh:

```powershell
.\scripts\verify-phase5.ps1 `
  -QtRoot "C:\Qt\6.12.0\msvc2022_64" `
  -ValidateGmshConversion `
  -GmshMeshPath "C:\mesh\ship.msh" `
  -CaseDirectory "C:\CFDWorkbenchProjects\case\OpenFOAM14"
```

The script verifies that the case has `system/`, converts both Windows paths with `wslpath`, sources `/opt/openfoam14/etc/bashrc`, executes `gmshToFoam`, then `checkMesh`. A non-zero command exit code fails the script. Read the complete utility output; this is not automatic proof that boundary-field dictionaries or solver settings are compatible.

## Local statistics and quality screening

`analyse()` derives:

- point, element, cell, face, internal-face, boundary-face, edge and boundary patch counts;
- min/max coordinate bounds;
- minimum/maximum unique edge length;
- invalid point connectivity references;
- zero/near-zero polygon area relative to the maximum local edge length.

These checks are intentionally modest and backend independent. They do **not** calculate cell volume, non-orthogonality, skewness, aspect ratio, concavity, face warpage, topology closure or solver-specific mesh constraints. OpenFOAM `checkMesh` is required before solving.

## Viewport behaviour

`ViewportPlaceholder` retains its empty-state display until a mesh is imported. It then builds a unique edge set from OpenFOAM faces or the visible Gmsh surface elements, applies a fit-to-window isometric projection, and draws the wireframe with `QPainter`. Gmsh patches are coloured using physical groups; OpenFOAM faces use boundary patch indices. Selecting a boundary patch in the Simulation Tree highlights those edges.

This is deliberately not VTK integration. Field contours, vectors, camera controls, mouse picking, clipping and full CAD BREP rendering remain outside Phase 5.
