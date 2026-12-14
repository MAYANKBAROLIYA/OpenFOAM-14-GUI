#include "backends/openfoam/solver_monitoring.h"

#include "backends/openfoam/solver_execution.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <fstream>
#include <map>
#include <limits>
#include <regex>
#include <sstream>
#include <system_error>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

constexpr std::size_t maxPendingLineBytes = 64U * 1024U;
constexpr std::size_t maxHistorySamples = 5000U;

std::string lower(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string trim(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1U);
}

std::vector<std::string> splitWhitespace(const std::string& line)
{
    std::istringstream input(line);
    std::vector<std::string> result;
    std::string token;
    while (input >> token) result.push_back(token);
    return result;
}

std::optional<double> parseFiniteDouble(const std::string& text)
{
    try {
        std::size_t consumed = 0;
        const double value = std::stod(text, &consumed);
        if (consumed != text.size() || !std::isfinite(value)) return std::nullopt;
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<unsigned> parseUnsigned(const std::string& text)
{
    try {
        std::size_t consumed = 0;
        const unsigned long value = std::stoul(text, &consumed);
        if (consumed != text.size() || value > static_cast<unsigned long>(
                std::numeric_limits<unsigned>::max())) return std::nullopt;
        return static_cast<unsigned>(value);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<std::size_t> findColumn(const std::vector<std::string>& header,
                                      const std::vector<std::string>& candidates)
{
    // Prefer an exact total column (for example Cl) over derived components
    // such as Cl(f)/Cl(r), and prefer CmPitch over CmRoll/CmYaw.
    for (const std::string& candidate : candidates) {
        for (std::size_t i = 0; i < header.size(); ++i) {
            if (lower(header[i]) == candidate) return i;
        }
    }
    for (const std::string& candidate : candidates) {
        for (std::size_t i = 0; i < header.size(); ++i) {
            const std::string column = lower(header[i]);
            if (column.find(candidate) != std::string::npos) return i;
        }
    }
    return std::nullopt;
}

struct NumericTable {
    std::vector<std::string> header;
    std::vector<std::vector<double>> rows;
};

NumericTable parseNumericTable(const std::string& contents, std::size_t maxRows)
{
    NumericTable table;
    std::istringstream input(contents);
    std::string line;
    while (std::getline(input, line)) {
        const std::string cleaned = trim(line);
        if (cleaned.empty()) continue;
        if (cleaned.front() == '#') {
            std::string headerText = trim(cleaned.substr(1U));
            auto tokens = splitWhitespace(headerText);
            if (!tokens.empty() && lower(tokens.front()) == "time") {
                table.header = std::move(tokens);
            }
            continue;
        }
        const auto tokens = splitWhitespace(cleaned);
        if (tokens.empty()) continue;
        std::vector<double> row;
        row.reserve(tokens.size());
        bool valid = true;
        for (const auto& token : tokens) {
            const auto number = parseFiniteDouble(token);
            if (!number) {
                valid = false;
                break;
            }
            row.push_back(*number);
        }
        if (valid && row.size() > 1U) {
            table.rows.push_back(std::move(row));
            if (table.rows.size() >= maxRows) break;
        }
    }
    return table;
}

std::string objectNameFor(const std::filesystem::path& file,
                          const std::filesystem::path& root)
{
    std::error_code error;
    const auto relative = std::filesystem::relative(file, root, error);
    if (error || relative.empty()) return file.parent_path().filename().u8string();
    const auto first = relative.begin();
    return first == relative.end() ? file.parent_path().filename().string() : first->u8string();
}

void appendForceTable(const NumericTable& table,
                      const std::string& objectName,
                      std::vector<ForceCoefficientSample>& output)
{
    if (table.header.empty()) return;
    const auto timeColumn = findColumn(table.header, {"time"});
    const auto cdColumn = findColumn(table.header, {"cd"});
    const auto clColumn = findColumn(table.header, {"cl"});
    const auto cmColumn = findColumn(table.header, {"cmpitch", "cm"});
    if (!timeColumn || (!cdColumn && !clColumn)) return;

    for (const auto& row : table.rows) {
        const std::size_t maximumColumn = std::max({*timeColumn,
            cdColumn.value_or(0U), clColumn.value_or(0U), cmColumn.value_or(0U)});
        if (row.size() <= maximumColumn) continue;
        ForceCoefficientSample sample;
        sample.time = row[*timeColumn];
        if (cdColumn) sample.cd = row[*cdColumn];
        if (clColumn) sample.cl = row[*clColumn];
        if (cmColumn) sample.cm = row[*cmColumn];
        sample.function_object = objectName;
        output.push_back(std::move(sample));
    }
}

void appendBoundaryFlowTable(const NumericTable& table,
                             const std::string& objectName,
                             const std::filesystem::path& file,
                             std::vector<BoundaryFlowSample>& output)
{
    if (table.header.empty()) return;
    const auto timeColumn = findColumn(table.header, {"time"});
    if (!timeColumn) return;

    std::vector<std::pair<std::size_t, std::pair<std::string, BoundaryFlowKind>>> valueColumns;
    for (std::size_t i = 0; i < table.header.size(); ++i) {
        if (i == *timeColumn) continue;
        const std::string name = lower(table.header[i]);
        if (name.find("massflowrate") != std::string::npos
            || name.find("massflow") != std::string::npos) {
            valueColumns.push_back({i, {objectName, BoundaryFlowKind::MassFlowRate}});
        } else if (name.find("sum(phi)") != std::string::npos
                   || name.find("volumeflowrate") != std::string::npos
                   || name.find("volumeflow") != std::string::npos) {
            valueColumns.push_back({i, {objectName, BoundaryFlowKind::VolumetricFlux}});
        } else if (name.find("inlet") != std::string::npos
                   || name.find("outlet") != std::string::npos) {
            valueColumns.push_back({i, {table.header[i], BoundaryFlowKind::Unknown}});
        }
    }

    const std::string lowerObjectName = lower(objectName);
    const bool namedInletOutlet = lowerObjectName.find("inlet") != std::string::npos
        || lowerObjectName.find("outlet") != std::string::npos;
    if (valueColumns.empty() && namedInletOutlet && table.header.size() == 2U) {
        valueColumns.push_back({1U, {objectName, BoundaryFlowKind::Unknown}});
    }
    if (valueColumns.empty()) return;

    (void)file;
    for (const auto& row : table.rows) {
        for (const auto& column : valueColumns) {
            const std::size_t valueIndex = column.first;
            if (row.size() <= std::max(*timeColumn, valueIndex)) continue;
            BoundaryFlowSample sample;
            sample.time = row[*timeColumn];
            sample.patch = column.second.first;
            sample.value = row[valueIndex];
            sample.kind = column.second.second;
            output.push_back(std::move(sample));
        }
    }
}

} // namespace

void SolverLogMonitor::consumeLogText(std::string_view chunk)
{
    std::size_t position = 0U;
    while (position < chunk.size()) {
        const std::size_t newline = chunk.find('\n', position);
        const std::size_t end = newline == std::string_view::npos ? chunk.size() : newline;
        const std::size_t length = end - position;
        if (pending_line_.size() + length > maxPendingLineBytes) {
            // Discard only an oversized individual line; continue parsing later
            // lines in the same process chunk so output bursts are not lost.
            pending_line_.clear();
            if (newline == std::string_view::npos) break;
        } else {
            pending_line_.append(chunk.data() + position, length);
            if (newline == std::string_view::npos) break;
            if (!pending_line_.empty() && pending_line_.back() == '\r') pending_line_.pop_back();
            consumeLine(pending_line_);
            pending_line_.clear();
        }
        if (newline == std::string_view::npos) break;
        position = newline + 1U;
    }
}

void SolverLogMonitor::reset() noexcept
{
    pending_line_.clear();
    data_ = {};
}

const SolverLogMonitoringData& SolverLogMonitor::data() const noexcept
{
    return data_;
}

void SolverLogMonitor::consumeLine(std::string_view line)
{
    if (const auto time = parseOpenFoamTime(line)) {
        if (!data_.current_time || *time != *data_.current_time) {
            if (data_.current_time) {
                const double increment = *time - *data_.current_time;
                if (increment > 0.0 && std::isfinite(increment)) {
                    data_.latest_time_increment = increment;
                } else {
                    // A restarted or non-monotonic log segment has no valid
                    // positive delta from the preceding record.
                    data_.latest_time_increment.reset();
                }
            } else {
                data_.latest_time_increment.reset();
            }
            ++data_.time_updates_observed;
            data_.current_time = *time;
        }
        return;
    }
    if (!data_.current_time) return;

    static const std::regex residualPattern(
        R"(Solving\s+for\s+([^,]+),\s*Initial\s+residual\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?),\s*Final\s+residual\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?),\s*No\s+Iterations\s+([0-9]+))",
        std::regex_constants::icase);
    static const std::regex continuityPattern(
        R"(time\s+step\s+continuity\s+errors\s*:\s*sum\s+local\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?)\s*,\s*global\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?)\s*,\s*cumulative\s*=\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?))",
        std::regex_constants::icase);

    static const std::regex courantPattern(
        R"(Courant\s+Number\s+mean\s*:\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?)\s+max\s*:\s*([-+]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][-+]?[0-9]+)?))",
        std::regex_constants::icase);
    const std::string text(line);
    std::smatch match;
    if (std::regex_search(text, match, residualPattern)) {
        const auto initial = parseFiniteDouble(match[2].str());
        const auto final = parseFiniteDouble(match[3].str());
        const auto iterations = parseUnsigned(match[4].str());
        if (!initial || !final || !iterations || *initial < 0.0 || *final < 0.0) return;
        ResidualSample sample;
        sample.time = *data_.current_time;
        sample.field = trim(match[1].str());
        sample.initial_residual = *initial;
        sample.final_residual = *final;
        sample.iterations = *iterations;
        if (!sample.field.empty()) {
            data_.residuals.push_back(std::move(sample));
            trimHistory();
        }
        return;
    }

    if (std::regex_search(text, match, courantPattern)) {
        const auto mean = parseFiniteDouble(match[1].str());
        const auto maximum = parseFiniteDouble(match[2].str());
        if (!mean || !maximum || *mean < 0.0 || *maximum < 0.0) return;
        data_.courant.push_back({*data_.current_time, *mean, *maximum});
        trimHistory();
        return;
    }

    if (std::regex_search(text, match, continuityPattern)) {
        const auto local = parseFiniteDouble(match[1].str());
        const auto global = parseFiniteDouble(match[2].str());
        const auto cumulative = parseFiniteDouble(match[3].str());
        if (!local || !global || !cumulative) return;
        data_.continuity.push_back({*data_.current_time, *local, *global, *cumulative});
        trimHistory();
    }
}

void SolverLogMonitor::trimHistory()
{
    if (data_.residuals.size() > maxHistorySamples) {
        data_.residuals.erase(data_.residuals.begin(),
            data_.residuals.begin() + static_cast<std::ptrdiff_t>(data_.residuals.size() - maxHistorySamples));
    }
    if (data_.continuity.size() > maxHistorySamples) {
        data_.continuity.erase(data_.continuity.begin(),
            data_.continuity.begin() + static_cast<std::ptrdiff_t>(data_.continuity.size() - maxHistorySamples));
    }
    if (data_.courant.size() > maxHistorySamples) {
        data_.courant.erase(data_.courant.begin(),
            data_.courant.begin() + static_cast<std::ptrdiff_t>(data_.courant.size() - maxHistorySamples));
    }
}

PostProcessingMonitoringData readOpenFoamPostProcessing(
    const std::filesystem::path& caseDirectory,
    const PostProcessingMonitoringReadLimits& limits)
{
    PostProcessingMonitoringData result;
    try {
    if (caseDirectory.empty() || limits.max_files == 0U || limits.max_bytes_per_file == 0U
        || limits.max_total_bytes == 0U || limits.max_samples_per_file == 0U) {
        result.warnings.emplace_back("Post-processing scan was skipped because its path or read limits are invalid.");
        return result;
    }

    const auto root = caseDirectory / "postProcessing";
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error) return result;
    error.clear();
    if (std::filesystem::is_symlink(root, error) || error) return result;

    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    if (error) {
        result.warnings.emplace_back("Unable to enumerate the postProcessing directory.");
        return result;
    }

    std::size_t totalBytesRead = 0U;
    for (; iterator != end; iterator.increment(error)) {
        if (error) {
            error.clear();
            continue;
        }
        const auto entry = *iterator;
        if (entry.is_symlink(error)) {
            if (entry.is_directory(error)) iterator.disable_recursion_pending();
            error.clear();
            continue;
        }
        if (entry.is_directory(error)) {
            if (iterator.depth() > 5) iterator.disable_recursion_pending();
            error.clear();
            continue;
        }
        if (!entry.is_regular_file(error)) {
            error.clear();
            continue;
        }
        error.clear();
        if (lower(entry.path().extension().u8string()) != ".dat") continue;
        if (result.files_scanned >= limits.max_files) {
            result.scan_limit_reached = true;
            break;
        }
        ++result.files_scanned;

        const auto fileSize = entry.file_size(error);
        if (error) {
            error.clear();
            continue;
        }
        if (fileSize == 0U || fileSize > limits.max_bytes_per_file) {
            result.warnings.push_back("Skipped post-processing file outside the per-file size limit: "
                                      + entry.path().filename().u8string());
            continue;
        }
        if (fileSize > limits.max_total_bytes - std::min(totalBytesRead, limits.max_total_bytes)) {
            result.scan_limit_reached = true;
            break;
        }
        totalBytesRead += static_cast<std::size_t>(fileSize);
        std::ifstream input(entry.path(), std::ios::binary);
        if (!input) {
            result.warnings.push_back("Unable to read post-processing file: "
                                      + entry.path().filename().u8string());
            continue;
        }
        std::string fileContents(static_cast<std::size_t>(fileSize), '\0');
        input.read(fileContents.data(), static_cast<std::streamsize>(fileContents.size()));
        const auto bytesRead = input.gcount();
        if (bytesRead <= 0) continue;
        fileContents.resize(static_cast<std::size_t>(bytesRead));

        const NumericTable table = parseNumericTable(fileContents, limits.max_samples_per_file);
        if (table.header.empty() || table.rows.empty()) continue;
        const std::string objectName = objectNameFor(entry.path(), root);
        const std::string filename = lower(entry.path().filename().u8string());
        const bool forceTable = filename.find("coefficient") != std::string::npos
            || (findColumn(table.header, {"cd"}).has_value()
                && findColumn(table.header, {"cl"}).has_value());
        if (forceTable) {
            appendForceTable(table, objectName, result.force_coefficients);
            continue;
        }
        appendBoundaryFlowTable(table, objectName, entry.path(), result.boundary_flows);
    }

    std::sort(result.force_coefficients.begin(), result.force_coefficients.end(),
        [](const ForceCoefficientSample& left, const ForceCoefficientSample& right) {
            if (left.function_object != right.function_object) return left.function_object < right.function_object;
            return left.time < right.time;
        });
    std::sort(result.boundary_flows.begin(), result.boundary_flows.end(),
        [](const BoundaryFlowSample& left, const BoundaryFlowSample& right) {
            if (left.patch != right.patch) return left.patch < right.patch;
            return left.time < right.time;
        });
    if (result.scan_limit_reached) {
        result.warnings.emplace_back("Post-processing scan reached a configured file or byte limit; some series may be missing.");
    }
    return result;
    } catch (const std::exception& exception) {
        result.warnings.emplace_back(std::string("Post-processing scan failed: ") + exception.what());
        return result;
    } catch (...) {
        result.warnings.emplace_back("Post-processing scan failed due to an unknown filesystem or parsing error.");
        return result;
    }
}

std::optional<BoundaryFluxSummary> summarizeLatestBoundaryFlux(
    const std::vector<BoundaryFlowSample>& samples) noexcept
{
    try {
        if (samples.size() < 2U) return std::nullopt;
        std::map<std::string, BoundaryFlowSample> latestByPatch;
        for (const auto& sample : samples) {
            if (sample.patch.empty() || !std::isfinite(sample.time) || !std::isfinite(sample.value)) continue;
            const auto found = latestByPatch.find(sample.patch);
            if (found == latestByPatch.end() || sample.time > found->second.time) {
                latestByPatch[sample.patch] = sample;
            }
        }
        if (latestByPatch.size() < 2U) return std::nullopt;

        double commonTime = 0.0;
        bool first = true;
        bool hasInlet = false;
        bool hasOutlet = false;
        std::optional<BoundaryFlowKind> commonKind;
        for (const auto& entry : latestByPatch) {
            const std::string name = lower(entry.first);
            hasInlet = hasInlet || name.find("inlet") != std::string::npos;
            hasOutlet = hasOutlet || name.find("outlet") != std::string::npos;
            if (first || entry.second.time > commonTime) commonTime = entry.second.time;
            first = false;
            if (!commonKind) commonKind = entry.second.kind;
            else if (*commonKind != entry.second.kind) return std::nullopt;
        }
        if (!hasInlet || !hasOutlet || !commonKind) return std::nullopt;

        BoundaryFluxSummary summary;
        summary.time = commonTime;
        summary.kind = *commonKind;
        const double timeTolerance = 1e-8 * std::max(1.0, std::abs(commonTime));
        for (const auto& entry : latestByPatch) {
            if (std::abs(entry.second.time - commonTime) > timeTolerance) return std::nullopt;
            summary.net_flux += entry.second.value;
            summary.sum_absolute_flux += std::abs(entry.second.value);
            ++summary.patch_count;
        }
        if (summary.patch_count < 2U || summary.sum_absolute_flux <= 0.0) return std::nullopt;
        summary.relative_imbalance = std::abs(summary.net_flux) / summary.sum_absolute_flux;
        if (!std::isfinite(summary.relative_imbalance)) return std::nullopt;
        return summary;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace cfdworkbench::openfoam
