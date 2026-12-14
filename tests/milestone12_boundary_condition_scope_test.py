#!/usr/bin/env python3
"""Source-level contract for Foundation 14 U/p boundary-condition support."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"Milestone 12 boundary-condition check failed: {message}")


setup_dialog = read("src/ui/engineering_model_setup_dialog.cpp")
setup_service = read("src/physics/engineering_model_setup.cpp")
case_generator = read("src/backends/openfoam/three_d_case_generator.cpp")
physics_dialog = read("src/ui/physics_setup_dialog.cpp")
physics_writer = read("src/backends/openfoam/physics_configuration.cpp")
cavity_generator = read("src/backends/openfoam/lid_driven_cavity_case_generator.cpp")

for token in ("Mesh patch", "U condition", "p condition", "meshPatchType", "velocityCondition", "pressureCondition"):
    require(token in setup_dialog, f"the imported-mesh dialog exposes independent {token} controls")

for token in (
    'QStringLiteral("fixedValue")', 'QStringLiteral("noSlip")',
    'QStringLiteral("movingWallVelocity")', 'QStringLiteral("slip")',
    'QStringLiteral("fixedGradient")', 'QStringLiteral("zeroGradient")',
    'QStringLiteral("inletOutlet")', 'QStringLiteral("pressureInletOutletVelocity")',
    'QStringLiteral("freestream")', 'QStringLiteral("symmetry")',
    'QStringLiteral("wedge")', 'QStringLiteral("empty (2D only)")',
):
    require(token in setup_dialog, f"the U dropdown includes {token}")

for token in (
    'QStringLiteral("fixedValue")', 'QStringLiteral("zeroGradient")',
    'QStringLiteral("fixedFluxPressure")', 'QStringLiteral("totalPressure")',
    'QStringLiteral("prghPressure (p_rgh only)")',
    'QStringLiteral("prghTotalPressure (p_rgh only)")',
    'QStringLiteral("inletOutlet")', 'QStringLiteral("calculated")',
    'QStringLiteral("symmetry")', 'QStringLiteral("wedge")',
    'QStringLiteral("empty (2D only)")',
):
    require(token in setup_dialog, f"the p dropdown documents {token}")

for token in (
    'condition == "fixedValue"', 'condition == "movingWallVelocity"',
    'condition == "noSlip"', 'condition == "slip"',
    'condition == "fixedGradient"', 'condition == "zeroGradient"',
    'condition == "inletOutlet"', 'condition == "pressureInletOutletVelocity"',
    'condition == "freestream"', 'condition == "freestreamVelocity"',
    'condition == "symmetry"', 'condition == "wedge"',
):
    require(token in case_generator, f"the generated U field writer handles {token}")

for token in (
    'condition == "fixedValue"', 'condition == "fixedFluxPressure"',
    'condition == "totalPressure"', 'condition == "inletOutlet"',
    'condition == "calculated"', 'condition == "symmetry"',
    'condition == "wedge"', 'condition == "prghPressure"',
):
    require(token in case_generator, f"the generated p field writer handles or rejects {token} explicitly")

require('"freestream"' in setup_service and 'freestreamValue uniform ' in case_generator,
        "generic freestream has a Foundation field dictionary writer")
require('p0              uniform ' in case_generator,
        "totalPressure writes its required p0 entry")
require('value           uniform ' in case_generator,
        "value-based conditions write their value entries")
require('prghPressure and prghTotalPressure apply to the buoyant p_rgh field' in setup_service,
        "p_rgh-only conditions are rejected for incompressibleFluid's kinematic p field")
require('The empty field condition is only valid as a matched U/p pair on the generated frontAndBack empty patch of an extruded 2D case.' in setup_service,
        "empty is restricted to the matched frontAndBack U/p pair of an extruded 2D case")
require('allowExtruded2DEmptyPatch' in setup_service and 'source.topological_dimension == 2' in setup_service,
        "the model validator distinguishes planar project intent from its generated 3D OpenFOAM extrusion")
require('A wedge mesh requires a matching pair' in setup_service,
        "wedge conditions require paired wedge patches")
require('movingWallVelocity derives wall velocity from mesh motion' in setup_dialog,
        "movingWallVelocity semantics are distinguished from a stationary-grid moving lid")
require('select fixedValue and enter the lid velocity' in setup_dialog,
        "the UI guides stationary-mesh lid-driven cavity users to fixedValue")

require('QStringLiteral("freestream")' in physics_dialog,
        "the existing case-based Physics Setup also offers generic freestream")
require('condition == "freestreamVelocity" || condition == "freestream"' in physics_writer,
        "the existing case-based Physics Setup writes freestream consistently")
require('frontAndBack' in cavity_generator and 'type            empty;' in cavity_generator,
        "the generated 2D cavity retains true empty front/back patches")

# Preserve the already-fixed M5 conversion readback while changing only BC handling.
poly_readback = 'foamDictionary -entry "$patch_type_entry" -value constant/polyMesh/boundary'
physical_readback = 'foamDictionary -entry "$patch_physical_type_entry" -value constant/polyMesh/boundary'
require(poly_readback in case_generator and physical_readback in case_generator,
        "the existing M5 converter keeps both -value readbacks")

print("Milestone 12 boundary-condition source checks passed")
