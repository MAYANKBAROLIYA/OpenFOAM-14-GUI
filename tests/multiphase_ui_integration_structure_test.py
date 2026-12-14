"""Source-contract checks for VOF/Eulerian GUI routing and results access.

These checks verify that required source integration points exist. They do not
replace a native Qt/VTK build or interactive Windows GUI validation.
"""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(relative: str) -> str:
    path = ROOT / relative
    assert path.is_file(), f"missing source: {relative}"
    return path.read_text(encoding="utf-8")


def require(source: str, fragment: str, context: str) -> None:
    assert fragment in source, f"{context}: missing {fragment!r}"


main = read("src/app/main_window.cpp")
workflow = read("src/backends/openfoam/case_generation_workflow.cpp")
physics = read("src/physics/multiphase_model.cpp")
vof = read("src/backends/openfoam/vof_case_generator.cpp")
eulerian = read("src/backends/openfoam/eulerian_case_generator.cpp")
execution = read("src/backends/openfoam/solver_execution.cpp")
visualization = read("src/backends/openfoam/visualization_case.cpp")
viewport = read("src/ui/results_viewport_vtk.cpp")
playback = read("src/ui/post_processing_widgets.cpp")
post = read("src/backends/openfoam/post_processing.cpp")
setup = read("src/core/project_simulation_setup.cpp")

# Independent physics selection, model persistence, case generation and solver routing.
for fragment in (
    'QStringLiteral("Single-phase incompressible")',
    'QStringLiteral("VOF — Volume of Fluid (two incompressible phases)")',
    'QStringLiteral("Eulerian multiphase (compressible phases, common pressure)")',
    'CaseGenerationWorkflow::prepare(', 'CaseGenerationWorkflow{}.generate(',
    'physics_model', 'multiphase_model_setup',
):
    require(main, fragment, "Three-model project / case workflow")
for fragment in ('ThreeDCaseGenerator{}.generate', 'VofCaseGenerator{}.generate', 'EulerianCaseGenerator{}.generate'):
    require(workflow, fragment, "Common workflow physics serializer dispatch")
require(execution, 'result.solver != "multiphaseEuler"', "Eulerian Foundation 14 solver preflight")
require(eulerian, 'solver          multiphaseEuler;', "Native Eulerian solver module selection")
require(vof, 'solver          incompressibleVoF;', "Native VOF solver module selection")

# Model persistence and exact native phase-interaction properties.
for fragment in ('residualAlpha', 'alphaMax', 'SchillerNaumann', 'constantCoefficient', 'RanzMarshall'):
    require(physics + eulerian, fragment, "Eulerian phase and interaction model")
for fragment in ('constant/phaseProperties', 'constant/momentumTransfer', 'constant/heatTransfer',
                 'constant/physicalProperties.', 'constant/momentumTransport.',
                 '0/alpha.', '0/U.', '0/e.', 'system/fvSchemes', 'system/fvSolution'):
    require(eulerian, fragment, "Eulerian native case contents")

# Multiphase-specific field and force selection now belongs to the common
# backend. MainWindow passes the project snapshot and only displays warnings.
require(main, 'generationRequest.projectSetup = projectSetup',
        "Pass persisted monitoring settings into the unified workflow")
require(main, 'result.postProcessingWarning',
        "Report optional monitor setup failure without failing case generation")
require(workflow, 'monitor.pressure_field = physicsModel == physics::PhysicsModelKind::SinglePhase',
        "Select the correct pressure field per physics model")
require(workflow, 'monitor.force_pressure_field = "p"',
        "Hull force integration uses reconstructed static pressure rather than p_rgh")
require(workflow, 'monitor.fields = {"p", "p_rgh", "U", "alpha."',
        "VOF result monitors retain both static and reduced pressure fields")
require(workflow, 'alphaRhoPhi." + multiphase.phases.front().name',
        "Phase-resolved Eulerian mass flux fallback")
require(workflow, 'configureForceFields(',
        "Generate model-aware forces and forceCoeffs for single-phase, VOF and Eulerian cases")
require(post, 'alphaRhoPhi\\.', "Phase-resolved mass flux monitor validation")
require(setup, 'pressure_field=', "Model-aware pressure field persistence")

# VOF and Eulerian field completeness, scalar rendering, and animation routing.
require(visualization, 'readVofAlphaField', "VOF alpha-field metadata reader")
require(visualization, 'hasVofAlpha', "VOF complete time-frame gating")
for fragment in ('alpha.', 'U.', 'e.', 'T.'):
    require(viewport, f'field.startsWith(QStringLiteral("{fragment}"))', "VTK field discovery")
require(viewport, 'QStringLiteral("scalarField")', "Phase energy/temperature scalar workspace")
require(viewport, 'workspaceMode == QStringLiteral("velocity")', "Phase-resolved velocity selector")
require(playback, 'QStringLiteral("phaseFraction")', "VOF animation phase-fraction workspace")
require(playback, 'QStringLiteral("scalarField")', "Eulerian energy/temperature animation workspace")
require(playback, 'QStringLiteral("velocity")', "Phase velocity animation workspace")

print("Multiphase GUI / monitoring / visualization source contracts: PASS")
print("Note: source-contract checks are not a Qt/VTK compile or Windows interactive GUI test.")
# The physics form must expose the high-impact VOF transport controls and
# persist the Eulerian common-pressure reference used to render 0/p_rgh.
for fragment in (
    'alphaCorrectors', 'alphaSubCycles', 'mulesIterations',
    'mulesTolerance', 'maxAlphaCo', 'eulerianReferencePressure',
    'setup.referencePressure = eulerianReferencePressure->value()',
    'generationRequest.eulerianReferencePressure = eulerianModel.referencePressure',
):
    require(main, fragment, "Multiphase editable parameter form")
for fragment in ('eulerian.referencePressurePa=', 'c.referencePressure = readNumber<double>'):
    require(physics, fragment, "Persistent Eulerian p_rgh pressure")
require(read("src/ui/engineering_model_setup_dialog.cpp"),
        'Initial internal p / p_rgh', "VOF initial p_rgh form label")

# Current typed Physics form covers the coefficients emitted by the VOF and
# Eulerian generators; advanced per-patch/custom dictionary entries remain in
# the native OpenFOAM dictionary editor.
for fragment in (
    'Initial p_rgh [Pa]', 'interfaceCompression', 'vofAlphaSolver',
    'vofAlphaTolerance', 'vofAlphaRelTol', 'vofAlphaSmoother', 'vofAlphaBoundaryConditionTable',
    'formationEnthalpy', 'eulerianEnergySolver', 'eulerianEnergyTolerance',
    'eulerianEnergyRelTol', 'eulerianAlphaSubCycles', 'eulerianFaceMomentum',
    'eulerianPredictMomentum', 'eulerianEnergyCorrectors', 'eulerianDragCorrection', 'eulerianSegregatedDragM',
    'eulerianSegregatedDragN', 'eulerianHeatResidualAlpha', 'eulerianMulesCorrection', 'eulerianMulesCorrRelax',
    'eulerianVDotResidualAlpha', 'eulerianMulesIterations', 'eulerianMulesTolerance',
    'eulerianMulesGlobalBounds', 'eulerianMulesExtremaCoeff',
    'eulerianMulesBoundaryExtremaCoeff', 'eulerianMulesSmoothingCoeff', 'eulerianClip',
    'eulerianAlphaCorrectors', 'alphaApplyPrevCorr', 'mulesGlobalBounds',
    'mulesExtremaCoeff', 'mulesBoundaryExtremaCoeff', 'mulesSmoothingCoeff',
):
    require(main, fragment, "Typed VOF/Eulerian physics controls")
for fragment in (
    'vof.initialPressurePa=', 'vof.interfaceCompressionCoefficient=',
    'eulerian.energySolver=', 'eulerian.alphaSubCycles=', 'eulerian.alphaCorrectors=',
    'eulerian.mulesCorrRelax=', 'eulerian.nEnergyCorrectors=', 'phase." << i << ".formationEnthalpy=',
):
    require(physics, fragment, "Persistent VOF/Eulerian coefficients")
require(vof, 'number(setup.vofInitialPressure)', "VOF editable p_rgh internal value")
require(eulerian, 'number(phase.formationEnthalpy)', "Eulerian editable formation enthalpy")
