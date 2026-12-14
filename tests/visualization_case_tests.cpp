#include "backends/openfoam/visualization_case.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message)
{
    if (!condition) throw std::runtime_error(message);
}

void writeFile(const std::filesystem::path& path, const std::string& contents = "")
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    if (!output) throw std::runtime_error("Unable to create test fixture: " + path.string());
    output << contents;
}

struct TempDirectory {
    std::filesystem::path path;
    TempDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path()
            / ("cfdworkbench_visualization_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TempDirectory()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void seedCase(const std::filesystem::path& root, const std::string& boundary = "FoamFile\n{ version 2.0; format ascii; class polyBoundaryMesh; object boundary; }\n0\n( )\n")
{
    writeFile(root / "system" / "controlDict", "application foamRun;\n");
    for (const char* name : {"points", "faces", "owner", "neighbour"}) {
        writeFile(root / "constant" / "polyMesh" / name, "fixture\n");
    }
    writeFile(root / "constant" / "polyMesh" / "boundary", boundary);
}

} // namespace

int main()
{
    try {
        std::size_t checks = 0;
        TempDirectory temporary;
        const auto caseRoot = temporary.path / "cavity";
        seedCase(caseRoot);
        writeFile(caseRoot / "0" / "p", "0\n");
        writeFile(caseRoot / "0" / "U", "0\n");
        writeFile(caseRoot / "0.5" / "p", "0\n");
        writeFile(caseRoot / "0.5" / "U", "0\n");
        writeFile(caseRoot / "2" / "p", "0\n");
        writeFile(caseRoot / "2" / "U", "0\n");
        writeFile(caseRoot / "2" / "alpha.water", "0\n");

        auto inspection = cfdworkbench::openfoam::inspectVisualizationCase(caseRoot);
        require(inspection.valid, "valid OpenFOAM case was rejected: " + inspection.error); ++checks;
        require(inspection.info.latest_time_name == "2", "latest numeric time directory was not selected"); ++checks;
        require(inspection.info.latest_time == 2.0, "latest time numeric value is incorrect"); ++checks;
        require(inspection.info.time_directory_count == 3, "time-directory count is incorrect"); ++checks;
        require(inspection.info.available_fields.size() == 3, "supported p/U/alpha fields were not discovered"); ++checks;
        require(inspection.info.complete_velocity_pressure_fields, "U plus p snapshot was not classified as a complete live-results field set"); ++checks;
        require(inspection.info.available_fields[0] == "p" && inspection.info.available_fields[1] == "U"
                    && inspection.info.available_fields[2] == "alpha.water",
                "field discovery order is not deterministic and includes VOF alpha"); ++checks;

        // A solver can create the next numeric directory before its field files
        // are fully written. The inspector must keep the newest valid snapshot
        // until that directory becomes readable.
        const auto incompleteTime = caseRoot / "2.5";
        writeFile(incompleteTime / "solver-note", "time directory is still being written\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(caseRoot);
        require(inspection.valid && inspection.info.latest_time_name == "2",
                "an incomplete newest time directory should fall back to the newest readable result time"); ++checks;
        writeFile(incompleteTime / "p", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(caseRoot);
        require(inspection.valid && inspection.info.latest_time_name == "2" && inspection.info.complete_velocity_pressure_fields,
                "a time directory with only a pressure field must not displace the latest complete live frame"); ++checks;
        writeFile(incompleteTime / "U", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(caseRoot);
        require(inspection.valid && inspection.info.latest_time_name == "2.5"
                    && inspection.info.complete_velocity_pressure_fields,
                "the live result inspector did not advance when both velocity and pressure fields became available"); ++checks;
        require(inspection.info.foam_marker.filename() == "cavity.foam", "conventional VTK marker path is incorrect"); ++checks;
        require(!std::filesystem::exists(inspection.info.foam_marker), "read-only inspector created a .foam marker"); ++checks;
        require(!inspection.info.is_two_dimensional, "3D fixture was misidentified as a 2D case"); ++checks;


        const auto turbulenceCase = temporary.path / "turbulenceCase";
        seedCase(turbulenceCase);
        for (const auto& field : {"p", "U", "k", "omega", "epsilon", "nut", "nuTilda", "rho", "T",
                                  "k.water", "omega.water", "epsilon.water", "nut.water", "nuTilda.water"})
            writeFile(turbulenceCase / "0.1" / field, "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(turbulenceCase);
        require(inspection.valid && inspection.info.complete_velocity_pressure_fields,
                "a turbulence-enabled single-phase result must remain a complete live frame"); ++checks;
        for (const auto& field : {"k", "omega", "epsilon", "nut", "nuTilda", "rho", "T",
                                  "k.water", "omega.water", "epsilon.water", "nut.water", "nuTilda.water"}) {
            require(std::find(inspection.info.available_fields.begin(), inspection.info.available_fields.end(), field)
                        != inspection.info.available_fields.end(),
                    std::string("visualization inspection omitted supported turbulence field ") + field); ++checks;
        }

        const auto eulerian = temporary.path / "eulerian";
        seedCase(eulerian);
        writeFile(eulerian / "system" / "cfdw-eulerian.properties",
            "schema=1\nphysics_model=eulerian\nsolver=multiphaseEuler\nphase_count=2\n"
            "phase.0=water\nalpha.water=0.2\nphase.1=air\nalpha.air=0.8\n");
        writeFile(eulerian / "system" / "controlDict", "application foamRun;\nsolver multiphaseEuler;\n");
        for (const auto& field : {"p_rgh", "alpha.water", "alpha.air", "U.water", "U.air", "e.water", "e.air"})
            writeFile(eulerian / "0.1" / field, "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(eulerian);
        require(inspection.valid && inspection.info.complete_velocity_pressure_fields,
                "Eulerian frame with common p_rgh and every phase U field should be a complete live frame"); ++checks;
        const auto hasField = [&](const std::string& name) {
            return std::find(inspection.info.available_fields.begin(), inspection.info.available_fields.end(), name)
                != inspection.info.available_fields.end();
        };
        for (const auto& field : {"p_rgh", "alpha.water", "alpha.air", "U.water", "U.air", "e.water", "e.air"})
            require(hasField(field), std::string("Eulerian visualization omitted phase field ") + field), ++checks;
        std::filesystem::remove(eulerian / "0.1" / "U.air");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(eulerian);
        require(inspection.valid && !inspection.info.complete_velocity_pressure_fields,
                "Eulerian live-frame completeness must wait for all phase velocities"); ++checks;

        const auto vof = temporary.path / "vof";
        seedCase(vof);
        writeFile(vof / "system" / "cfdw-vof.properties",
            "schema=1\nphysics_model=vof\nsolver=incompressibleVoF\nphase_count=2\n"
            "phase1=water\nphase2=air\nalpha_field=alpha.water\n");
        writeFile(vof / "0.1" / "p_rgh", "0\n");
        writeFile(vof / "0.1" / "U", "0\n");
        writeFile(vof / "0.1" / "alpha.water", "0\n");
        writeFile(vof / "0.2" / "p_rgh", "0\n");
        writeFile(vof / "0.2" / "U", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(vof);
        require(inspection.valid && inspection.info.latest_time_name == "0.1"
                    && inspection.info.complete_velocity_pressure_fields,
                "VOF live results must not advance to a newer time until the declared phase-fraction field is written"); ++checks;
        writeFile(vof / "0.2" / "alpha.water", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(vof);
        require(inspection.valid && inspection.info.latest_time_name == "0.2"
                    && inspection.info.complete_velocity_pressure_fields,
                "VOF live results should advance when pressure, velocity and declared alpha fields are all available"); ++checks;

        const auto twoDimensional = temporary.path / "twoDimensional";
        seedCase(twoDimensional, "FoamFile\n{ version 2.0; format ascii; class polyBoundaryMesh; object boundary; }\n2\n(\nfrontAndBack { type empty; nFaces 20; startFace 100; }\nwalls { type wall; nFaces 40; startFace 120; }\n)\n");
        writeFile(twoDimensional / "0" / "p", "0\n");
        writeFile(twoDimensional / "0" / "U", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(twoDimensional);
        require(inspection.valid && inspection.info.is_two_dimensional, "OpenFOAM empty front/back patch was not identified as a 2D case"); ++checks;

        const auto commentOnly2d = temporary.path / "commentOnly2d";
        seedCase(commentOnly2d, "// frontAndBack { type empty; }\nFoamFile { version 2.0; }\n0\n( )\n");
        writeFile(commentOnly2d / "0" / "p", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(commentOnly2d);
        require(inspection.valid && !inspection.info.is_two_dimensional, "commented-out empty patch caused a false 2D detection"); ++checks;

        writeFile(caseRoot / "10" / "p", "0\n");
        writeFile(caseRoot / "10" / "U", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(caseRoot);
        require(inspection.valid && inspection.info.latest_time_name == "10",
                "time directories were sorted lexicographically instead of numerically"); ++checks;

        const auto pOnly = temporary.path / "pOnly";
        seedCase(pOnly);
        writeFile(pOnly / "0" / "p", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(pOnly);
        require(inspection.valid && inspection.info.available_fields.size() == 1
                    && inspection.info.available_fields.front() == "p"
                    && !inspection.info.complete_velocity_pressure_fields,
                "pressure-only result case should remain available for manual viewing but not live-flow discovery"); ++checks;

        const auto alphaOnly = temporary.path / "alphaOnly";
        seedCase(alphaOnly);
        writeFile(alphaOnly / "0.1" / "alpha.water", "0\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(alphaOnly);
        require(inspection.valid && inspection.info.available_fields.size() == 1
                    && inspection.info.available_fields.front() == "alpha.water"
                    && !inspection.info.complete_velocity_pressure_fields,
                "allow manual VOF phase-fraction visualization without misclassifying it as a complete U/pressure live frame"); ++checks;

        const auto missingControl = temporary.path / "missingControl";
        std::filesystem::create_directories(missingControl);
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(missingControl);
        require(!inspection.valid && inspection.error.find("controlDict") != std::string::npos,
                "missing controlDict did not produce an actionable error"); ++checks;

        const auto noTime = temporary.path / "noTime";
        seedCase(noTime);
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(noTime);
        require(!inspection.valid && inspection.error.find("time directories") != std::string::npos,
                "case with no numeric time directories was not rejected"); ++checks;

        const auto noFields = temporary.path / "noFields";
        seedCase(noFields);
        writeFile(noFields / "0" / "notes", "no fields\n");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(noFields);
        require(!inspection.valid && inspection.error.find("alpha.<phase>") != std::string::npos,
                "case with no supported fields was not rejected clearly"); ++checks;

        const auto missingBoundary = temporary.path / "missingBoundary";
        seedCase(missingBoundary);
        std::filesystem::remove(missingBoundary / "constant" / "polyMesh" / "boundary");
        inspection = cfdworkbench::openfoam::inspectVisualizationCase(missingBoundary);
        require(!inspection.valid && inspection.error.find("boundary") != std::string::npos,
                "missing polyMesh boundary file was not detected"); ++checks;

        inspection = cfdworkbench::openfoam::inspectVisualizationCase(temporary.path / "absent");
        require(!inspection.valid, "nonexistent case path was accepted"); ++checks;

        std::cout << "OpenFOAM visualization case inspection: " << checks << "/" << checks << " checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Visualization case test failure: " << error.what() << '\n';
        return 1;
    }
}
