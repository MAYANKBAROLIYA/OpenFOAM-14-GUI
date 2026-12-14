#include "core/workspace_assets.h"

#include "core/project_store.h"

#include <algorithm>
#include <array>
#include <system_error>

namespace cfdworkbench::core {
namespace {

constexpr std::array<const char*, 6> allowedProjectFolders = {
    "geometry", "mesh", "case", "results", "logs", "autosave"
};

bool isPathWithin(const std::filesystem::path& root,
                  const std::filesystem::path& candidate)
{
    const auto relative = candidate.lexically_normal().lexically_relative(root.lexically_normal());
    if (relative.empty() || relative == "." || relative.is_absolute()) return false;
    for (const auto& component : relative) {
        if (component == "..") return false;
    }
    return true;
}

void validateRelativeReference(const std::string& reference)
{
    if (reference.empty()) return;
    // References written by the Workbench use generic '/' separators. Reject
    // Windows separators and drive/ADS syntax on every platform, not only when
    // parsing the path on Windows.
    if (reference.find('\\') != std::string::npos
        || reference.find(':') != std::string::npos) {
        throw ProjectError("Project workspace reference contains a non-portable path separator or drive syntax.");
    }
    const auto relative = std::filesystem::u8path(reference);
    if (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) {
        throw ProjectError("Project workspace reference must be project-relative.");
    }
    for (const auto& component : relative) {
        if (component == ".." || component == ".") {
            throw ProjectError("Project workspace reference contains an unsafe path component.");
        }
    }
}

std::filesystem::path uniqueAssetDestination(const std::filesystem::path& directory,
                                             const std::filesystem::path& source,
                                             bool isDirectory)
{
    const auto original = directory / source.filename();
    if (!std::filesystem::exists(original)) return original;

    std::error_code equivalentError;
    if (std::filesystem::equivalent(original, source, equivalentError) && !equivalentError) {
        return original;
    }

    const std::string stem = source.stem().u8string();
    const std::string extension = isDirectory ? std::string{} : source.extension().u8string();
    for (unsigned int suffix = 2; suffix < 10000; ++suffix) {
        const auto name = stem + "_" + std::to_string(suffix) + extension;
        const auto candidate = directory / std::filesystem::u8path(name);
        if (!std::filesystem::exists(candidate)) return candidate;
    }
    throw ProjectError("Could not create a unique project asset filename.");
}

void rejectDirectorySymlinks(const std::filesystem::path& source)
{
    std::error_code error;
    std::filesystem::recursive_directory_iterator iterator(source, error);
    const std::filesystem::recursive_directory_iterator end;
    if (error) throw ProjectError("Cannot inspect project asset directory: " + error.message());
    while (iterator != end) {
        const auto entryPath = iterator->path();
        const auto status = iterator->symlink_status(error);
        if (error) throw ProjectError("Cannot inspect project asset entry: " + error.message());
        if (std::filesystem::is_symlink(status)) {
            throw ProjectError("Project directory assets cannot contain symbolic links: "
                               + entryPath.u8string());
        }
        iterator.increment(error);
        if (error) throw ProjectError("Cannot inspect project asset directory: " + error.message());
    }
}

} // namespace

std::filesystem::path copyWorkspaceAssetIntoProject(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& source,
    const std::string& projectFolder,
    bool directoryAsset)
{
    if (source.empty()) throw ProjectError("Cannot persist an empty project asset path.");
    if (std::find_if(allowedProjectFolders.begin(), allowedProjectFolders.end(),
            [&](const char* folder) { return projectFolder == folder; }) == allowedProjectFolders.end()) {
        throw ProjectError("Unsupported project asset folder: " + projectFolder);
    }

    std::error_code error;
    const auto canonicalRoot = std::filesystem::canonical(projectRoot, error);
    if (error || !std::filesystem::is_directory(canonicalRoot)) {
        throw ProjectError("Project root does not exist or is not a directory: " + projectRoot.u8string());
    }
    const auto absoluteSource = std::filesystem::absolute(source, error).lexically_normal();
    if (error || !std::filesystem::exists(absoluteSource)) {
        throw ProjectError("The selected project asset does not exist: " + source.u8string());
    }
    if (directoryAsset ? !std::filesystem::is_directory(absoluteSource)
                       : !std::filesystem::is_regular_file(absoluteSource)) {
        throw ProjectError("The selected project asset has an unexpected filesystem type: "
                           + absoluteSource.u8string());
    }

    const auto canonicalSource = std::filesystem::canonical(absoluteSource, error);
    if (error) throw ProjectError("Cannot resolve selected project asset: " + error.message());
    if (isPathWithin(canonicalRoot, canonicalSource)) return canonicalSource;

    if (directoryAsset) rejectDirectorySymlinks(canonicalSource);

    const auto targetDirectory = canonicalRoot / std::filesystem::u8path(projectFolder);
    std::filesystem::create_directories(targetDirectory, error);
    if (error) {
        throw ProjectError("Cannot create project asset directory: " + error.message());
    }
    const auto canonicalTargetDirectory = std::filesystem::canonical(targetDirectory, error);
    if (error || !isPathWithin(canonicalRoot, canonicalTargetDirectory)) {
        throw ProjectError("Project asset directory resolves outside the project root.");
    }

    const auto destination = uniqueAssetDestination(canonicalTargetDirectory, canonicalSource, directoryAsset);
    if (directoryAsset) {
        std::filesystem::copy(canonicalSource, destination,
                              std::filesystem::copy_options::recursive, error);
    } else {
        std::filesystem::copy_file(canonicalSource, destination,
                                   std::filesystem::copy_options::none, error);
    }
    if (error) {
        const std::string message = error.message();
        std::error_code cleanupError;
        std::filesystem::remove_all(destination, cleanupError);
        throw ProjectError("Cannot copy asset into project: " + message);
    }

    const auto canonicalDestination = std::filesystem::canonical(destination, error);
    if (error || !isPathWithin(canonicalRoot, canonicalDestination)) {
        throw ProjectError("Copied project asset does not resolve inside the project root.");
    }
    return canonicalDestination;
}

std::string makeWorkspaceAssetReference(const std::filesystem::path& projectRoot,
                                        const std::filesystem::path& asset)
{
    std::error_code error;
    const auto root = std::filesystem::canonical(projectRoot, error);
    if (error) throw ProjectError("Cannot resolve project root: " + error.message());
    const auto canonicalAsset = std::filesystem::canonical(asset, error);
    if (error) throw ProjectError("Cannot resolve project asset: " + error.message());
    if (!isPathWithin(root, canonicalAsset)) {
        throw ProjectError("Project assets must be stored inside the project directory.");
    }
    const auto reference = canonicalAsset.lexically_relative(root).generic_u8string();
    validateRelativeReference(reference);
    return reference;
}

std::filesystem::path resolveWorkspaceAssetReference(const std::filesystem::path& projectRoot,
                                                     const std::string& reference)
{
    if (reference.empty()) return {};
    validateRelativeReference(reference);
    std::error_code error;
    const auto root = std::filesystem::canonical(projectRoot, error);
    if (error) throw ProjectError("Cannot resolve project root: " + error.message());
    const auto candidate = std::filesystem::canonical(root / std::filesystem::u8path(reference), error);
    if (error) throw ProjectError("Cannot resolve project asset reference: " + error.message());
    if (!isPathWithin(root, candidate)) {
        throw ProjectError("Project asset reference resolves outside the project directory.");
    }
    return candidate;
}

} // namespace cfdworkbench::core
