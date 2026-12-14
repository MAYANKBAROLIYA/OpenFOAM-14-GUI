# CFD Workbench project format — version 1

Each project is a directory containing `project.cfdw` and a fixed set of standard subdirectories. The `.cfdw` file is UTF-8 text using a simple `key=value` format. It is intentionally small and versioned so it can be inspected with a text editor and migrated in a later release.

## Standard directory layout

```text
<ProjectName>/
├── project.cfdw
├── project.autosave.cfdw       # created only when modified metadata is autosaved
├── geometry/
├── mesh/
├── case/
├── results/
├── logs/
└── autosave/
```

The `autosave/` directory is reserved for future simulation checkpoint data. The current metadata recovery snapshot is kept at the project root as `project.autosave.cfdw`, making its existence easy to detect independently from simulation output.

## Version 1 keys

```ini
format_version=1
project_id=<32 hexadecimal characters>
name=<escaped UTF-8 project name>
description=<escaped UTF-8 description>
created_utc=<UTC timestamp>
modified_utc=<UTC timestamp>
geometry_asset=<optional project-relative geometry file>
geometry_kind=<optional cad or gmsh-script>
mesh_asset=<optional project-relative mesh file or polyMesh directory>
mesh_kind=<optional gmsh22, gmsh41 or openfoam-polyMesh>
physics_case=<optional project-relative OpenFOAM case directory>
active_case=<optional project-relative active OpenFOAM case directory>
physics_summary=<optional human-readable physics summary>
engineering_model=<optional escaped, versioned 3D engineering-model configuration>
geometry_dir=geometry
mesh_dir=mesh
case_dir=case
results_dir=results
logs_dir=logs
autosave_dir=autosave
```

The serializer escapes backslash as `\\`, line feed as `\n`, and carriage return as `\r`. Values are split at the first equals sign, so equals signs in the description are preserved. Unknown keys are ignored for additive compatibility within the same format version. The workspace-reference keys and `engineering_model` are optional additions to version 1: older v1 projects without them continue to open with an empty workspace state. The `engineering_model` value is a versioned serialized object containing the selected 3D Gmsh mesh signature, fluid material/physical properties, turbulence selection and inputs, initial/reference values, per-volume-region assignments and per-patch boundary conditions. It is escaped as one project metadata value by the existing serializer. Duplicate keys, missing required keys, invalid escapes, invalid folder definitions, unsafe workspace references and unsupported format versions are rejected.

Workspace references use portable generic '/' separators and must remain relative to the project root. Parent components, dot components, Windows backslashes, drive/alternate-stream syntax and absolute paths are rejected. The asset resolver canonicalizes references before opening them and checks that the resolved path remains inside the project. Imported CAD/Gmsh source files and mesh/polyMesh inputs are copied into the project's `geometry/` or `mesh/` directory; duplicate filenames receive a numbered suffix rather than silently overwriting an earlier asset. Directory assets containing symbolic links are rejected.

Directory definitions are intentionally fixed and relative to the project root. The reader does not accept absolute paths or user-supplied `..` path components for these standard directories.

## Save and recovery semantics

- A normal save writes `project.cfdw.tmp`, flushes it, and replaces `project.cfdw` using a platform-appropriate rename operation. On Windows, `MoveFileExW` is used with replace-existing and write-through flags.
- A metadata autosave writes `project.autosave.cfdw.tmp` and atomically replaces `project.autosave.cfdw`. It never overwrites the last normal save.
- A recovery snapshot is offered only when it parses successfully and its `project_id` matches the project being opened.
- Recover commits the recovered metadata into `project.cfdw` and then removes the recovery snapshot.
- Discard removes the snapshot. Later leaves it available for a future open.
- If standard project subdirectories are missing, open recreates them and returns warnings. A missing or malformed project configuration file is an error.

## Scope boundary

Version 1 persists project identity, description, standard layout, geometry/mesh/case references and the Milestone 4 3D engineering-model configuration described above. It does not yet persist full solver numerical settings, generated-case dictionaries, solution fields, monitoring plot caches or animation state. No placeholder configuration is written for features that do not yet exist. The format version remains `1` because all added keys are optional and older v1 files remain readable.
