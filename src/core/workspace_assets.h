#pragma once

#include <filesystem>
#include <string>

namespace cfdworkbench::core {

// Copy a user-selected file or directory into one of the standard project
// asset folders. Directory copies reject symbolic links to avoid bringing
// references to content outside the project into a saved project tree.
std::filesystem::path copyWorkspaceAssetIntoProject(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& source,
    const std::string& projectFolder,
    bool directoryAsset = false);

// Return a portable, project-relative reference for an existing asset.
std::string makeWorkspaceAssetReference(
    const std::filesystem::path& projectRoot,
    const std::filesystem::path& asset);

// Resolve a stored project-relative reference after canonical path-containment
// validation. Missing assets and paths escaping the project root are rejected.
std::filesystem::path resolveWorkspaceAssetReference(
    const std::filesystem::path& projectRoot,
    const std::string& reference);

} // namespace cfdworkbench::core
