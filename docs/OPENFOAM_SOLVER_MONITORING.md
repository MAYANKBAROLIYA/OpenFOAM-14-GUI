# OpenFOAM solver monitoring — Phase 8 foundation / Milestone 7 hardening

## Scope

Phase 8 adds read-only monitoring to CFD Workbench. It does not alter the user's case dictionaries, solver settings, time-step controls, mesh, or OpenFOAM numerical algorithms. `foamRun` remains the solver; the monitoring service observes stdout and standard `postProcessing` text tables.

## Live panels

- **Residuals:** plots each recognized field's final linear-solver residual on a logarithmic y-axis and displays the latest residual and iteration count by field.
- **Mass Balance:** plots the OpenFOAM continuity-error values (`sum local`, `global`, `cumulative`) and optionally reports a relative signed inlet/outlet flux imbalance when sufficient synchronous boundary-flow tables exist.
- **Force Monitoring:** plots available `Cd`, `Cl` and `Cm` histories read from coefficient tables. The selected `Cm` column prefers `CmPitch` where present.
- **Simulation Progress:** displays process state and parsed `Time =` values. A percentage is an estimate based on `controlDict` time bounds, not a convergence metric.

The post-processing scan is performed on the global Qt thread pool. The GUI thread receives only the completed data snapshot, so filesystem enumeration and parsing do not block the event loop. A refresh is requested every two seconds while a solver run is active and once more after process completion.

## Recognized data and interpretation

The incremental stdout parser recognizes standard `Time =`, `Solving for <field>, Initial residual = ..., Final residual = ..., No Iterations ...` and `time step continuity errors : sum local = ..., global = ..., cumulative = ...` records.

The post-processing reader scans text `.dat` tables below `<case>/postProcessing`. It uses the `# Time ...` header and numeric columns. A force table is recognized by `coefficient` in the filename or by both `Cd` and `Cl` columns. Boundary-flow tables are recognized from `massFlowRate`, `volumeFlowRate`, `sum(phi)`, or explicitly named inlet/outlet columns/function objects.

The balance measure is:

\[
\epsilon_\phi = \frac{\left|\sum_i \phi_i\right|}{\sum_i |\phi_i|}
\]

It is reported only when the latest sample for every discovered named inlet/outlet is at a common simulation time and all included quantities have the same declared type. The UI labels volumetric flux as volumetric flux; it does not relabel incompressible `phi` as kg/s or infer mass flow from density unless actual mass-flow columns are present. At least one inlet and one outlet are required. Incompatible units, asynchronous samples, missing data, zero total absolute flux and malformed/non-finite values produce no balance result.

Force coefficients are not synthesized from pressure or velocity fields. Cases must already write compatible `coefficient.dat` data (typically through an OpenFOAM force-coefficient function object). Likewise boundary-flow balance needs named inlet/outlet flow output. Phase 8 does not inject function objects into `controlDict` or `system` dictionaries.

## Resource bounds

- A single incomplete stdout line is capped at 64 KiB; overlong lines are discarded, while following complete lines in the same output chunk are still parsed.
- Residual and continuity histories are capped at 5,000 samples each.
- Post-processing scan: at most 128 `.dat` files, 8 MiB per file, 32 MiB total input, 100,000 numeric rows per file and a bounded directory depth.
- Symlinked post-processing paths are skipped; invalid values and unreadable files are not converted into synthetic zero measurements.

## Known limitations

- The parser targets common OpenFOAM Foundation-style stdout and ASCII `.dat` output, not a complete OpenFOAM log/dictionary grammar.
- Binary, compressed, custom-column and unsupported function-object formats may not be recognized.
- Force coefficient values are only present when the case writes them. Force/moment axes, reference values and coefficient conventions are defined by the OpenFOAM function-object configuration, not modified by this UI.
- The boundary balance is a relative flux consistency indicator, not a standalone conservation proof. It does not validate the mesh, discretization, convergence or physics.
- Progress percentage is time-range progress only. It is not residual convergence or runtime prediction.
- Phase 8 does not render pressure/velocity fields, use VTK, display vectors/streamlines or animate time directories; those belong to later phases.

## Verification

Portable tests create synthetic solver text and `.dat` tables to verify parser behavior, including the seconds suffix, distinct time updates and increments, split output chunks, malformed/non-finite rejection, force-column selection, volume-versus-mass-flow typing, synchronous inlet/outlet balance and missing-data behavior. These are parser/contract tests, not real OpenFOAM simulations. See `docs/MILESTONE_07_VERIFICATION.md` for current cumulative build/test evidence and target-machine acceptance steps; `docs/PHASE_08_VERIFICATION.md` remains the original Phase 8 report.
