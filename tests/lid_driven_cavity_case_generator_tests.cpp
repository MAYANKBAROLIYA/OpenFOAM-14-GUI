#include "backends/openfoam/lid_driven_cavity_case_generator.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {
int checks = 0;
int failures = 0;

void check(bool condition, const std::string& description)
{
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

std::string read(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

} // namespace

int main()
{
    using namespace cfdworkbench::openfoam;
    const auto root = std::filesystem::temp_directory_path() / "cfdworkbench_lid_driven_cavity_generator_tests";
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);

    try {
        LidDrivenCavityConfiguration c;
        c.targetDirectory = root / "case";
        auto errors = LidDrivenCavityCaseGenerator::validateConfiguration(c);
        check(errors.empty(), "default Re=100 cavity configuration is valid");

        const auto generated = LidDrivenCavityCaseGenerator{}.generate(c);
        check(generated.filesWritten.size() == 10, "writes nine case dictionaries and the ownership marker");
        check(std::abs(generated.reynoldsNumber - 100.0) < 1e-12, "computes Re=100 from U*L/nu");
        check(LidDrivenCavityCaseGenerator::validateGeneratedCase(c.targetDirectory).empty(),
              "generated cavity passes structural validation");

        const auto block = read(c.targetDirectory / "system/blockMeshDict");
        check(block.find("hex (0 1 2 3 4 5 6 7) (128 128 1)") != std::string::npos,
              "generates structured 128x128x1 mesh");
        check(block.find("topWall\n    {\n        type wall;") != std::string::npos,
              "top wall remains a physical wall patch");
        check(block.find("frontAndBack\n    {\n        type empty;") != std::string::npos,
              "front/back are true 2D empty patches");

        const auto velocity = read(c.targetDirectory / "0/U");
        check(velocity.find("version     2.0;") != std::string::npos
              && velocity.find("dimensions      [0 1 -1 0 0 0 0];") != std::string::npos,
              "writes a standard FoamFile header and dimensional vector-field units");
        check(velocity.find("topWall\n    {\n        type            fixedValue;\n        value           uniform (1 0 0);") != std::string::npos,
              "moving lid receives prescribed tangential velocity");
        check(velocity.find("bottomWall\n    {\n        type            noSlip;") != std::string::npos
              && velocity.find("leftWall\n    {\n        type            noSlip;") != std::string::npos
              && velocity.find("rightWall\n    {\n        type            noSlip;") != std::string::npos,
              "stationary walls receive no-slip velocity BCs");

        const auto pressure = read(c.targetDirectory / "0/p");
        check(pressure.find("dimensions      [0 2 -2 0 0 0 0];") != std::string::npos,
              "writes the kinematic-pressure dimensions expected by incompressibleFluid");
        check(pressure.find("topWall\n    {\n        type            zeroGradient;") != std::string::npos,
              "pressure uses zeroGradient on moving wall");
        check(pressure.find("frontAndBack\n    {\n        type            empty;") != std::string::npos,
              "pressure uses empty on front/back");
        const auto solution = read(c.targetDirectory / "system/fvSolution");
        check(solution.find("SIMPLE") != std::string::npos && solution.find("pRefCell") != std::string::npos,
              "writes SIMPLE and pressure reference settings for closed cavity");
        const auto sampling = read(c.targetDirectory / "system/cfdworkbenchPostProcessingDict");
        check(sampling.find("nPoints 129;") != std::string::npos,
              "writes centreline sampling with N+1 samples for default mesh");
        check(sampling.find("functions\n{") == std::string::npos
              && sampling.find("type readFields;") == std::string::npos
              && sampling.find("type sets;") != std::string::npos,
              "foamPostProcess dictionary stores supported function objects directly at root level without readFields");

        auto invalid = c;
        invalid.kinematicViscosity = 0.0;
        check(!LidDrivenCavityCaseGenerator::validateConfiguration(invalid).empty(),
              "rejects non-positive viscosity");
        invalid = c;
        invalid.cellsX = 3;
        check(!LidDrivenCavityCaseGenerator::validateConfiguration(invalid).empty(),
              "rejects under-resolved mesh below four cells");
        invalid = c;
        invalid.writeInterval = invalid.maximumIterations + 1;
        check(!LidDrivenCavityCaseGenerator::validateConfiguration(invalid).empty(),
              "rejects write interval beyond the run horizon");
        invalid = c;
        invalid.caseName = "../unsafe";
        check(!LidDrivenCavityCaseGenerator::validateConfiguration(invalid).empty(),
              "rejects unsafe case names");

        // Existing non-Workbench content must never be overwritten.
        const auto protectedDirectory = root / "protected";
        std::filesystem::create_directories(protectedDirectory);
        {
            std::ofstream sentinel(protectedDirectory / "keep.txt");
            sentinel << "user data";
        }
        auto protectedCase = c;
        protectedCase.targetDirectory = protectedDirectory;
        bool refused = false;
        try { (void)LidDrivenCavityCaseGenerator{}.generate(protectedCase); }
        catch (const LidDrivenCavityCaseGenerationError&) { refused = true; }
        check(refused && read(protectedDirectory / "keep.txt") == "user data",
              "refuses to overwrite an unowned non-empty directory");

        // Do not take ownership of another CFD Workbench template, even when
        // it has the same Foundation 14 generator marker fields.
        const auto otherTemplateDirectory = root / "other-template";
        std::filesystem::create_directories(otherTemplateDirectory);
        {
            std::ofstream marker(otherTemplateDirectory / ".cfdworkbench-generated");
            marker << "generator=CFDWorkbench\nopenfoamFamily=Foundation\nopenfoamVersion=14\n"
                      "template=laminar2DChannel\ngenerationState=complete\n";
        }
        auto otherTemplate = c;
        otherTemplate.targetDirectory = otherTemplateDirectory;
        bool otherTemplateRefused = false;
        try { (void)LidDrivenCavityCaseGenerator{}.generate(otherTemplate); }
        catch (const LidDrivenCavityCaseGenerationError&) { otherTemplateRefused = true; }
        check(otherTemplateRefused
              && !std::filesystem::exists(otherTemplateDirectory / "system" / "blockMeshDict"),
              "refuses to overwrite a different Workbench case template");

        // A modified geometry is reflected in physical and sampling dictionaries.
        auto scaled = c;
        scaled.targetDirectory = root / "scaled";
        scaled.length = 2.0;
        scaled.height = 0.5;
        scaled.cellsX = 64;
        scaled.cellsY = 32;
        scaled.lidVelocity = 0.5;
        scaled.kinematicViscosity = 0.005;
        scaled.maximumIterations = 12000;
        scaled.writeInterval = 400;
        const auto scaledResult = LidDrivenCavityCaseGenerator{}.generate(scaled);
        check(std::abs(scaledResult.reynoldsNumber - 200.0) < 1e-12,
              "computes correct Reynolds number for non-default geometry and flow");
        const auto scaledSampling = read(scaled.targetDirectory / "system/cfdworkbenchPostProcessingDict");
        check(scaledSampling.find("start (1 0 0.0005);") != std::string::npos
              && scaledSampling.find("end (1 0.5 0.0005);") != std::string::npos,
              "centres sampling lines on a non-square cavity");
        check(scaledSampling.find("nPoints 33;") != std::string::npos
              && scaledSampling.find("nPoints 65;") != std::string::npos,
              "sampling resolution follows Nx and Ny");
        check(read(scaled.targetDirectory / "0/U").find("uniform (0.5 0 0)") != std::string::npos,
              "writes configured moving-lid velocity");

        auto transientCavity = c;
        transientCavity.targetDirectory = root / "transient-cavity";
        transientCavity.transient = true;
        transientCavity.endTime = 1.5;
        transientCavity.deltaT = 0.002;
        transientCavity.nCorrectors = 3;
        transientCavity.ddtScheme = "backward";
        const auto transientCavityResult = LidDrivenCavityCaseGenerator{}.generate(transientCavity);
        check(!transientCavityResult.filesWritten.empty(), "generate a transient 2D cavity with PIMPLE");
        check(read(transientCavity.targetDirectory / "system/fvSchemes").find("d2dt2Schemes\n{\n    default         Euler;") != std::string::npos,
              "writes Foundation 14 d2dt2Schemes/default Euler for the transient cavity");
        check(read(transientCavity.targetDirectory / "system/fvSchemes").find("default         backward;") != std::string::npos,
              "writes second-order backward time integration for the transient cavity");
        check(read(transientCavity.targetDirectory / "system/fvSolution").find("PIMPLE") != std::string::npos
              && read(transientCavity.targetDirectory / "system/fvSolution").find("nCorrectors 3;") != std::string::npos
              && read(transientCavity.targetDirectory / "system/fvSolution").find("SIMPLE") == std::string::npos,
              "pairs transient time integration with PIMPLE rather than incompatible SIMPLE controls");
        check(read(transientCavity.targetDirectory / "system/controlDict").find("endTime         1.5;") != std::string::npos
              && read(transientCavity.targetDirectory / "system/controlDict").find("deltaT          0.002;") != std::string::npos,
              "writes configured transient end time and deltaT");
        check(LidDrivenCavityCaseGenerator::validateGeneratedCase(transientCavity.targetDirectory).empty(),
              "structurally validates the transient 2D cavity case");
        transientCavity.ddtScheme = "steadyState";
        check(!LidDrivenCavityCaseGenerator::validateConfiguration(transientCavity).empty(),
              "rejects steadyState as a transient physical time integrator");

    } catch (const std::exception& error) {
        std::cerr << "UNEXPECTED EXCEPTION: " << error.what() << '\n';
        ++failures;
    }

    std::filesystem::remove_all(root, ignored);
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures == 0 ? 0 : 1;
}
