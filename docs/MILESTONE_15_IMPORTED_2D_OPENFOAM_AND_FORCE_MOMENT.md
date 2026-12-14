# Milestone 15 — Imported 2D OpenFOAM cases and force/moment reporting

## Scope

This change adds a project-first workflow for imported 2D Gmsh surface meshes and connects that workflow to the Foundation 14 imported-mesh case generator. It also enables Foundation 14 force/moment monitoring on the generated 2D case and parses the resulting force histories in the Results data reader.

## 2D representation used by OpenFOAM

OpenFOAM stores meshes in 3D. A planar 2D problem is represented by a one-cell-thick 3D mesh; the two faces normal to the non-solved direction are assigned to an `empty` patch, commonly named `frontAndBack`. The same `empty` constraint must be present in the boundary conditions of every solved field. This is the normal OpenFOAM 2D treatment, not a 2D-specific solver binary.

The Workbench implementation currently accepts planar XY, first-order Gmsh MSH 2.2/4.1 meshes made of triangles or quadrilaterals. It extrudes each triangle into a prism and each quadrilateral into a hexahedron. Physical curve groups become side boundary patches, physical surface groups become volume regions, and a new `frontAndBack` physical surface group is generated. The user selects the extrusion thickness when generating the OpenFOAM case. The dialog defaults to 1 m as a unit-span convention; choose the actual physical span instead when dimensional total forces are required. Force values scale with this span, while the coefficient reference area must use the same span.

The code rejects higher-order elements, non-XY meshes, missing boundary physical groups, duplicate/ambiguous exterior-edge assignments, non-manifold edges, and non-zero out-of-plane velocity components rather than silently degrading the mesh.

## Intended project workflow

1. Create/open a project and import the 2D Gmsh mesh.
2. Open Physics / `momentumTransport`, `physicalProperties`, cell zones and Boundary Conditions. These editors now use the project-first engineering model; they do not require an OpenFOAM case directory to exist.
3. Save the material, cell-region and boundary-patch definitions into project metadata.
4. Configure numerical/solution and monitor/reference settings in the project.
5. Select Generate OpenFOAM Case. The application creates a one-cell-thick extrusion and writes the Foundation 14 case dictionaries. The OpenFOAM case is generated only at this stage.
6. Run the generated Gmsh-to-OpenFOAM conversion helper, inspect the output of OpenFOAM `checkMesh`, then execute the selected solver.

Mesh conversion and `checkMesh` remain explicit runtime validation steps. Structural tests of the generated dictionaries do not replace those OpenFOAM runtime checks.

## Force, moment and coefficient monitoring

The generated post-processing dictionary uses Foundation 14's built-in `forces` and `forceCoeffs` function objects:

- `forces` integrates pressure and viscous contributions over the selected patches and writes force and moment vectors.
- `forceCoeffs` writes drag, side-force, lift and moment coefficients using the configured reference conditions and directions.

The project monitor setup must specify the actual body patch(es), reference density, reference speed, reference length, reference area, drag direction, lift direction, pitch axis and centre of rotation. For a 2D XY case, the intended out-of-plane moment axis is normally `(0 0 1)`. The reference area for a 2D coefficient calculation should be characteristic length multiplied by the physical extrusion thickness (for example, cylinder diameter times span/thickness); do not use the full 2D computational-domain area. A 1 m extrusion gives forces for a one-metre span; use the actual body span when total physical force is desired. Keep `Aref` consistent with the chosen extrusion thickness.

For incompressible kinematic-pressure cases the dictionary sets `rho rhoInf` and supplies the user reference density. Force/moment results are reported for the patches selected by the project monitor configuration, not automatically inferred from every wall patch.

The Results reader recognizes Foundation 14 `forces.dat` rows with 16 scalar values and porous-force rows with 22 scalar values, preserving pressure, viscous and porous force/moment components as separately selectable columns. Existing compact legacy layouts remain supported. `forceCoeffs` coefficient columns include `Cd`, `Cs`, `Cl`, `CmRoll`, `CmPitch` and `CmYaw` when provided by the file.

## Automated validation completed

- Linux portable core configured with GUI disabled and OCCT disabled.
- Core and all test executables compiled successfully.
- A dedicated 2D extrusion integration test exercises a physical-grouped Gmsh 2.2 square mesh, one-cell extrusion, physical patch/cell-zone mapping, `frontAndBack` empty setup, 0/U and 0/p dictionaries, generated case layout and installed force/force-coefficient objects.
- Post-processing tests exercise standard 16-value Foundation 14 forces rows, 22-value porous rows, legacy compact vectors and coefficient histories.
- Source-structure tests cover the project-first 2D configuration route and 2D case-generation branch.

## Validation still required on a Windows + WSL Foundation 14 installation

This environment did not have the Windows Qt runtime or an OpenFOAM Foundation 14 installation available. Therefore the following are not claimed as completed:

1. Build and launch the updated Windows Qt executable.
2. Confirm selecting `momentumTransport` opens the in-project physics editor rather than the old case-folder picker.
3. Generate a case from the user's actual cylinder mesh.
4. Run the generated conversion helper and inspect `checkMesh` for cell count, patch types, empty-patch consistency, non-orthogonality, skewness and topology.
5. Run the case with the selected Foundation 14 incompressible solver.
6. Confirm `postProcessing/cfdwForces/.../forces.dat` and `postProcessing/cfdwForceCoeffs/.../forceCoeffs.dat` are produced and displayed in the GUI.

A source-level pass or mocked runner test is not equivalent to a real Foundation 14 run.
