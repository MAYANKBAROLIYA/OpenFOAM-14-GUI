#include "backends/openfoam/case_generator.h"

#include <iostream>

int main(int argc, char* argv[])
{
    if (argc != 2) {
        std::cerr << "Usage: cfdworkbench_reference_case <output-case-directory>\n";
        return 2;
    }

    cfdworkbench::openfoam::OpenFoamCaseConfiguration configuration;
    configuration.caseName = "PoiseuilleChannel";
    configuration.targetDirectory = argv[1];
    configuration.mesh.length = 2.0;
    configuration.mesh.height = 0.02;
    configuration.mesh.thickness = 0.001;
    configuration.mesh.cellsX = 400;
    configuration.mesh.cellsY = 40;
    configuration.kinematicViscosity = 1.0e-5;
    configuration.boundaryMode = cfdworkbench::openfoam::ChannelBoundaryMode::PressureDriven;
    configuration.inletKinematicPressure = 0.06;
    configuration.timeMode = cfdworkbench::openfoam::CaseTimeMode::Steady;
    configuration.endTime = 2000.0;
    configuration.deltaT = 1.0;
    configuration.writeInterval = 100;

    try {
        const auto result = cfdworkbench::openfoam::OpenFoamCaseGenerator{}.generate(configuration);
        std::cout << "Generated OpenFOAM Foundation 14 Poiseuille reference case at: "
                  << result.caseDirectory.string() << "\n"
                  << "Dictionary/field files: " << result.filesWritten.size() - 1 << "\n"
                  << "Analytical mean velocity: "
                  << cfdworkbench::openfoam::OpenFoamCaseGenerator::poiseuilleMeanVelocity(
                         0.06, 0.02, 1.0e-5, 2.0) << " m/s\n"
                  << "Analytical peak velocity: "
                  << cfdworkbench::openfoam::OpenFoamCaseGenerator::poiseuilleMaximumVelocity(
                         0.06, 0.02, 1.0e-5, 2.0) << " m/s\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Case generation failed: " << error.what() << '\n';
        return 1;
    }
}
