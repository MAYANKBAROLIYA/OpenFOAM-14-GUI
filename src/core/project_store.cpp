#include "core/project_store.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <map>
#include <random>
#include <sstream>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace cfdworkbench::core {
namespace {

constexpr std::array<const char*, 6> project_directories = {
    "geometry", "mesh", "case", "results", "logs", "autosave"
};

std::string utcNow()
{
    const auto now = std::chrono::system_clock::now();
    const std::time_t time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &time);
#else
    gmtime_r(&time, &utc);
#endif
    std::ostringstream output;
    output << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return output.str();
}

std::string createId()
{
    std::random_device random;
    std::mt19937_64 generator(random());
    std::uniform_int_distribution<unsigned long long> distribution;
    std::ostringstream output;
    output << std::hex << std::setfill('0')
           << std::setw(16) << distribution(generator)
           << std::setw(16) << distribution(generator);
    return output.str();
}

std::string escapeValue(const std::string& value)
{
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character : value) {
        switch (character) {
        case '\\': escaped += "\\\\"; break;
        case '\n': escaped += "\\n"; break;
        case '\r': escaped += "\\r"; break;
        default: escaped += character; break;
        }
    }
    return escaped;
}

std::string unescapeValue(const std::string& value, const std::filesystem::path& source)
{
    std::string decoded;
    decoded.reserve(value.size());
    bool escaped = false;
    for (const char character : value) {
        if (!escaped) {
            if (character == '\\') {
                escaped = true;
            } else {
                decoded += character;
            }
            continue;
        }

        switch (character) {
        case '\\': decoded += '\\'; break;
        case 'n': decoded += '\n'; break;
        case 'r': decoded += '\r'; break;
        default:
            throw ProjectError("Invalid escape sequence in project file: " + source.u8string());
        }
        escaped = false;
    }
    if (escaped) {
        throw ProjectError("Project file ends with an incomplete escape sequence: " + source.u8string());
    }
    return decoded;
}

void validateRelativeReference(const std::string& value, const char* field)
{
    if (value.empty()) return;
    // Project references are serialized with generic '/' separators. Reject
    // backslashes explicitly as well so a Windows traversal such as '..\\x'
    // is not treated as an ordinary filename when this file is inspected on
    // POSIX, and reject drive/ADS syntax consistently across platforms.
    if (value.find('\\') != std::string::npos || value.find(':') != std::string::npos) {
        throw ProjectError(std::string("Project workspace reference '") + field
                           + "' contains a non-portable path separator or drive syntax.");
    }
    const auto reference = std::filesystem::u8path(value);
    if (reference.is_absolute() || reference.has_root_name() || reference.has_root_directory()) {
        throw ProjectError(std::string("Project workspace reference '") + field
                           + "' must be project-relative.");
    }
    for (const auto& component : reference) {
        if (component == ".." || component == ".") {
            throw ProjectError(std::string("Project workspace reference '") + field
                               + "' contains an unsafe path component.");
        }
    }
}

void validateWorkspaceMetadata(const ProjectMetadata& metadata)
{
    validateRelativeReference(metadata.geometry_asset, "geometry_asset");
    validateRelativeReference(metadata.mesh_asset, "mesh_asset");
    validateRelativeReference(metadata.mesh_workspace, "mesh_workspace");
    validateRelativeReference(metadata.physics_case, "physics_case");
    validateRelativeReference(metadata.active_case, "active_case");
    if ((!metadata.geometry_asset.empty()) != (!metadata.geometry_kind.empty())) {
        throw ProjectError("geometry_asset and geometry_kind must either both be set or both be empty.");
    }
    if (!metadata.geometry_kind.empty() && metadata.geometry_kind != "cad"
        && metadata.geometry_kind != "gmsh-script") {
        throw ProjectError("Unsupported geometry_kind in project workspace metadata.");
    }
    if ((!metadata.mesh_asset.empty()) != (!metadata.mesh_kind.empty())) {
        throw ProjectError("mesh_asset and mesh_kind must either both be set or both be empty.");
    }
    if (!metadata.mesh_kind.empty() && metadata.mesh_kind != "gmsh22"
        && metadata.mesh_kind != "gmsh41" && metadata.mesh_kind != "openfoam-polyMesh") {
        throw ProjectError("Unsupported mesh_kind in project workspace metadata.");
    }
}

std::string serialize(const ProjectMetadata& metadata)
{
    validateWorkspaceMetadata(metadata);
    std::ostringstream output;
    output << "# CFD Workbench project file. UTF-8 text; do not edit while the application is open.\n";
    output << "format_version=" << current_project_format_version << '\n';
    output << "project_id=" << escapeValue(metadata.id) << '\n';
    output << "name=" << escapeValue(metadata.name) << '\n';
    output << "description=" << escapeValue(metadata.description) << '\n';
    output << "created_utc=" << escapeValue(metadata.created_utc) << '\n';
    output << "modified_utc=" << escapeValue(metadata.modified_utc) << '\n';
    output << "geometry_asset=" << escapeValue(metadata.geometry_asset) << '\n';
    output << "geometry_kind=" << escapeValue(metadata.geometry_kind) << '\n';
    output << "mesh_asset=" << escapeValue(metadata.mesh_asset) << '\n';
    output << "mesh_kind=" << escapeValue(metadata.mesh_kind) << '\n';
    output << "mesh_workspace=" << escapeValue(metadata.mesh_workspace) << '\n';
    output << "physics_case=" << escapeValue(metadata.physics_case) << '\n';
    output << "active_case=" << escapeValue(metadata.active_case) << '\n';
    output << "physics_summary=" << escapeValue(metadata.physics_summary) << '\n';
    output << "engineering_model=" << escapeValue(metadata.engineering_model) << '\n';
    output << "simulation_setup=" << escapeValue(metadata.simulation_setup) << '\n';
    output << "physics_model=" << escapeValue(metadata.physics_model) << '\n';
    output << "vof_model_setup=" << escapeValue(metadata.vof_model_setup) << '\n';
    output << "eulerian_model_setup=" << escapeValue(metadata.eulerian_model_setup) << '\n';
    output << "multiphase_model_setup=" << escapeValue(metadata.multiphase_model_setup) << '\n';
    for (const char* directory : project_directories) {
        output << directory << "_dir=" << directory << '\n';
    }
    return output.str();
}

ProjectMetadata parse(const std::filesystem::path& source)
{
    std::ifstream input(source, std::ios::binary);
    if (!input) {
        throw ProjectError("Cannot open project configuration file: " + source.u8string());
    }

    std::map<std::string, std::string> values;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#') {
            continue;
        }
        const auto separator = line.find('=');
        if (separator == std::string::npos || separator == 0) {
            throw ProjectError("Malformed project configuration at line "
                               + std::to_string(line_number) + ": " + source.u8string());
        }
        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        if (!values.emplace(key, value).second) {
            throw ProjectError("Duplicate project configuration key '" + key
                               + "' in " + source.u8string());
        }
    }
    if (input.bad()) {
        throw ProjectError("Failed while reading project configuration file: " + source.u8string());
    }

    const auto version = values.find("format_version");
    if (version == values.end()) {
        throw ProjectError("Project configuration is missing format_version: " + source.u8string());
    }
    int parsed_version = 0;
    try {
        std::size_t consumed = 0;
        parsed_version = std::stoi(version->second, &consumed);
        if (consumed != version->second.size()) {
            throw std::invalid_argument("trailing characters");
        }
    } catch (const std::exception&) {
        throw ProjectError("Invalid project format_version in " + source.u8string());
    }
    if (parsed_version != current_project_format_version) {
        throw ProjectError("Unsupported project format version " + std::to_string(parsed_version)
                           + "; this application supports version "
                           + std::to_string(current_project_format_version) + ".");
    }

    auto required = [&](const std::string& key) -> std::string {
        const auto found = values.find(key);
        if (found == values.end()) {
            throw ProjectError("Project configuration is missing required key '" + key
                               + "': " + source.u8string());
        }
        return unescapeValue(found->second, source);
    };

    ProjectMetadata metadata;
    metadata.id = required("project_id");
    metadata.name = required("name");
    metadata.description = required("description");
    metadata.created_utc = required("created_utc");
    metadata.modified_utc = required("modified_utc");

    auto optional = [&](const std::string& key) -> std::string {
        const auto found = values.find(key);
        return found == values.end() ? std::string{} : unescapeValue(found->second, source);
    };
    metadata.geometry_asset = optional("geometry_asset");
    metadata.geometry_kind = optional("geometry_kind");
    metadata.mesh_asset = optional("mesh_asset");
    metadata.mesh_kind = optional("mesh_kind");
    metadata.mesh_workspace = optional("mesh_workspace");
    metadata.physics_case = optional("physics_case");
    metadata.active_case = optional("active_case");
    metadata.physics_summary = optional("physics_summary");
    metadata.engineering_model = optional("engineering_model");
    metadata.simulation_setup = optional("simulation_setup");
    metadata.physics_model = optional("physics_model");
    metadata.vof_model_setup = optional("vof_model_setup");
    metadata.eulerian_model_setup = optional("eulerian_model_setup");
    metadata.multiphase_model_setup = optional("multiphase_model_setup");

    try {
        validateWorkspaceMetadata(metadata);
    } catch (const ProjectError& error) {
        throw ProjectError(std::string(error.what()) + " Source: " + source.u8string());
    }

    if (metadata.id.empty() || metadata.name.empty()
        || metadata.created_utc.empty() || metadata.modified_utc.empty()) {
        throw ProjectError("Project configuration contains empty required metadata: " + source.u8string());
    }
    std::string name_error;
    if (!ProjectStore::isValidProjectName(metadata.name, &name_error)) {
        throw ProjectError("Invalid project name in configuration: " + name_error);
    }

    // Directory values are deliberately fixed to known, project-relative names.
    // This prevents a modified project file from redirecting project operations
    // outside the project root (for example via '..').
    for (const char* directory : project_directories) {
        const std::string key = std::string(directory) + "_dir";
        const auto found = values.find(key);
        if (found == values.end() || found->second != directory) {
            throw ProjectError("Invalid or missing project directory definition '" + key
                               + "' in " + source.u8string());
        }
    }

    return metadata;
}

void writeAtomically(const std::filesystem::path& destination, const std::string& content)
{
    auto temporary = destination;
    temporary += ".tmp";

    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            throw ProjectError("Cannot create temporary project file: " + temporary.u8string());
        }
        output.write(content.data(), static_cast<std::streamsize>(content.size()));
        output.flush();
        if (!output) {
            output.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw ProjectError("Failed writing project file: " + temporary.u8string());
        }
    }

#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const auto error = GetLastError();
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw ProjectError("Cannot replace project file (Windows error "
                           + std::to_string(error) + "): " + destination.u8string());
    }
#else
    std::error_code error;
    std::filesystem::rename(temporary, destination, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw ProjectError("Cannot replace project file: " + destination.u8string()
                           + " (" + error.message() + ")");
    }
#endif
}

void ensureProjectDirectories(const std::filesystem::path& root,
                              std::vector<std::string>* warnings)
{
    for (const char* directory : project_directories) {
        const auto path = root / directory;
        std::error_code error;
        if (!std::filesystem::exists(path, error)) {
            std::filesystem::create_directories(path, error);
            if (error) {
                throw ProjectError("Cannot create required project directory '" + path.u8string()
                                   + "': " + error.message());
            }
            if (warnings != nullptr) {
                warnings->push_back(std::string("Missing project directory was recreated: ") + directory);
            }
        } else if (!std::filesystem::is_directory(path, error) || error) {
            throw ProjectError("A required project path is not a directory: " + path.u8string());
        }
    }
}

} // namespace

std::filesystem::path ProjectStore::configurationPath(const std::filesystem::path& project_directory)
{
    return project_directory / "project.cfdw";
}

std::filesystem::path ProjectStore::autosavePath(const std::filesystem::path& project_directory)
{
    return project_directory / "project.autosave.cfdw";
}

bool ProjectStore::isValidProjectName(const std::string& name, std::string* reason)
{
    auto fail = [&](const std::string& message) {
        if (reason != nullptr) {
            *reason = message;
        }
        return false;
    };

    if (name.empty()) {
        return fail("Project name cannot be empty.");
    }
    if (name.size() > 100) {
        return fail("Project name must be 100 UTF-8 bytes or fewer.");
    }
    if (name == "." || name == "..") {
        return fail("Project name cannot be '.' or '..'.");
    }
    if (name.back() == ' ' || name.back() == '.') {
        return fail("Project name cannot end with a space or period.");
    }
    for (const unsigned char character : name) {
        if (character < 32 || character == 127
            || character == '<' || character == '>' || character == ':'
            || character == '"' || character == '/' || character == '\\'
            || character == '|' || character == '?' || character == '*') {
            return fail("Project name contains a character that is not valid in a Windows folder name.");
        }
    }

    std::string stem = name.substr(0, name.find('.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL") {
        return fail("Project name uses a reserved Windows device name.");
    }
    if (stem.size() == 4 && (stem.rfind("COM", 0) == 0 || stem.rfind("LPT", 0) == 0)
        && stem[3] >= '1' && stem[3] <= '9') {
        return fail("Project name uses a reserved Windows device name.");
    }

    if (reason != nullptr) {
        reason->clear();
    }
    return true;
}

Project ProjectStore::create(const std::filesystem::path& project_directory,
                             std::string name,
                             std::string description) const
{
    std::string validation_error;
    if (!isValidProjectName(name, &validation_error)) {
        throw ProjectError(validation_error);
    }
    if (project_directory.empty()) {
        throw ProjectError("Project directory cannot be empty.");
    }

    const auto root = std::filesystem::absolute(project_directory).lexically_normal();
    std::error_code error;
    if (std::filesystem::exists(root, error)) {
        throw ProjectError("The selected project directory already exists. Choose another location: "
                           + root.u8string());
    }
    if (error) {
        throw ProjectError("Cannot inspect project directory: " + error.message());
    }

    bool root_created = false;
    try {
        std::filesystem::create_directories(root, error);
        if (error) {
            throw ProjectError("Cannot create project directory '" + root.u8string()
                               + "': " + error.message());
        }
        root_created = true;
        ensureProjectDirectories(root, nullptr);

        Project project;
        project.directory = root;
        project.configuration_file = configurationPath(root);
        project.metadata.id = createId();
        project.metadata.name = std::move(name);
        project.metadata.description = std::move(description);
        project.metadata.created_utc = utcNow();
        project.metadata.modified_utc = project.metadata.created_utc;
        writeAtomically(project.configuration_file, serialize(project.metadata));
        return project;
    } catch (...) {
        if (root_created) {
            std::error_code cleanup_error;
            std::filesystem::remove_all(root, cleanup_error);
        }
        throw;
    }
}

ProjectOpenResult ProjectStore::open(const std::filesystem::path& configuration_file) const
{
    if (configuration_file.empty()) {
        throw ProjectError("Project configuration path cannot be empty.");
    }

    const auto config = std::filesystem::absolute(configuration_file).lexically_normal();
    if (config.filename() != std::filesystem::path("project.cfdw")) {
        throw ProjectError("A CFD Workbench project configuration must be named project.cfdw: "
                           + config.u8string());
    }
    std::error_code error;
    if (!std::filesystem::exists(config, error) || error
        || !std::filesystem::is_regular_file(config, error) || error) {
        throw ProjectError("Project configuration file does not exist or is not a regular file: "
                           + config.u8string());
    }

    ProjectOpenResult result;
    result.project.directory = config.parent_path();
    result.project.configuration_file = config;
    result.project.metadata = parse(config);
    ensureProjectDirectories(result.project.directory, &result.warnings);
    result.recovery_available = hasRecoverableAutosave(result.project);
    return result;
}

void ProjectStore::save(Project& project) const
{
    if (project.directory.empty() || project.configuration_file.empty()) {
        throw ProjectError("Cannot save a project without a valid project directory.");
    }
    if (project.configuration_file.lexically_normal()
        != configurationPath(project.directory).lexically_normal()) {
        throw ProjectError("Project configuration path does not match the required project.cfdw location.");
    }
    if (!std::filesystem::is_directory(project.directory)) {
        throw ProjectError("Project directory is missing: " + project.directory.u8string());
    }
    std::string validation_error;
    if (!isValidProjectName(project.metadata.name, &validation_error)) {
        throw ProjectError(validation_error);
    }

    project.metadata.modified_utc = utcNow();
    writeAtomically(project.configuration_file, serialize(project.metadata));
    project.dirty = false;
    discardAutosave(project);
}

void ProjectStore::saveAutosave(const Project& project) const
{
    if (project.directory.empty() || project.configuration_file.lexically_normal()
        != configurationPath(project.directory).lexically_normal()) {
        throw ProjectError("Cannot autosave a project with an invalid configuration path.");
    }
    if (!std::filesystem::is_directory(project.directory)) {
        throw ProjectError("Cannot autosave because the project directory is unavailable.");
    }
    std::string validation_error;
    if (!isValidProjectName(project.metadata.name, &validation_error)) {
        throw ProjectError(validation_error);
    }
    ProjectMetadata snapshot = project.metadata;
    snapshot.modified_utc = utcNow();
    writeAtomically(autosavePath(project.directory), serialize(snapshot));
}

bool ProjectStore::hasRecoverableAutosave(const Project& project) const
{
    const auto autosave = autosavePath(project.directory);
    std::error_code error;
    if (!std::filesystem::exists(autosave, error) || error
        || !std::filesystem::is_regular_file(autosave, error) || error) {
        return false;
    }
    try {
        const auto metadata = parse(autosave);
        return metadata.id == project.metadata.id;
    } catch (const ProjectError&) {
        return false;
    }
}

bool ProjectStore::recoverAutosave(Project& project) const
{
    if (!hasRecoverableAutosave(project)) {
        return false;
    }
    const auto recovered = parse(autosavePath(project.directory));
    if (recovered.id != project.metadata.id) {
        return false;
    }
    project.metadata = recovered;
    project.dirty = false;
    save(project);
    return true;
}

void ProjectStore::discardAutosave(const Project& project) const
{
    if (project.directory.empty()) {
        return;
    }
    std::error_code error;
    std::filesystem::remove(autosavePath(project.directory), error);
    if (error) {
        throw ProjectError("Cannot remove project autosave file: " + error.message());
    }
}

} // namespace cfdworkbench::core
