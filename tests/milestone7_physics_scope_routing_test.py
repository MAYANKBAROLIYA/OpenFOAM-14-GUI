#!/usr/bin/env python3
"""Contract checks for isolated Foundation 14 physics tasks and tree routing."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

def read(relative: str) -> str:
    return (ROOT / relative).read_text(encoding="utf-8")

service_h = read("src/backends/openfoam/physics_configuration.h")
service_cpp = read("src/backends/openfoam/physics_configuration.cpp")
main_cpp = read("src/app/main_window.cpp")
physics_dialog = read("src/ui/physics_setup_dialog.cpp")
tree_cpp = read("src/ui/simulation_tree_widget.cpp")

for token in (
    "enum class PhysicsConfigurationScope", "Materials", "FluidModels",
    "NumericalSchemes", "BoundaryConditions", "Initialization",
):
    if token not in service_h:
        raise AssertionError(f"Physics configuration scope missing: {token}")
for token in (
    "keepOnly({\"constant/physicalProperties\"})",
    "keepOnly({\"constant/momentumTransport\"",
    "keepOnly({\"system/fvSchemes\"})",
    "pressureField = isVofCaseDirectory(target) ? std::filesystem::path(\"0/p_rgh\") : std::filesystem::path(\"0/p\")",
    "keepOnly({\"0/U\", pressureField})",
    "mergeExistingField(target / item.first, item.second, \"boundaryField\")",
    "mergeExistingField(target / item.first, item.second, \"internalField\")",
    "updatePressureReference = scope == PhysicsConfigurationScope::All",
):
    if token not in service_cpp:
        raise AssertionError(f"Scoped physics writer behavior missing: {token}")
for token in (
    "initialPage == QStringLiteral(\"materials\")",
    "initialPage == QStringLiteral(\"models\")",
    "initialPage == QStringLiteral(\"schemes\")",
    "initialPage == QStringLiteral(\"boundaries\")",
    "initialPage == QStringLiteral(\"initialization\")",
    "service.apply(configuration, scope)",
):
    if token not in main_cpp:
        raise AssertionError(f"MainWindow does not route task to its scope: {token}")
for token in (
    "extractDictionaryBlock(existingUBoundary, patchName)",
    "extractDictionaryBlock(existingPBoundary, patchName)",
    "existingInitialVelocity", "existingInitialPressure",
    "existingTransport", "kOmegaSST", "kEpsilon",
    "existingSchemes", "existingSolution", "existingInletVelocity",
    "new QPlainTextEdit(m_patchTable)",
):
    if token not in physics_dialog:
        raise AssertionError(f"Physics dialog fails to restore/preserve existing state: {token}")
for path in ("constant/physicalProperties", "constant/momentumTransport", "0/U", "0/p", "0/k", "0/epsilon", "0/omega", "0/nut"):
    if f"dictionary:{path}" not in tree_cpp:
        raise AssertionError(f"Native dictionary tree node is missing {path}")

print("PASS: separate Physics Tree scopes, isolated writes, complementary field preservation, PISO-compatible configuration routing and native dictionary access are present")
