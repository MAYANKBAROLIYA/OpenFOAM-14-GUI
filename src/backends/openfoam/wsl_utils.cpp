#include "backends/openfoam/wsl_utils.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace cfdworkbench::openfoam {
namespace {

void appendUtf8(std::string& output, unsigned int codepoint)
{
    if (codepoint <= 0x7FU) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7FFU) {
        output.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    } else if (codepoint <= 0xFFFFU) {
        output.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    } else {
        output.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        output.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
    }
}

std::string trim(std::string value)
{
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return std::isspace(ch) != 0;
    }).base();
    if (first >= last) {
        return {};
    }
    return std::string(first, last);
}

bool startsWithInsensitive(std::string_view value, std::string_view prefix)
{
    if (value.size() < prefix.size()) {
        return false;
    }
    for (std::size_t index = 0; index < prefix.size(); ++index) {
        if (std::tolower(static_cast<unsigned char>(value[index]))
            != std::tolower(static_cast<unsigned char>(prefix[index]))) {
            return false;
        }
    }
    return true;
}

std::string normalizeSlashes(std::string value, char slash)
{
    for (char& ch : value) {
        if (ch == '/' || ch == '\\') {
            ch = slash;
        }
    }
    return value;
}

std::vector<std::string> splitPath(std::string_view value, char separator)
{
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= value.size()) {
        const auto end = value.find(separator, start);
        const auto length = end == std::string_view::npos ? value.size() - start : end - start;
        if (length > 0) {
            parts.emplace_back(value.substr(start, length));
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return parts;
}

std::string joinTail(const std::vector<std::string>& parts, std::size_t start, char separator)
{
    std::string result;
    for (std::size_t index = start; index < parts.size(); ++index) {
        if (!result.empty()) {
            result.push_back(separator);
        }
        result += parts[index];
    }
    return result;
}

void validateDistribution(std::string_view distribution)
{
    const bool safe = !distribution.empty() && distribution.front() != '-'
        && std::all_of(distribution.begin(), distribution.end(), [](unsigned char ch) {
            return std::isalnum(ch) != 0 || ch == '_' || ch == '-' || ch == '.';
        });
    if (!safe) {
        throw std::invalid_argument("A valid WSL distribution name is required.");
    }
}

} // namespace

bool WslDistribution::isUbuntu() const
{
    return startsWithInsensitive(name, "ubuntu");
}

std::string normalizeWslOutput(std::string_view bytes)
{
    bool looksUtf16 = bytes.size() >= 2 && (bytes.size() % 2U == 0U);
    std::size_t oddNuls = 0;
    std::size_t evenNuls = 0;
    for (std::size_t index = 0; index < bytes.size(); ++index) {
        if (bytes[index] == '\0') {
            (index % 2U == 0U ? evenNuls : oddNuls)++;
        }
    }
    looksUtf16 = looksUtf16 && (oddNuls > 0U || (bytes.size() > 8U && evenNuls > bytes.size() / 4U));

    std::string result;
    if (looksUtf16) {
        std::size_t index = 0;
        if (bytes.size() >= 2
            && static_cast<unsigned char>(bytes[0]) == 0xFFU
            && static_cast<unsigned char>(bytes[1]) == 0xFEU) {
            index = 2;
        }
        while (index + 1 < bytes.size()) {
            unsigned int codepoint = static_cast<unsigned char>(bytes[index])
                                     | (static_cast<unsigned int>(static_cast<unsigned char>(bytes[index + 1])) << 8U);
            index += 2;
            if (codepoint == 0U) {
                continue;
            }
            if (codepoint >= 0xD800U && codepoint <= 0xDBFFU && index + 1 < bytes.size()) {
                const unsigned int low = static_cast<unsigned char>(bytes[index])
                                         | (static_cast<unsigned int>(static_cast<unsigned char>(bytes[index + 1])) << 8U);
                if (low >= 0xDC00U && low <= 0xDFFFU) {
                    codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) + (low - 0xDC00U);
                    index += 2;
                } else {
                    codepoint = 0xFFFDU;
                }
            } else if (codepoint >= 0xDC00U && codepoint <= 0xDFFFU) {
                codepoint = 0xFFFDU;
            }
            appendUtf8(result, codepoint);
        }
    } else {
        result.assign(bytes.begin(), bytes.end());
        if (result.size() >= 3
            && static_cast<unsigned char>(result[0]) == 0xEFU
            && static_cast<unsigned char>(result[1]) == 0xBBU
            && static_cast<unsigned char>(result[2]) == 0xBFU) {
            result.erase(0, 3);
        }
    }

    std::string normalized;
    normalized.reserve(result.size());
    for (std::size_t index = 0; index < result.size(); ++index) {
        if (result[index] == '\r') {
            if (index + 1 < result.size() && result[index + 1] == '\n') {
                ++index;
            }
            normalized.push_back('\n');
        } else {
            normalized.push_back(result[index]);
        }
    }
    return normalized;
}

std::vector<WslDistribution> parseWslDistributionList(std::string_view output)
{
    const std::string normalized = normalizeWslOutput(output);
    std::istringstream lines(normalized);
    std::vector<WslDistribution> distributions;
    std::string line;
    while (std::getline(lines, line)) {
        line = trim(std::move(line));
        if (line.empty() || startsWithInsensitive(line, "name ")
            || startsWithInsensitive(line, "windows subsystem for linux")) {
            continue;
        }

        bool isDefault = false;
        if (!line.empty() && line.front() == '*') {
            isDefault = true;
            line = trim(line.substr(1));
        }
        std::istringstream tokens(line);
        WslDistribution item;
        std::string versionToken;
        if (!(tokens >> item.name >> item.state >> versionToken)) {
            continue;
        }
        try {
            item.version = std::stoi(versionToken);
        } catch (...) {
            continue;
        }
        if (item.version != 1 && item.version != 2) {
            continue;
        }
        if (isDefault) {
            item.state += " (default)";
        }
        distributions.push_back(std::move(item));
    }
    return distributions;
}

OpenFoamProbeResult parseOpenFoamProbe(std::string_view output)
{
    const std::string normalized = normalizeWslOutput(output);
    std::istringstream lines(normalized);
    OpenFoamProbeResult result;
    std::string line;
    constexpr std::string_view osIdPrefix = "__CFDW_OS_ID__=";
    constexpr std::string_view osNamePrefix = "__CFDW_OS_NAME__=";
    constexpr std::string_view versionPrefix = "__CFDW_OF_VERSION__=";
    constexpr std::string_view foamRunPrefix = "__CFDW_FOAMRUN__=";
    while (std::getline(lines, line)) {
        const auto assign = [&line](std::string_view prefix, std::string& target) {
            if (line.compare(0, prefix.size(), prefix) == 0) {
                target = trim(line.substr(prefix.size()));
                return true;
            }
            return false;
        };
        if (assign(osIdPrefix, result.os_id)
            || assign(osNamePrefix, result.os_pretty_name)
            || assign(versionPrefix, result.openfoam_version)
            || assign(foamRunPrefix, result.foam_run_path)) {
            continue;
        }
    }
    return result;
}

bool isSafeWslToken(std::string_view value) noexcept
{
    if (value.empty() || value.front() == '-') {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == '_' || ch == '-' || ch == '.' || ch == '/' || ch == '+';
    });
}

std::string windowsPathToWsl(std::string_view windows_path, std::string_view distribution)
{
    validateDistribution(distribution);
    if (windows_path.empty()) {
        throw std::invalid_argument("Windows path cannot be empty.");
    }
    const std::string normalized = normalizeSlashes(std::string(windows_path), '/');

    const std::string uncPrefix1 = "//wsl$/";
    const std::string uncPrefix2 = "//wsl.localhost/";
    std::string_view uncTail;
    if (startsWithInsensitive(normalized, uncPrefix1)) {
        uncTail = std::string_view(normalized).substr(uncPrefix1.size());
    } else if (startsWithInsensitive(normalized, uncPrefix2)) {
        uncTail = std::string_view(normalized).substr(uncPrefix2.size());
    }
    if (!uncTail.empty()) {
        const auto parts = splitPath(uncTail, '/');
        if (parts.size() < 2 || parts.front() != distribution) {
            throw std::invalid_argument("WSL UNC path does not match the selected distribution.");
        }
        return "/" + joinTail(parts, 1, '/');
    }

    if (normalized.size() < 3 || !std::isalpha(static_cast<unsigned char>(normalized[0]))
        || normalized[1] != ':' || normalized[2] != '/') {
        throw std::invalid_argument("Expected an absolute Windows drive path or a matching WSL UNC path.");
    }
    std::string result = "/mnt/";
    result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(normalized[0]))));
    if (normalized.size() > 3) {
        result += normalized.substr(2);
    }
    return result;
}

std::string wslPathToWindows(std::string_view wsl_path, std::string_view distribution)
{
    validateDistribution(distribution);
    if (wsl_path.empty() || wsl_path.front() != '/' || wsl_path.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("Expected an absolute WSL/Linux path.");
    }
    const auto parts = splitPath(wsl_path, '/');
    if (parts.size() >= 2 && parts[0] == "mnt" && parts[1].size() == 1
        && std::isalpha(static_cast<unsigned char>(parts[1][0]))) {
        std::string result;
        result.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(parts[1][0]))));
        result += ":\\";
        if (parts.size() > 2) {
            result += joinTail(parts, 2, '\\');
        }
        return result;
    }

    std::string result = "\\\\wsl.localhost\\";
    result += distribution;
    result.push_back('\\');
    if (!parts.empty()) {
        result += joinTail(parts, 0, '\\');
    }
    return result;
}

std::vector<std::string> buildWslLaunchArguments(const WslLaunchParameters& parameters)
{
    validateDistribution(parameters.distribution);
    if (!isSafeWslToken(parameters.program)) {
        throw std::invalid_argument("OpenFOAM command name contains unsupported characters.");
    }
    if (!parameters.bashrc_path.empty()
        && (parameters.bashrc_path.front() != '/' || parameters.bashrc_path.find('\0') != std::string::npos)) {
        throw std::invalid_argument("OpenFOAM bashrc path must be an absolute Linux path.");
    }
    if (!parameters.working_directory.empty()
        && (parameters.working_directory.front() != '/' || parameters.working_directory.find('\0') != std::string::npos)) {
        throw std::invalid_argument("WSL working directory must be an absolute Linux path.");
    }
    for (const auto& argument : parameters.arguments) {
        if (argument.find('\0') != std::string::npos) {
            throw std::invalid_argument("Command arguments cannot contain NUL characters.");
        }
    }

    static const std::string wrapper =
        "bashrc=$1; shift; workdir=$1; shift; "
        "if [ -n \"$bashrc\" ]; then "
        "if [ ! -r \"$bashrc\" ]; then echo \"OpenFOAM environment file not readable: $bashrc\" >&2; exit 73; fi; "
        ". \"$bashrc\" >/dev/null 2>&1 || exit 73; fi; "
        "if [ -n \"$workdir\" ]; then cd -- \"$workdir\" || exit 72; fi; "
        "exec \"$@\"";

    std::vector<std::string> result = {
        "-d", parameters.distribution,
        "--exec", "bash", "-c", wrapper,
        "cfdworkbench", parameters.bashrc_path, parameters.working_directory,
        parameters.program
    };
    result.insert(result.end(), parameters.arguments.begin(), parameters.arguments.end());
    return result;
}

std::vector<std::string> buildWslCaseUtilityLaunchArguments(
    const WslCaseUtilityLaunchParameters& parameters)
{
    validateDistribution(parameters.distribution);
    if (parameters.bashrc_path.empty() || parameters.bashrc_path.front() != '/'
        || parameters.bashrc_path.find('\0') != std::string::npos) {
        throw std::invalid_argument("OpenFOAM bashrc path must be an absolute Linux path.");
    }
    if (parameters.case_directory.empty() || parameters.case_directory.front() != '/'
        || parameters.case_directory.find('\0') != std::string::npos) {
        throw std::invalid_argument("OpenFOAM case directory must be an absolute Linux path.");
    }
    if (!isSafeWslToken(parameters.program)) {
        throw std::invalid_argument("OpenFOAM utility name contains unsupported characters.");
    }
    for (const auto& argument : parameters.arguments) {
        if (argument.find('\0') != std::string::npos) {
            throw std::invalid_argument("OpenFOAM utility arguments cannot contain NUL characters.");
        }
    }

    // Foundation 14's fileName::stripInvalid rejects whitespace in the
    // physical case path even when bash receives a correctly quoted path.
    // Use ext4 staging for those paths. Only generated utility outputs are
    // committed back; original geometry, fields and Workbench state are not
    // blindly replaced by a complete copy of the staged case.
    static const std::string wrapper = R"CFDW(
set -o pipefail
bashrc=$1
case_root=$2
program=$3
shift 3
if [ ! -r "$bashrc" ]; then
    echo "CFD Workbench: OpenFOAM bashrc is not readable: $bashrc" >&2
    exit 73
fi
. "$bashrc" >/dev/null 2>&1 || exit 73

stage_root=
run_dir=$case_root
case "$case_root" in
    *[[:space:]]*)
        stage_root=$(mktemp -d /tmp/cfdw-mesh-utility.XXXXXX) || exit 76
        run_dir="$stage_root/case"
        mkdir -p -- "$run_dir" || { rm -rf -- "$stage_root"; exit 76; }
        if ! (cd -- "$case_root" && tar --exclude='./.cfdworkbench' --exclude='./constant/geometry' --exclude='./.git' -cf - .) \
            | (cd -- "$run_dir" && tar -xf -); then
            echo "CFD Workbench: failed to stage the case under WSL /tmp; $program was not started." >&2
            rm -rf -- "$stage_root"
            exit 76
        fi
        echo "CFD Workbench: running $program from a space-free WSL /tmp staging copy." >&2
        ;;
esac

cd -- "$run_dir" || { [ -z "$stage_root" ] || rm -rf -- "$stage_root"; exit 72; }
log_file="log.${program##*/}"
set +e
"$program" "$@" 2>&1 | tee "$log_file"
command_status=${PIPESTATUS[0]}
set -e

save_failure_details() {
    [ -n "$stage_root" ] || return 0
    stamp=$(date -u +%Y%m%dT%H%M%SZ)-$$
    failure_dir="$case_root/.cfdworkbench/failed-runs/${stamp}-${program##*/}"
    mkdir -p -- "$failure_dir" || return 0
    [ ! -f "$run_dir/$log_file" ] || cp -a -- "$run_dir/$log_file" "$failure_dir/" || true
    for dict in system/blockMeshDict system/snappyHexMeshDict system/surfaceFeatureExtractDict; do
        [ ! -f "$run_dir/$dict" ] || cp -- "$run_dir/$dict" "$failure_dir/${dict##*/}" || true
    done
    if [ -d "$run_dir/constant/polyMesh" ]; then
        mkdir -p -- "$failure_dir/partial-mesh" || true
        cp -a -- "$run_dir/constant/polyMesh/." "$failure_dir/partial-mesh/" 2>/dev/null || true
    fi
    printf 'utility=%s\nexitCode=%s\nstagedDirectory=%s\n' \
        "$program" "$command_status" "$run_dir" > "$failure_dir/utility-failure.txt" 2>/dev/null || true
    echo "CFD Workbench: $program failed (exit code $command_status). Diagnostics retained in $failure_dir; original mesh was not replaced." >&2
}

directory_manifest() {
    # Compare the directory tree and file sizes after copy-back without reading
    # every large OpenFOAM mesh file a second time. cp's exit status verifies
    # the data transfer; this manifest verifies that no entry was omitted.
    ( cd -- "$1" && {
        find . -type d -printf 'D\t%P\n'
        find . -type f -printf 'F\t%P\t%s\n'
        find . -type l -printf 'L\t%P\t%l\n'
    } | LC_ALL=C sort )
}

copy_directory_contents() {
    local source_dir=$1
    local target_dir=$2
    local attempt
    for attempt in 1 2 3; do
        # Never merge into a directory that appeared after the old mesh was
        # backed up: it may belong to another process or OneDrive rehydration.
        [ ! -e "$target_dir" ] && [ ! -L "$target_dir" ] || return 1
        mkdir -- "$target_dir" || return 1
        if cp -a -- "$source_dir/." "$target_dir/" \
            && { chmod --reference="$source_dir" "$target_dir" 2>/dev/null || true; } \
            && { touch -r "$source_dir" "$target_dir" 2>/dev/null || true; } \
            && cmp -s <(directory_manifest "$source_dir") <(directory_manifest "$target_dir"); then
            return 0
        fi
        echo "CFD Workbench: mesh copy-back attempt $attempt did not verify; retrying." >&2
        rm -rf -- "$target_dir" || return 1
        sleep "$attempt"
    done
    return 1
}

restore_directory_backup() {
    local target_dir=$1
    local backup=$2
    local had_target=$3
    if [ "$had_target" -eq 1 ]; then
        if [ ! -e "$backup" ] && [ ! -L "$backup" ]; then
            echo "CFD Workbench: CRITICAL: previous mesh backup is missing: '$backup'." >&2
            return 1
        fi
        rm -rf -- "$target_dir" || true
        if ! mv -- "$backup" "$target_dir"; then
            echo "CFD Workbench: CRITICAL: previous mesh is preserved at '$backup' but could not be restored to '$target_dir'." >&2
            return 1
        fi
    else
        rm -rf -- "$target_dir" || true
    fi
    return 0
}

commit_directory() {
    local source_dir=$1
    local target_dir=$2
    local target_parent=${target_dir%/*}
    local target_name=${target_dir##*/}
    local candidate backup had_target=0 backup_attempt target_fs_type use_copy_commit=0
    local move_error manifest_before manifest_after

    [ -d "$source_dir" ] || { echo "CFD Workbench: expected utility output is missing: $source_dir" >&2; return 1; }
    mkdir -p -- "$target_parent" || return 1

    # Use collision-resistant temporary names. Never delete a pre-existing
    # backup: it may be the only recoverable copy from an interrupted run.
    candidate=$(mktemp -d "$target_parent/.${target_name}.cfdw-new.XXXXXX") || return 1
    backup="$target_parent/.${target_name}.cfdw-backup.$$.$RANDOM"
    while [ -e "$backup" ] || [ -L "$backup" ]; do
        backup="$target_parent/.${target_name}.cfdw-backup.$$.$RANDOM"
    done
    manifest_before="$target_parent/.${target_name}.cfdw-manifest.$$"
    manifest_after="$target_parent/.${target_name}.cfdw-manifest-after.$$"
    last_sync_candidate=$candidate
    last_sync_backup=
    last_sync_target=$target_dir

    # -T copies the source directory as the destination itself, preserving
    # the root directory's permissions/timestamps as well as its contents.
    if ! cp -aT -- "$source_dir" "$candidate"; then
        echo "CFD Workbench: failed to stage utility output beside '$target_dir'; candidate retained at '$candidate'." >&2
        return 1
    fi
    if ! directory_manifest "$candidate" > "$manifest_before"; then
        echo "CFD Workbench: could not create a manifest for staged utility output '$candidate'." >&2
        return 1
    fi

    if [ -e "$target_dir" ] || [ -L "$target_dir" ]; then
        had_target=1
        # Moving the old directory aside preserves rollback capability. Retry
        # transient Windows/OneDrive share violations, but never overwrite it.
        for backup_attempt in 1 2 3; do
            if mv -- "$target_dir" "$backup"; then
                last_sync_backup=$backup
                break
            fi
            if [ "$backup_attempt" -lt 3 ]; then sleep "$backup_attempt"; fi
        done
        if [ -e "$target_dir" ] || [ -L "$target_dir" ]; then
            echo "CFD Workbench: could not move the previous mesh aside; it remains untouched at '$target_dir'. New mesh retained at '$candidate'." >&2
            rm -f -- "$manifest_before"
            return 1
        fi
    fi

    # Detect Windows-mounted WSL paths. Keep the fast atomic rename when it
    # works, but fall back to creating the new directory and copying its
    # contents if DrvFS/NTFS refuses the directory rename (the failure seen
    # when mv .polyMesh.cfdw-new.* -> polyMesh is denied by Windows).
    target_fs_type=$(stat -f -c %T "$target_parent" 2>/dev/null || true)
    case "$target_parent" in
        /mnt/[A-Za-z]|/mnt/[A-Za-z]/*) use_copy_commit=1 ;;
    esac
    case "$target_fs_type" in
        9p|drvfs|ntfs|fuseblk) use_copy_commit=1 ;;
    esac

    if [ "$use_copy_commit" -eq 1 ]; then
        move_error=$(mv -- "$candidate" "$target_dir" 2>&1) || {
            echo "CFD Workbench: Windows-mounted directory rename was denied; using verified contents-copy fallback. ${move_error:-}" >&2
            # A concurrent watcher may recreate an empty target after the old
            # directory was moved aside. Remove only an empty directory; never
            # merge a second, unknown mesh into the new result.
            if [ -e "$target_dir" ] || [ -L "$target_dir" ]; then
                if [ -d "$target_dir" ] && [ -z "$(find "$target_dir" -mindepth 1 -maxdepth 1 -print -quit 2>/dev/null)" ]; then
                    rmdir -- "$target_dir" || {
                        restore_directory_backup "$target_dir" "$backup" "$had_target" || true
                        rm -f -- "$manifest_before"
                        echo "CFD Workbench: destination path is locked; candidate retained at '$candidate'." >&2
                        return 1
                    }
                else
                    rm -f -- "$manifest_before"
                    echo "CFD Workbench: destination was recreated with content during synchronization; it was left untouched. Previous mesh backup: '$backup'. New candidate: '$candidate'." >&2
                    return 1
                fi
            fi
            if ! copy_directory_contents "$candidate" "$target_dir"; then
                echo "CFD Workbench: verified contents-copy fallback failed; restoring the previous mesh." >&2
                restore_directory_backup "$target_dir" "$backup" "$had_target" || true
                rm -f -- "$manifest_before"
                echo "CFD Workbench: generated mesh candidate retained at '$candidate'." >&2
                return 1
            fi
        }
    else
        if ! mv -- "$candidate" "$target_dir"; then
            restore_directory_backup "$target_dir" "$backup" "$had_target" || true
            rm -f -- "$manifest_before"
            echo "CFD Workbench: directory rename failed; generated mesh candidate retained at '$candidate'." >&2
            return 1
        fi
    fi

    # Verify the committed destination against the pre-commit manifest. This
    # works whether the fast rename succeeded or the Windows copy fallback ran.
    if ! directory_manifest "$target_dir" > "$manifest_after" \
        || ! cmp -s "$manifest_before" "$manifest_after"; then
        echo "CFD Workbench: destination verification failed for '$target_dir'; rolling back." >&2
        restore_directory_backup "$target_dir" "$backup" "$had_target" || true
        rm -f -- "$manifest_before" "$manifest_after"
        echo "CFD Workbench: generated mesh candidate retained at '$candidate' when available." >&2
        return 1
    fi

    rm -rf -- "$candidate"
    if [ -e "$backup" ] || [ -L "$backup" ]; then
        if ! rm -rf -- "$backup"; then
            echo "CFD Workbench: new mesh is committed; old mesh backup retained at '$backup'." >&2
        fi
    fi
    rm -f -- "$manifest_before" "$manifest_after"
    last_sync_candidate=
    last_sync_backup=
    last_sync_target=
    return 0
}

copy_numeric_time_directories() {
    local_dir=$1
    for result_dir in "$run_dir"/*; do
        [ -d "$result_dir" ] || continue
        result_name=${result_dir##*/}
        if [[ "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]]; then
            mkdir -p -- "$case_root/$result_name" || return 1
            cp -a -- "$result_dir"/. "$case_root/$result_name"/ || return 1
        fi
    done
}

if [ "$command_status" -ne 0 ]; then
    save_failure_details
    [ -z "$stage_root" ] || rm -rf -- "$stage_root"
    exit "$command_status"
fi

sync_failed=0
if [ -n "$stage_root" ]; then
    case "${program##*/}" in
        blockMesh|snappyHexMesh|extrudeMesh|topoSet|createPatch|renumberMesh|transformPoints)
            commit_directory "$run_dir/constant/polyMesh" "$case_root/constant/polyMesh" || sync_failed=1
            ;;
        surfaceFeatureExtract)
            commit_directory "$run_dir/constant/triSurface" "$case_root/constant/triSurface" || sync_failed=1
            ;;
        foamPostProcess)
            if [ -d "$run_dir/postProcessing" ]; then
                mkdir -p -- "$case_root/postProcessing" && cp -a -- "$run_dir/postProcessing"/. "$case_root/postProcessing"/ || sync_failed=1
            fi
            copy_numeric_time_directories || sync_failed=1
            ;;
        foamToVTK)
            if [ -d "$run_dir/VTK" ]; then
                mkdir -p -- "$case_root/VTK" && cp -a -- "$run_dir/VTK"/. "$case_root/VTK"/ || sync_failed=1
            fi
            ;;
    esac
    [ ! -f "$run_dir/$log_file" ] || cp -a -- "$run_dir/$log_file" "$case_root/$log_file" || sync_failed=1
    if [ "$sync_failed" -eq 0 ]; then
        case "${program##*/}" in
            blockMesh|snappyHexMesh|extrudeMesh|topoSet|createPatch|renumberMesh|transformPoints)
                echo "CFD Workbench: completed $program and transactionally copied constant/polyMesh back to the selected case." >&2
                ;;
            surfaceFeatureExtract)
                echo "CFD Workbench: completed surfaceFeatureExtract and copied constant/triSurface back to the selected case." >&2
                ;;
            *) echo "CFD Workbench: completed $program; utility outputs were synchronized to the selected case." >&2 ;;
        esac
    else
        echo "CFD Workbench: $program ran, but output synchronization failed. Review the case and WSL output before continuing." >&2
    fi
    if [ "$sync_failed" -ne 0 ]; then
        echo "CFD Workbench: mesh synchronization failed. Case path: $case_root" >&2
        [ -z "${last_sync_candidate:-}" ] || [ ! -d "$last_sync_candidate" ] \
            || echo "CFD Workbench: recoverable generated mesh candidate: $last_sync_candidate" >&2
        [ -z "${last_sync_backup:-}" ] || [ ! -d "$last_sync_backup" ] \
            || echo "CFD Workbench: previous mesh backup: $last_sync_backup" >&2
        failure_root="$case_root/.cfdworkbench/failed-runs"
        mkdir -p -- "$failure_root" 2>/dev/null || true
        if [ -n "${last_sync_candidate:-}" ] && [ -d "$last_sync_candidate" ]; then
            stamp=$(date -u +%Y%m%dT%H%M%SZ)-$$
            failure_dir="$failure_root/${stamp}-${program##*/}-sync"
            mkdir -p -- "$failure_dir" 2>/dev/null || true
            cp -a -- "$last_sync_candidate" "$failure_dir/generated-mesh-candidate" 2>/dev/null || true
            [ ! -f "$run_dir/$log_file" ] || cp -a -- "$run_dir/$log_file" "$failure_dir/" 2>/dev/null || true
            printf 'utility=%s\ncase=%s\ncandidate=%s\nbackup=%s\n' \
                "$program" "$case_root" "$last_sync_candidate" "${last_sync_backup:-}" \
                > "$failure_dir/sync-failure.txt" 2>/dev/null || true
            echo "CFD Workbench: synchronization diagnostics retained at $failure_dir" >&2
        fi
    fi
    rm -rf -- "$stage_root"
fi

if [ "$sync_failed" -ne 0 ]; then exit 76; fi
exit 0
)CFDW";

    std::vector<std::string> result = {
        "-d", parameters.distribution,
        "--exec", "bash", "-c", wrapper,
        "cfdworkbench", parameters.bashrc_path, parameters.case_directory,
        parameters.program
    };
    result.insert(result.end(), parameters.arguments.begin(), parameters.arguments.end());
    return result;
}

std::vector<std::string> buildWslSolverLaunchArguments(
    const WslSolverLaunchParameters& parameters)
{
    validateDistribution(parameters.distribution);
    if (parameters.bashrc_path.empty() || parameters.bashrc_path.front() != '/'
        || parameters.bashrc_path.find('\0') != std::string::npos) {
        throw std::invalid_argument("OpenFOAM bashrc path must be an absolute Linux path without NUL characters.");
    }
    if (parameters.working_directory.empty() || parameters.working_directory.front() != '/'
        || parameters.working_directory.find('\0') != std::string::npos) {
        throw std::invalid_argument("Solver case path must be an absolute Linux path without NUL characters.");
    }
    if (parameters.pid_file.empty() || parameters.pid_file.front() != '/' || parameters.pid_file.find('\0') != std::string::npos) {
        throw std::invalid_argument("Solver process marker path must be an absolute Linux path.");
    }
    if (!isSafeWslToken(parameters.program)) {
        throw std::invalid_argument("Solver executable contains unsupported characters.");
    }
    for (const auto& argument : parameters.arguments) {
        if (argument.find('\0') != std::string::npos) {
            throw std::invalid_argument("Solver arguments cannot contain NUL characters.");
        }
    }

    // Keep this wrapper alive while it waits for the foamRun child. The marker
    // stores the child's PID, not the WSL launcher PID. Stop can then signal
    // only the verified foamRun process, while timeout escalation still has a
    // live marker and the wrapper can reap the child and clean up the marker.
    // Foundation 14 rejects a case working directory whose physical path
    // contains whitespace (fileName::stripInvalid). For those cases only,
    // run from a space-free ext4 staging copy and return solver result data to
    // the original case. MSH source geometry and the Workbench log directory
    // are deliberately excluded from the staging copy.
    static const std::string wrapper = R"CFDW(
set -o pipefail
bashrc=$1
case_root=$2
pidfile=$3
shift 3
solver_pid=
stage_root=
run_dir=$case_root
if [ ! -r "$bashrc" ]; then
    echo "OpenFOAM bashrc is not readable" >&2
    exit 73
fi
. "$bashrc" >/dev/null 2>&1 || exit 73
case "$case_root" in
    *[[:space:]]*)
        stage_root=$(mktemp -d /tmp/cfdw-m6-run.XXXXXX) || exit 76
        run_dir="$stage_root/case"
        mkdir -p -- "$run_dir" || { rm -rf -- "$stage_root"; exit 76; }
        if ! (cd -- "$case_root" && tar --exclude='./.cfdworkbench' --exclude='./constant/geometry' -cf - .) \
            | (cd -- "$run_dir" && tar -xf -); then
            echo "CFD Workbench: failed to stage the case under /tmp; solver was not started." >&2
            rm -rf -- "$stage_root"
            exit 76
        fi
        echo "CFD Workbench: running from a space-free /tmp staging copy." >&2
        ;;
esac
cleanup_solver_state() {
    rm -f -- "$pidfile"
    if [ -n "$stage_root" ]; then rm -rf -- "$stage_root"; fi
}
trap cleanup_solver_state EXIT
cd -- "$run_dir" || exit 72
echo "CFD Workbench: staged runtime dictionaries (fvSolution/fvSchemes/controlDict):" >&2
for cfg in system/fvSolution system/fvSchemes system/controlDict; do
    if [ -f "$cfg" ]; then sha256sum "$cfg" >&2; else echo "MISSING: $cfg" >&2; fi
done
mkdir -p -- "${pidfile%/*}" || exit 74
rm -f -- "$pidfile"
forward_solver_signal() {
    if [ -n "$solver_pid" ]; then kill -TERM "$solver_pid" 2>/dev/null || true; fi
}
trap forward_solver_signal TERM INT HUP
# Record existing time directories so unchanged results from an earlier run
# are not republished as if they were produced by this solver session.
declare -A initial_time_signatures=()
for result_dir in "$run_dir"/*; do
    [ -d "$result_dir" ] || continue
    result_name=${result_dir##*/}
    if [[ "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]]; then
        initial_time_signatures[$result_name]=$(find "$result_dir" -type f -printf '%P %s %T@\n' 2>/dev/null | sort | sha256sum | awk '{print $1}')
    fi
done

"$@" &
solver_pid=$!
if ! printf '%s\n' "$solver_pid" > "$pidfile"; then
    kill -TERM "$solver_pid" 2>/dev/null || true
    wait "$solver_pid" 2>/dev/null || true
    exit 75
fi

# A path containing spaces is staged into /tmp because Foundation 14 rejects
# whitespace in the physical case path. While the solver is active, mirror live
# function-object .dat tables back to the Windows case. Copy-to-temp + rename
# prevents the GUI reader from opening a half-copied file. Completed field time
# directories are published only after their file fingerprints remain stable
# for two polling passes and U plus p/p_rgh are present.
sync_live_solver_outputs() {
    declare -A stable_time_signatures=()
    declare -A published_time_signatures=()
    while kill -0 "$solver_pid" 2>/dev/null; do
        if [ -d "$run_dir/postProcessing" ]; then
            while IFS= read -r -d '' source_file; do
                relative_path=${source_file#"$run_dir/postProcessing/"}
                destination_file="$case_root/postProcessing/$relative_path"
                mkdir -p -- "${destination_file%/*}" || continue
                temporary_file="${destination_file}.cfdw-live-${BASHPID}.tmp"
                if cp -p -- "$source_file" "$temporary_file" 2>/dev/null; then
                    mv -f -- "$temporary_file" "$destination_file" 2>/dev/null || rm -f -- "$temporary_file"
                else
                    rm -f -- "$temporary_file"
                fi
            done < <(find "$run_dir/postProcessing" -type f -name '*.dat' -print0 2>/dev/null)
        fi

        for result_dir in "$run_dir"/*; do
            [ -d "$result_dir" ] || continue
            result_name=${result_dir##*/}
            if [[ ! "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]] || [ "$result_name" = 0 ]; then
                continue
            fi
            [ -s "$result_dir/U" ] && { [ -s "$result_dir/p" ] || [ -s "$result_dir/p_rgh" ]; } || continue
            current_signature=$(find "$result_dir" -type f -printf '%P %s %T@\n' 2>/dev/null | sort | sha256sum | awk '{print $1}')
            previous_signature=${stable_time_signatures[$result_name]-}
            initial_signature=${initial_time_signatures[$result_name]-}
            published_signature=${published_time_signatures[$result_name]-}
            if [ -n "$current_signature" ] && [ "$current_signature" = "$previous_signature" ] \
                && [ "$current_signature" != "$initial_signature" ] \
                && [ "$current_signature" != "$published_signature" ]; then
                temporary_directory="$case_root/.cfdw-live-time-${BASHPID}-${result_name}"
                backup_directory="$case_root/.cfdw-live-old-${BASHPID}-${result_name}"
                rm -rf -- "$temporary_directory" "$backup_directory"
                if mkdir -p -- "$temporary_directory" \
                    && cp -a -- "$result_dir"/. "$temporary_directory/"; then
                    if [ -d "$case_root/$result_name" ]; then
                        mv -- "$case_root/$result_name" "$backup_directory" 2>/dev/null || continue
                    fi
                    if mv -- "$temporary_directory" "$case_root/$result_name" 2>/dev/null; then
                        rm -rf -- "$backup_directory"
                        published_time_signatures[$result_name]=$current_signature
                    else
                        [ ! -d "$backup_directory" ] || mv -- "$backup_directory" "$case_root/$result_name" 2>/dev/null || true
                        rm -rf -- "$temporary_directory"
                    fi
                else
                    rm -rf -- "$temporary_directory"
                fi
            fi
            stable_time_signatures[$result_name]=$current_signature
        done
        sleep 1
    done
}

live_sync_pid=
if [ -n "$stage_root" ]; then
    sync_live_solver_outputs &
    live_sync_pid=$!
fi
if wait "$solver_pid"; then status=0; else status=$?; fi
solver_pid=
if [ -n "$live_sync_pid" ]; then wait "$live_sync_pid" 2>/dev/null || true; fi

if [ -n "$stage_root" ]; then
    sync_failed=0
    for result_dir in "$run_dir"/*; do
        [ -d "$result_dir" ] || continue
        result_name=${result_dir##*/}
        if [[ "$result_name" =~ ^([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?$ ]] && [ "$result_name" != 0 ]; then
            mkdir -p -- "$case_root/$result_name" \
                && cp -a -- "$result_dir"/. "$case_root/$result_name"/ || sync_failed=1
        fi
    done
    for result_name in postProcessing VTK; do
        if [ -d "$run_dir/$result_name" ]; then
            mkdir -p -- "$case_root/$result_name" \
                && cp -a -- "$run_dir/$result_name"/. "$case_root/$result_name"/ || sync_failed=1
        fi
    done
    if [ "$status" -ne 0 ]; then
        failure_stamp=$(date -u +%Y%m%dT%H%M%SZ)
        failure_dir="$case_root/.cfdworkbench/failed-runs/$failure_stamp"
        mkdir -p -- "$failure_dir" || true
        for cfg in system/fvSolution system/fvSchemes system/controlDict; do
            [ ! -f "$run_dir/$cfg" ] || cp -- "$run_dir/$cfg" "$failure_dir/${cfg##*/}" || true
        done
        printf 'exitCode=%s\nrunDirectory=%s\n' "$status" "$run_dir" > "$failure_dir/run-failure.txt" 2>/dev/null || true
        echo "CFD Workbench: solver FAILED (exit code $status). Staged system dictionaries preserved in $failure_dir." >&2
    fi
    if [ "$sync_failed" -ne 0 ]; then
        echo "CFD Workbench: WARNING — some solver result data could not be copied back to the original case." >&2
        if [ "$status" -eq 0 ]; then status=76; fi
    elif [ "$status" -eq 0 ]; then
        echo "CFD Workbench: solver completed successfully; result time directories and postProcessing were copied back to the original case." >&2
    else
        echo "CFD Workbench: partial result data copied back after solver failure (exit code $status); this is not a successful run." >&2
    fi
fi
exit "$status"
)CFDW";

    std::vector<std::string> result = {
        "-d", parameters.distribution,
        "--exec", "bash", "-c", wrapper,
        "cfdworkbench", parameters.bashrc_path,
        parameters.working_directory, parameters.pid_file,
        parameters.program
    };
    result.insert(result.end(), parameters.arguments.begin(), parameters.arguments.end());
    return result;
}

std::vector<std::string> buildWslSolverStopArguments(
    std::string_view distribution, std::string_view pidFile, WslSolverStopSignal signal)
{
    validateDistribution(distribution);
    if (pidFile.empty() || pidFile.front() != '/' || pidFile.find('\0') != std::string_view::npos) {
        throw std::invalid_argument("Solver process marker path must be an absolute Linux path.");
    }
    if (signal != WslSolverStopSignal::Terminate && signal != WslSolverStopSignal::Kill) {
        throw std::invalid_argument("Unsupported solver stop signal.");
    }
    const char* signalName = signal == WslSolverStopSignal::Terminate ? "TERM" : "KILL";
    static const std::string wrapper =
        "pidfile=$1; signal=$2; "
        "case \"$signal\" in TERM|KILL) ;; *) exit 64 ;; esac; "
        "i=0; while [ ! -s \"$pidfile\" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done; "
        "[ -s \"$pidfile\" ] || exit 0; "
        "solver_pid=$(cat -- \"$pidfile\") || exit 65; "
        "case \"$solver_pid\" in ''|*[!0-9]*) echo \"Invalid solver process marker\" >&2; exit 65 ;; esac; "
        "solver_args=$(ps -p \"$solver_pid\" -o args= 2>/dev/null || true); "
        "case \"$solver_args\" in foamRun|foamRun\\ *|*/foamRun|*/foamRun\\ *) kill -s \"$signal\" \"$solver_pid\" ;; "
        "*) rm -f -- \"$pidfile\" ;; esac";

    return {"-d", std::string(distribution), "--exec", "bash", "-c", wrapper,
            "cfdworkbench", std::string(pidFile), signalName};
}

} // namespace cfdworkbench::openfoam
