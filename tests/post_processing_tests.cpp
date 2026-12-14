#include "backends/openfoam/post_processing.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {
int checks = 0;
void require(bool condition, const std::string& message)
{
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void writeFile(const std::filesystem::path& path, const std::string& text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output << text;
    if (!output) throw std::runtime_error("failed to create test fixture");
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("failed to read test fixture");
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

class TemporaryDirectory final {
public:
    TemporaryDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("cfdw-m9-" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TemporaryDirectory() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
    std::filesystem::path path;
};
}

int main()
{
    try {
        using namespace cfdworkbench::openfoam;
        TemporaryDirectory temporary;
        const auto caseDir = temporary.path / "sampleCase";
        writeFile(caseDir / "system" / "controlDict", "application foamRun;\n");
        writeFile(caseDir / "postProcessing" / "probes" / "0" / "p",
                  "# Probe 0 (0.5 0.5 0)\n# Time p\n0.0 101325\n0.1 101300\n0.2 101250\n");
        writeFile(caseDir / "postProcessing" / "sets" / "centreline" / "0.2" / "line_U.xy",
                  "# distance Ux Uy Uz\n0.0 (1.0 0.0 0.0)\n0.5 (1.5 0.0 0.0)\n1.0 (1.0 0.0 0.0)\n");
        writeFile(caseDir / "postProcessing" / "sets" / "centreline" / "0.2" / "line_Uvector.xy",
                  "# x y z U\n0.0 0.0 0.0 (1.0 0.0 0.0)\n");
        writeFile(caseDir / "postProcessing" / "wallSurface" / "0" / "areaAverage_p.dat",
                  "# Time areaAverage(p)\n0.0 100.0\n0.1 98.0\n");
        writeFile(caseDir / "postProcessing" / "domainVolume" / "0" / "volAverage_U.dat",
                  "# Time Ux Uy Uz\n0.0 1.2 0.0 0.0\n0.1 1.3 0.0 0.0\n");
        writeFile(caseDir / "postProcessing" / "forces" / "0" / "coefficient.dat",
                  "# Time Cd Cl CmPitch\n0.0 1.2 0.1 0.02\n0.1 1.3 0.2 0.03\n");
        writeFile(caseDir / "postProcessing" / "forces" / "0" / "forces.dat",
                  "# Time forces(pressure viscous porous)\n0.0 (1 2 3) (4 5 6) (0 0 0)\n0.1 (1.1 2.1 3.1) (4.1 5.1 6.1) (0 0 0)\n");
        // Foundation 14 default (porosity disabled): CofR is header metadata,
        // not a row column. Each row has Time + pressure/viscous force and
        // moment vectors = 13 numeric columns.
        writeFile(caseDir / "postProcessing" / "cfdwForces" / "0" / "forces.dat",
                  "# Forces\n# CofR : (0 0 0)\n"
                  "# Time forces(pressure viscous) moments(pressure viscous)\n"
                  "0.0 (1 2 3) (4 5 6) (0.1 0.2 0.3) (0.4 0.5 0.6)\n"
                  "0.1 (1.1 2.1 3.1) (4.1 5.1 6.1) (0.1 0.2 0.3) (0.4 0.5 0.6)\n");
        // Foundation 14 with porosity enabled adds the porous force and moment
        // vector triples (19 columns total), still without numeric CofR data.
        writeFile(caseDir / "postProcessing" / "cfdwFoundation14PorousForces" / "0" / "forces.dat",
                  "# Forces\n# CofR : (0 0 0)\n"
                  "# Time forces(pressure viscous porous) moments(pressure viscous porous)\n"
                  "0.0 (1 2 3) (4 5 6) (7 8 9) (0.1 0.2 0.3) (0.4 0.5 0.6) (0.7 0.8 0.9)\n");
        writeFile(caseDir / "postProcessing" / "cfdwPorousForces" / "0" / "forces.dat",
                  "# Time CofR forces(pressure viscous porous) moments(pressure viscous porous)\n"
                  "0.0 (0 0 0) (1 2 3) (4 5 6) (7 8 9) (0.1 0.2 0.3) (0.4 0.5 0.6) (0.7 0.8 0.9)\n");
        writeFile(caseDir / "postProcessing" / "cfdwForceCoeffs" / "0" / "forceCoeffs.dat",
                  "# Time Cd Cs Cl CmRoll CmPitch CmYaw\n0.0 1.0 0.0 0.1 0.0 0.02 0.0\n0.1 1.1 0.0 0.2 0.0 0.03 0.0\n");
        writeFile(caseDir / "postProcessing" / "cfdwPressureDropInlet" / "0" / "surfaceFieldValue.dat",
                  "# Time areaAverage(p)\n0.0 110.0\n0.1 108.0\n");
        writeFile(caseDir / "postProcessing" / "cfdwPressureDropOutlet" / "0" / "surfaceFieldValue.dat",
                  "# Time areaAverage(p)\n0.0 100.0\n0.1 99.0\n");
        writeFile(caseDir / "postProcessing" / "cfdwFlowInlet" / "0" / "surfaceFieldValue.dat",
                  "# Time orientedSum(phi)\n0.0 -1.05\n0.1 -1.02\n");
        writeFile(caseDir / "postProcessing" / "cfdwFlowOutlet" / "0" / "surfaceFieldValue.dat",
                  "# Time orientedSum(phi)\n0.0 1.0\n0.1 1.0\n");

        const auto loaded = readOpenFoamPostProcessingTables(caseDir);
        require(loaded.valid, "valid postProcessing data should be loaded");
        require(loaded.data.tables.size() == 15, "all supported table sources should be discovered");

        const auto findKind = [&](PostProcessingDataKind kind) -> const PostProcessingTable* {
            for (const auto& table : loaded.data.tables) if (table.kind == kind) return &table;
            return nullptr;
        };
        const auto* point = findKind(PostProcessingDataKind::PointProbe);
        const auto* line = findKind(PostProcessingDataKind::LineProbe);
        const auto* surface = findKind(PostProcessingDataKind::SurfaceIntegral);
        const auto* volume = findKind(PostProcessingDataKind::VolumeIntegral);
        const auto forceTable = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("forces/0/coefficient.dat") != std::string::npos; });
        const PostProcessingTable* force = forceTable == loaded.data.tables.end() ? nullptr : &*forceTable;
        require(point && point->rows.size() == 3, "point probe time-history should be parsed");
        require(line && line->rows.size() == 3 && line->columns.size() == 4,
                "line sample and OpenFOAM vector components should be parsed");
        const auto vectorLine = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("line_Uvector.xy") != std::string::npos; });
        require(vectorLine != loaded.data.tables.end() && vectorLine->columns.size() == 6
                && vectorLine->columns[3] == "Ux" && vectorLine->columns[5] == "Uz",
                "OpenFOAM line-sample vector headers should expand to Ux/Uy/Uz columns");
        require(surface && surface->rows.size() == 2, "surface function-object table should be parsed");
        require(volume && volume->rows.size() == 2, "volume function-object table should be parsed");
        require(force && force->columns.size() == 4, "short force-coefficient columns should be preserved");
        const auto forceVectors = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("forces/0/forces.dat") != std::string::npos; });
        require(forceVectors != loaded.data.tables.end() && forceVectors->columns.size() == 10
                && forceVectors->columns[1] == "Pressure Fx" && forceVectors->columns[4] == "Viscous Fx"
                && forceVectors->rows.size() == 2 && std::abs(forceVectors->rows[1][4] - 4.1) < 1e-12,
                "legacy compact pressure/viscous/porous force vectors must remain supported");
        const auto foundationForces = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("cfdwForces/0/forces.dat") != std::string::npos; });
        require(foundationForces != loaded.data.tables.end() && foundationForces->columns.size() == 13
                && foundationForces->columns[1] == "Pressure Fx"
                && foundationForces->columns[4] == "Viscous Fx"
                && foundationForces->columns[7] == "Pressure Mx"
                && foundationForces->columns[10] == "Viscous Mx"
                && foundationForces->rows.size() == 2
                && std::abs(foundationForces->rows[1][4] - 4.1) < 1e-12
                && std::abs(foundationForces->rows[1][8] - 0.2) < 1e-12,
                "Foundation 14 default forces.dat must map the 13-column row layout without treating CofR metadata as row data");
        const auto foundationPorousForces = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("cfdwFoundation14PorousForces/0/forces.dat") != std::string::npos; });
        require(foundationPorousForces != loaded.data.tables.end() && foundationPorousForces->columns.size() == 19
                && foundationPorousForces->columns[1] == "Pressure Fx"
                && foundationPorousForces->columns[4] == "Viscous Fx"
                && foundationPorousForces->columns[7] == "Porous Fx"
                && foundationPorousForces->columns[10] == "Pressure Mx"
                && foundationPorousForces->columns[13] == "Viscous Mx"
                && foundationPorousForces->columns[16] == "Porous Mx"
                && foundationPorousForces->rows.size() == 1
                && std::abs(foundationPorousForces->rows[0][7] - 7.0) < 1e-12
                && std::abs(foundationPorousForces->rows[0][18] - 0.9) < 1e-12,
                "Foundation 14 porous forces.dat must map the 19-column row layout without numeric CofR");
        const auto porousForces = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("cfdwPorousForces/0/forces.dat") != std::string::npos; });
        require(porousForces != loaded.data.tables.end() && porousForces->columns.size() == 22
                && porousForces->columns[21] == "Porous Mz" && porousForces->rows.size() == 1
                && std::abs(porousForces->rows[0][21] - 0.9) < 1e-12,
                "Foundation 14 porous forces.dat must expose porous force and moment components");
        const auto forceCoeffs = std::find_if(loaded.data.tables.begin(), loaded.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("cfdwForceCoeffs") != std::string::npos; });
        require(forceCoeffs != loaded.data.tables.end() && forceCoeffs->columns.size() == 7
                && forceCoeffs->columns[1] == "Cd" && forceCoeffs->columns[3] == "Cl"
                && forceCoeffs->columns[5] == "CmPitch" && forceCoeffs->rows.size() == 2
                && std::abs(forceCoeffs->rows[1][1] - 1.1) < 1e-12
                && std::abs(forceCoeffs->rows[1][3] - 0.2) < 1e-12,
                "Foundation forceCoeffs must preserve actual Cd/Cl samples and moment histories");

        const auto resultantForces = calculateResultantForces(loaded.data);
        require(resultantForces.size() == 6,
                "actual resultant calculation must use force vectors and ignore coefficient-only tables");
        const auto resultant = std::find_if(resultantForces.begin(), resultantForces.end(),
            [](const ResultantForceSample& sample) {
                return sample.force_object.find("cfdwForces") != std::string::npos
                    && std::abs(sample.time - 0.1) < 1e-12;
            });
        require(resultant != resultantForces.end()
                && std::abs(resultant->total[0] - 5.2) < 1e-12
                && std::abs(resultant->total[1] - 7.2) < 1e-12
                && std::abs(resultant->total[2] - 9.2) < 1e-12
                && std::abs(resultant->magnitude - std::hypot(5.2, 7.2, 9.2)) < 1e-12,
                "actual resultant must sum Foundation pressure and viscous XYZ forces");
        const auto porousResultant = std::find_if(resultantForces.begin(), resultantForces.end(),
            [](const ResultantForceSample& sample) {
                return sample.force_object.find("cfdwPorousForces") != std::string::npos;
            });
        require(porousResultant != resultantForces.end()
                && std::abs(porousResultant->total[0] - 12.0) < 1e-12
                && std::abs(porousResultant->total[1] - 15.0) < 1e-12
                && std::abs(porousResultant->total[2] - 18.0) < 1e-12
                && std::abs(porousResultant->magnitude - std::hypot(12.0, 15.0, 18.0)) < 1e-12,
                "actual resultant must include the porous XYZ contribution when it is present");
        // Simulate the solver appending the next writeTime record. The same
        // disk-scan path used by the 2-second GUI monitor must discover it and
        // update the dimensional resultant rather than freezing at the first read.
        const auto liveForceFile = caseDir / "postProcessing" / "cfdwForces" / "0" / "forces.dat";
        {
            std::ofstream append(liveForceFile, std::ios::binary | std::ios::app);
            append << "0.2 (2 3"; // Deliberately stop during one vector, as a live file read can.
            require(static_cast<bool>(append), "append a partial live Foundation 14 force record");
        }
        const auto partialForceRead = readOpenFoamPostProcessingTables(caseDir);
        require(partialForceRead.valid, "live force reader must remain valid while a force record is being appended");
        const auto partialForceTable = std::find_if(partialForceRead.data.tables.begin(), partialForceRead.data.tables.end(),
            [](const PostProcessingTable& table) { return table.relative_path.find("cfdwForces/0/forces.dat") != std::string::npos; });
        require(partialForceTable != partialForceRead.data.tables.end() && partialForceTable->rows.size() == 2,
                "an incomplete newest force row must not erase previously completed force samples");
        {
            std::ofstream append(liveForceFile, std::ios::binary | std::ios::app);
            append << " 4) (5 6 7) (0.1 0.2 0.3) (0.4 0.5 0.6)\n";
            require(static_cast<bool>(append), "finish the appended live Foundation 14 force record");
        }
        const auto liveForceRead = readOpenFoamPostProcessingTables(caseDir);
        require(liveForceRead.valid, "live force reader must remain valid after a new solver record is completed");
        const auto liveForceSamples = calculateResultantForces(liveForceRead.data);
        const auto liveForce = std::find_if(liveForceSamples.begin(), liveForceSamples.end(),
            [](const ResultantForceSample& sample) {
                return sample.force_object.find("cfdwForces") != std::string::npos
                    && std::abs(sample.time - 0.2) < 1e-12;
            });
        require(liveForce != liveForceSamples.end()
                && std::abs(liveForce->total[0] - 7.0) < 1e-12
                && std::abs(liveForce->total[1] - 9.0) < 1e-12
                && std::abs(liveForce->total[2] - 11.0) < 1e-12,
                "repeated live scans must discover new Foundation 14 forces.dat samples and refresh Fx/Fy/Fz");
        auto pressureDropDataset = loaded.data;
        appendPressureDropTable(pressureDropDataset);
        const auto pressureDrop = std::find_if(pressureDropDataset.tables.begin(), pressureDropDataset.tables.end(),
            [](const PostProcessingTable& table) { return table.kind == PostProcessingDataKind::PressureDrop; });
        require(pressureDrop != pressureDropDataset.tables.end() && pressureDrop->rows.size() == 2,
                "pressure-drop history should pair actual inlet/outlet time samples");
        require(std::abs(pressureDrop->rows[0][3] - 10.0) < 1e-12
                && std::abs(pressureDrop->rows[1][3] - 9.0) < 1e-12,
                "pressure drop should be calculated as inlet minus outlet");
        auto flowBalanceDataset = loaded.data;
        appendFlowBalanceTable(flowBalanceDataset);
        const auto flowBalance = std::find_if(flowBalanceDataset.tables.begin(), flowBalanceDataset.tables.end(),
            [](const PostProcessingTable& table) { return table.kind == PostProcessingDataKind::FlowBalance; });
        require(flowBalance != flowBalanceDataset.tables.end() && flowBalance->rows.size() == 2,
                "inlet/outlet flow histories should produce paired balance samples");
        require(std::abs(flowBalance->rows[0][3] + 0.05) < 1e-12
                && std::abs(flowBalance->rows[0][4] - (0.05 / 1.025 * 100.0)) < 1e-10,
                "net flux and relative mass imbalance should be calculated from actual patch sums");

        const auto stats = calculateColumnStatistics(*line, 1);
        require(stats && stats->count == 3, "line-probe statistics should count all samples");
        require(std::abs(stats->minimum - 1.0) < 1e-12, "line-probe minimum should be correct");
        require(std::abs(stats->maximum - 1.5) < 1e-12, "line-probe maximum should be correct");
        require(std::abs(stats->mean - (3.5 / 3.0)) < 1e-12, "line-probe mean should be correct");
        require(stats->integral && std::abs(*stats->integral - 1.25) < 1e-12,
                "line-probe trapezoidal integral should be correct");
        const auto customAxisStats = calculateColumnStatistics(*force, 1, 0);
        require(customAxisStats && customAxisStats->integral
                && std::abs(*customAxisStats->integral - 0.125) < 1e-12,
                "trapezoidal integration should use the selected independent variable");
        const auto timeComparison = comparePostProcessingTimeSamples(*force, 1, 0.0, 0.1);
        require(timeComparison && std::abs(timeComparison->difference_b_minus_a - 0.1) < 1e-12,
                "two-time comparison should use matching actual time samples");
        require(!comparePostProcessingTimeSamples(*force, 1, 0.05, 0.1),
                "two-time comparison must not silently interpolate missing times");

        std::string error;
        const auto csv = temporary.path / "line.csv";
        require(writePostProcessingTableCsv(*line, csv, &error), "CSV export should succeed: " + error);
        require(std::filesystem::file_size(csv) > 40, "CSV export should contain headers and samples");
        const auto csvDirectory = temporary.path / "csv-all";
        require(writePostProcessingDatasetCsv(loaded.data, csvDirectory, &error),
                "batch CSV export should succeed: " + error);
        require(std::distance(std::filesystem::directory_iterator(csvDirectory),
                              std::filesystem::directory_iterator{}) == 15,
                "batch CSV export should write every table");
        const auto report = temporary.path / "report.html";
        require(writePostProcessingHtmlReport(loaded.data, report, &error),
                "HTML report export should succeed: " + error);
        require(std::filesystem::file_size(report) > 500, "HTML report should include table data");

        // M9 setup is additive: it writes its own -dict configuration and safe
        // WSL runner without modifying the existing controlDict.
        std::ifstream controlBeforeInput(caseDir / "system" / "controlDict", std::ios::binary);
        const std::string controlBefore((std::istreambuf_iterator<char>(controlBeforeInput)), {});
        OpenFoamPostProcessingSetup setup;
        setup.fields = {"p", "U"};
        setup.probe_locations = {{{0.5, 0.5, 0.0}}, {{0.75, 0.5, 0.0}}};
        setup.line_sampling_enabled = true;
        setup.line_start = {0.0, 0.5, 0.0};
        setup.line_end = {1.0, 0.5, 0.0};
        setup.line_points = 51;
        setup.volume_statistics_enabled = true;
        setup.surface_patch = "walls";
        setup.flow_patch = "outlet";
        setup.flow_inlet_patch = "inlet";
        setup.flow_outlet_patch = "outlet";
        setup.pressure_inlet_patch = "inlet";
        setup.pressure_outlet_patch = "outlet";
        setup.force_patches = {"cylinder"};
        setup.reference_density = 1000.0;
        setup.reference_velocity = 1.0;
        setup.reference_length = 0.2;
        setup.reference_area = 0.04;
        const auto generated = writeOpenFoamPostProcessingSetup(caseDir, setup);
        require(generated.valid, "valid Foundation 14 setup should be generated: " + generated.error);
        require(std::filesystem::is_regular_file(generated.dictionary_file), "M9 function-object dictionary should exist");
        require(std::filesystem::is_regular_file(generated.runner_script), "safe WSL post-processing runner should exist");
        std::ifstream dictInput(generated.dictionary_file, std::ios::binary);
        const std::string dictText((std::istreambuf_iterator<char>(dictInput)), {});
        require(dictText.find("functions\n{") == std::string::npos
                && dictText.find("functions\r\n{") == std::string::npos,
                "Foundation 14 foamPostProcess -dict requires function objects at dictionary root, not nested under functions");
        require(dictText.find("cfdwReadFields") == std::string::npos
                && dictText.find("type readFields;") == std::string::npos,
                "Foundation 14 foamPostProcess dictionary must not register the unsupported readFields function-object type");
        require(dictText.find("fields (p U);") != std::string::npos,
                "M9 sampling objects should declare the fields they need directly");
        require(dictText.find("type probes;") != std::string::npos, "M9 setup should define point probes");
        require(dictText.find("type sets;") != std::string::npos, "M9 setup should define line sampling");
        require(dictText.find("operation volAverage;") != std::string::npos
                && dictText.find("operation volIntegrate;") != std::string::npos,
                "M9 setup should define volume average/integral");
        require(dictText.find("operation areaAverage;") != std::string::npos
                && dictText.find("operation areaIntegrate;") != std::string::npos,
                "M9 setup should define surface average/integral");
        require(dictText.find("operation orientedSum;") != std::string::npos,
                "M9 setup should define signed patch flux");
        require(dictText.find("cfdwFlowInlet") != std::string::npos
                && dictText.find("cfdwFlowOutlet") != std::string::npos,
                "M9 setup should define paired inlet/outlet flux histories");
        require(dictText.find("cfdwPressureDropInlet") != std::string::npos
                && dictText.find("cfdwPressureDropOutlet") != std::string::npos,
                "M9 setup should define paired inlet/outlet pressure sampling");
        require(dictText.find("type forceCoeffs;") != std::string::npos
                && dictText.find("type forces;") != std::string::npos,
                "M9 setup should define force and coefficient functions");
        std::ifstream runnerInput(generated.runner_script, std::ios::binary);
        const std::string runnerText((std::istreambuf_iterator<char>(runnerInput)), {});
        require(runnerText.find("mktemp -d /tmp/cfdw-m9-post") != std::string::npos
                && runnerText.find("foamPostProcess -dict") != std::string::npos,
                "M9 runner should execute from a Linux-native temporary case copy");
        std::ifstream controlAfterInput(caseDir / "system" / "controlDict", std::ios::binary);
        const std::string controlAfter((std::istreambuf_iterator<char>(controlAfterInput)), {});
        require(controlBefore == controlAfter, "existing controlDict must remain byte-for-byte unchanged");
        const auto duplicate = writeOpenFoamPostProcessingSetup(caseDir, setup);
        require(!duplicate.valid, "existing generated M9 files must not be overwritten on regeneration");


        const auto eulerianCase = temporary.path / "eulerianCase";
        writeFile(eulerianCase / "system" / "controlDict", "application foamRun;\n");
        OpenFoamPostProcessingSetup eulerianMonitors;
        eulerianMonitors.volume_statistics_enabled = false;
        eulerianMonitors.install_live_function_objects = true;
        eulerianMonitors.flow_field = "alphaRhoPhi.water";
        eulerianMonitors.flow_inlet_patch = "inlet";
        eulerianMonitors.flow_outlet_patch = "outlet";
        eulerianMonitors.pressure_inlet_patch = "inlet";
        eulerianMonitors.pressure_outlet_patch = "outlet";
        eulerianMonitors.pressure_field = "p_rgh";
        const auto eulerianMonitorResult = writeOpenFoamPostProcessingSetup(eulerianCase, eulerianMonitors);
        require(eulerianMonitorResult.valid,
                "Eulerian phase mass-flow and p_rgh monitors should be accepted: " + eulerianMonitorResult.error);
        std::ifstream eulerianDictInput(eulerianMonitorResult.dictionary_file, std::ios::binary);
        const std::string eulerianDict((std::istreambuf_iterator<char>(eulerianDictInput)), {});
        require(eulerianDict.find("fields (alphaRhoPhi.water);") != std::string::npos,
                "Eulerian boundary-flow objects must sample the selected phase mass flux");
        require(eulerianDict.find("fields (p_rgh);") != std::string::npos,
                "Eulerian pressure-drop objects must sample the common modified pressure field");

        const auto forceOnlyCase = temporary.path / "forceOnlyCase";
        writeFile(forceOnlyCase / "system" / "controlDict", "application foamRun;\n");
        OpenFoamPostProcessingSetup forceOnly;
        forceOnly.fields.clear();
        forceOnly.volume_statistics_enabled = false;
        forceOnly.force_patches = {"walls"};
        const auto forceOnlySetup = writeOpenFoamPostProcessingSetup(forceOnlyCase, forceOnly);
        require(forceOnlySetup.valid, "force-only setup should not require unused probe/integration fields");
        std::ifstream forceOnlyDictInput(forceOnlySetup.dictionary_file, std::ios::binary);
        const std::string forceOnlyDict((std::istreambuf_iterator<char>(forceOnlyDictInput)), {});
        require(forceOnlyDict.find("type forces;") != std::string::npos
                && forceOnlyDict.find("type forceCoeffs;") != std::string::npos
                && forceOnlyDict.find("type readFields;") == std::string::npos
                && forceOnlyDict.find("fields (p U phi);") == std::string::npos,
                "force-only setup must emit force objects without an unsupported readFields object or unused phi field list");
        const auto phaseForceCase = temporary.path / "phaseForceCase";
        writeFile(phaseForceCase / "system" / "controlDict", "application foamRun;\n");
        OpenFoamPostProcessingSetup phaseForce;
        phaseForce.fields.clear();
        phaseForce.volume_statistics_enabled = false;
        phaseForce.force_patches = {"hull"};
        phaseForce.force_pressure_field = "p";
        phaseForce.force_velocity_field = "U.water";
        phaseForce.force_density_field = "rho.water";
        phaseForce.force_phase = "water";
        phaseForce.reference_density = 1000.0;
        phaseForce.reference_velocity = 2.0;
        phaseForce.reference_length = 1.0;
        phaseForce.reference_area = 2.0;
        const auto phaseForceResult = writeOpenFoamPostProcessingSetup(phaseForceCase, phaseForce);
        require(phaseForceResult.valid, "phase-resolved force setup should be accepted: " + phaseForceResult.error);
        const auto phaseForceDict = readText(phaseForceResult.dictionary_file);
        const auto forceBlock = phaseForceDict.find("cfdwForces");
        const auto coeffBlock = phaseForceDict.find("cfdwForceCoeffs");
        require(forceBlock != std::string::npos && coeffBlock != std::string::npos
                && phaseForceDict.find("p p;", forceBlock) != std::string::npos
                && phaseForceDict.find("U U.water;", forceBlock) != std::string::npos
                && phaseForceDict.find("rho rho.water;", forceBlock) != std::string::npos
                && phaseForceDict.find("phase water;", forceBlock) != std::string::npos
                && phaseForceDict.find("rhoInf 1000;", coeffBlock) != std::string::npos
                && phaseForceDict.find("rhoInf") >= coeffBlock
                && phaseForceDict.find("rhoInf", phaseForceDict.find("rhoInf") + 1) == std::string::npos,
                "phase-aware forceCoeffs must use static p/U.phase/rho.phase and a single mandatory rhoInf reference");
        const auto liveCase = temporary.path / "liveCase";
        const std::string existingControl = "application foamRun;\nfunctions\n{\n    existingMonitor { type none; }\n}\n";
        writeFile(liveCase / "system" / "controlDict", existingControl);
        OpenFoamPostProcessingSetup liveSetup;
        liveSetup.fields.clear();
        liveSetup.volume_statistics_enabled = false;
        liveSetup.force_patches = {"CYLLINDER"};
        liveSetup.reference_density = 1000.0;
        liveSetup.reference_velocity = 0.01;
        liveSetup.reference_length = 0.2;
        liveSetup.reference_area = 0.02;
        liveSetup.user_function_objects = "cfdwCustomProbe\n{\n    type probes;\n    fields (p);\n}";
        liveSetup.install_live_function_objects = true;
        const auto liveGenerated = writeOpenFoamPostProcessingSetup(liveCase, liveSetup);
        require(liveGenerated.valid, "live function-object installation should succeed: " + liveGenerated.error);
        const auto liveObjects = readText(liveCase / "system" / "cfdworkbenchFunctionObjects");
        const auto controlWithInclude = readText(liveCase / "system" / "controlDict");
        require(liveObjects.find("type forceCoeffs;") != std::string::npos
                && liveObjects.find("cfdwCustomProbe") != std::string::npos
                && liveObjects.find("cfdwReadFields") == std::string::npos,
                "live dictionary should include forceCoeffs/user objects but omit postProcess-only readFields");
        require(controlWithInclude.find("existingMonitor") != std::string::npos
                && controlWithInclude.find("#include \"cfdworkbenchFunctionObjects\"") != std::string::npos,
                "live installation should preserve existing controlDict functions and include Workbench monitors");
        require(std::filesystem::exists(liveCase / "system" / "controlDict.cfdworkbench.bak"),
                "live controlDict modification should create a recoverable backup");
        auto replacementSetup = liveSetup;
        replacementSetup.replace_existing_setup = true;
        replacementSetup.force_patches = {"CYLLINDER"};
        replacementSetup.user_function_objects.clear();
        replacementSetup.reference_velocity = 0.02;
        const auto replacementResult = writeOpenFoamPostProcessingSetup(liveCase, replacementSetup);
        require(replacementResult.valid, "explicit monitor update should replace Workbench-owned definitions with backups: " + replacementResult.error);
        const auto replacedLiveObjects = readText(liveCase / "system" / "cfdworkbenchFunctionObjects");
        require(replacedLiveObjects.find("cfdwCustomProbe") == std::string::npos
                && replacedLiveObjects.find("magUInf 0.02;") != std::string::npos,
                "replacing a monitor setup should remove disabled custom monitors and apply updated coefficient references");
        require(std::filesystem::exists(liveCase / "system" / "cfdworkbenchPostProcessingDict.cfdworkbench.bak"),
                "replacing monitor setup should preserve the previous post-processing dictionary");
        auto disabledSetup = replacementSetup;
        disabledSetup.force_patches.clear();
        disabledSetup.replace_existing_setup = true;
        const auto disabledResult = writeOpenFoamPostProcessingSetup(liveCase, disabledSetup);
        const auto disabledObjects = readText(liveCase / "system" / "cfdworkbenchFunctionObjects");
        require(disabledResult.valid && disabledObjects.find_first_not_of(" \r\n\t") == std::string::npos,
                "disabling all Workbench monitors should clear only the included Workbench function-object dictionary");
        require(readText(liveCase / "system" / "controlDict").find("existingMonitor") != std::string::npos,
                "disabling Workbench monitors must preserve existing user-defined controlDict function objects");

        const auto liveCaseWithoutFunctions = temporary.path / "liveCaseWithoutFunctions";
        writeFile(liveCaseWithoutFunctions / "system" / "controlDict", "application foamRun;\n");
        OpenFoamPostProcessingSetup noFunctionsSetup;
        noFunctionsSetup.fields.clear();
        noFunctionsSetup.volume_statistics_enabled = false;
        noFunctionsSetup.force_patches = {"CYLLINDER"};
        noFunctionsSetup.install_live_function_objects = true;
        const auto noFunctionsGenerated = writeOpenFoamPostProcessingSetup(liveCaseWithoutFunctions, noFunctionsSetup);
        require(noFunctionsGenerated.valid, "live installation should create functions{} when controlDict has no functions block: " + noFunctionsGenerated.error);
        const auto noFunctionsControl = readText(liveCaseWithoutFunctions / "system" / "controlDict");
        require(noFunctionsControl.find("functions\n{") != std::string::npos
                && noFunctionsControl.find("#include \"cfdworkbenchFunctionObjects\"") != std::string::npos,
                "live installation should create and include the Workbench functions dictionary when no block exists");

        const auto invalidCustomCase = temporary.path / "invalidCustomCase";
        writeFile(invalidCustomCase / "system" / "controlDict", "application foamRun;\n");
        OpenFoamPostProcessingSetup invalidCustom;
        invalidCustom.fields.clear();
        invalidCustom.volume_statistics_enabled = false;
        invalidCustom.user_function_objects = "brokenMonitor\n{\n type probes;\n";
        invalidCustom.install_live_function_objects = true;
        const auto invalidCustomResult = writeOpenFoamPostProcessingSetup(invalidCustomCase, invalidCustom);
        require(!invalidCustomResult.valid, "unbalanced custom function-object dictionaries must be rejected before writing");
        require(!std::filesystem::exists(invalidCustomCase / "system" / "cfdworkbenchPostProcessingDict")
                && !std::filesystem::exists(invalidCustomCase / "system" / "cfdw-postprocess.sh"),
                "invalid custom function objects must not leave partial Workbench post-processing files");

        auto invalidSetup = setup;
        invalidSetup.fields = {"p;system"};
        const auto rejected = writeOpenFoamPostProcessingSetup(temporary.path / "invalidCase", invalidSetup);
        require(!rejected.valid, "invalid or inaccessible setup must be rejected");

        // Residual and continuity histories are read from the actual M6 log
        // format, with the x-axis honestly labelled as residual sample order.
        writeFile(caseDir / ".cfdworkbench" / "foamRun.log",
                  "Time = 0\nSolving for Ux, Initial residual = 0.5, Final residual = 0.01, No Iterations 4\n"
                  "Solving for p, Initial residual = 0.2, Final residual = 0.005, No Iterations 8\n"
                  "time step continuity errors : sum local = 1e-05, global = -2e-06, cumulative = 3e-05\n"
                  "Time = 0.1\nSolving for Ux, Initial residual = 0.1, Final residual = 0.001, No Iterations 3\n");
        std::string logWarning;
        auto logDataset = loaded.data;
        const bool logLoaded = appendOpenFoamSolverLogTables(logDataset, caseDir / ".cfdworkbench" / "foamRun.log", &logWarning);
        require(logLoaded, "M9 should parse real-format solver residual/continuity log data: " + logWarning);
        const auto residualTable = std::find_if(logDataset.tables.begin(), logDataset.tables.end(),
            [](const PostProcessingTable& table) { return table.kind == PostProcessingDataKind::ResidualHistory; });
        require(residualTable != logDataset.tables.end() && residualTable->rows.size() == 2
                && residualTable->columns.size() == 6,
                "residual history should retain parsed samples and the cumulative iteration column");
        require(residualTable->x_axis_label == "Cumulative linear-solver iterations"
                && std::abs(residualTable->rows[1][5] - 7.0) < 1e-12,
                "residual data should expose actual cumulative linear-solver iterations without inventing SIMPLE outer iteration IDs");
        const auto continuityTable = std::find_if(logDataset.tables.begin(), logDataset.tables.end(),
            [](const PostProcessingTable& table) { return table.kind == PostProcessingDataKind::ContinuityHistory; });
        require(continuityTable != logDataset.tables.end() && continuityTable->rows.size() == 1,
                "continuity history should be parsed from solver log output");

        PostProcessingTable invalid;
        require(!calculateColumnStatistics(invalid, 0), "empty table statistics should be unavailable");
        require(!readOpenFoamPostProcessingTables(temporary.path / "missing").valid,
                "missing case should be rejected");

        PostProcessingTableReadLimits limits;
        limits.max_files = 1;
        const auto bounded = readOpenFoamPostProcessingTables(caseDir, limits);
        require(bounded.data.files_scanned <= 1, "file scan must respect configured file limit");

        std::cout << "M9 post-processing tests: " << checks << "/" << checks << " passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "M9 post-processing test failed after " << checks << " checks: " << error.what() << '\n';
        return 1;
    }
}
