
#!/usr/bin/env python3
"""Exercise M5 conversion shell workflow using deterministic tool mocks.

This validates command sequencing, physical patch mapping, and rollback
semantics only. It is not a substitute for real Gmsh/OpenFOAM Foundation 14
conversion or checkMesh validation.
"""

from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "src/backends/openfoam/three_d_case_generator.cpp"
PANEL_SOURCE = ROOT / "src/ui/openfoam_panel.cpp"
FIXTURE = ROOT / "tests/fixtures/gmsh22_tetra_fourpatch.msh"

SCRIPT_RELATIVE_PATH = "system/cfdw-convert-gmsh-to-foam.sh"
MOCK_LOG_NAME = "foamDictionary.log"
FAIL_CHECKMESH_MARKER = ".cfdw-mock-fail-checkmesh"
WARN_CHECKMESH_MARKER = ".cfdw-mock-warn-checkmesh"


def require(condition: bool, message: str) -> None:
    """Stop the test with a clear message if an assertion fails."""
    if not condition:
        raise SystemExit(f"M5 conversion mock test failed: {message}")


def write_lf_text(path: Path, content: str) -> None:
    """Write UTF-8 text with Unix LF line endings, including on Windows."""
    normalized = content.replace("\r\n", "\n").replace("\r", "\n")
    path.write_bytes(normalized.encode("utf-8"))


def create_mock_executable(
    fake_bin: Path,
    name: str,
    body: str,
) -> None:
    """Create a Bash mock executable with reliable LF line endings."""
    path = fake_bin / name

    mock_text = (
        "#!/usr/bin/env bash\n"
        "set -euo pipefail\n"
        + body
    )

    write_lf_text(path, mock_text)
    path.chmod(0o755)


# ---------------------------------------------------------------------------
# Validate source files and extract the real conversion script.
# ---------------------------------------------------------------------------

require(SOURCE.is_file(), f"conversion source file exists: {SOURCE}")
require(FIXTURE.is_file(), f"Gmsh fixture exists: {FIXTURE}")

source_text = SOURCE.read_text(encoding="utf-8")

match = re.search(
    r'return R"script\((.*?)\)script";',
    source_text,
    re.S,
)

require(
    match is not None,
    "conversion script raw string is present in three_d_case_generator.cpp",
)

script_text = match.group(1)

poly_readback = 'actual_poly_type=$(foamDictionary -entry "$patch_type_entry" -value constant/polyMesh/boundary)'
physical_readback = 'actual_physical_type=$(foamDictionary -entry "$patch_physical_type_entry" -value constant/polyMesh/boundary)'
require(poly_readback in script_text, "polyPatch type readback uses foamDictionary -value")
require(physical_readback in script_text, "physicalType readback uses foamDictionary -value")
require(
    'actual_poly_type=$(foamDictionary -entry "$patch_type_entry" constant/polyMesh/boundary)' not in script_text
    and 'actual_physical_type=$(foamDictionary -entry "$patch_physical_type_entry" constant/polyMesh/boundary)' not in script_text,
    "the generated conversion script contains neither legacy formatted-output readback command",
)

check_mesh_match = re.search(
    r'std::string renderStandaloneCheckMeshScript\(\)\s*\{.*?return R"script\((.*?)\)script";',
    source_text,
    re.S,
)
require(
    check_mesh_match is not None,
    "standalone checkMesh staging script is present in three_d_case_generator.cpp",
)
check_mesh_script_text = check_mesh_match.group(1)

require(PANEL_SOURCE.is_file(), f"OpenFOAM GUI panel source exists: {PANEL_SOURCE}")
panel_text = PANEL_SOURCE.read_text(encoding="utf-8")
conversion_method = re.search(
    r"void OpenFoamPanel::convertGmshMesh\(.*?\n}\n\nvoid OpenFoamPanel::checkMesh",
    panel_text,
    re.S,
)
require(conversion_method is not None, "OpenFoamPanel conversion method is present")
conversion_method_text = conversion_method.group(0)
refresh_position = conversion_method_text.find("ThreeDCaseGenerator::refreshConversionScript")
launch_position = conversion_method_text.find('runOpenFoamCommand(QStringLiteral("bash")')
require(
    refresh_position >= 0 and launch_position > refresh_position,
    "the GUI refreshes the selected M5 case-local helper before launching bash",
)


# ---------------------------------------------------------------------------
# Create an isolated temporary OpenFOAM case and mock executables.
# ---------------------------------------------------------------------------

with tempfile.TemporaryDirectory(
    prefix="cfdw m5 convert mock "
) as temp:

    root = Path(temp)
    case = root / "case"
    fake_bin = root / "bin"

    fake_bin.mkdir(parents=True)
    require(" " in str(case), "the regression case path deliberately contains spaces")

    (case / "constant/geometry").mkdir(parents=True)
    (case / "system").mkdir(parents=True)

    shutil.copyfile(
        FIXTURE,
        case / "constant/geometry/source.msh",
    )

    # Patch-type manifest.
    write_lf_text(
        case / "system/cfdw-patch-types.tsv",
        "# patchName\tpolyMeshPatchType\tengineeringBoundaryCondition\n"
        "inlet\tpatch\tVelocity inlet\n"
        "outlet\tpatch\tPressure outlet\n"
        "walls_top\twall\tNo-slip wall\n"
        "walls_bottom\twall\tNo-slip wall\n",
    )

    # Cell-zone manifest.
    write_lf_text(
        case / "system/cfdw-cell-zones.tsv",
        "# cellZoneName\tphysicalTag\tcellCount\trole\tmaterial\n"
        "fluid\t21\t1\tFluid region\tWater\n",
    )

    # Write the actual conversion script extracted from the C++ source.
    conversion_script = case / SCRIPT_RELATIVE_PATH

    write_lf_text(
        conversion_script,
        script_text,
    )
    write_lf_text(
        case / "system/cfdw-check-mesh.sh",
        check_mesh_script_text,
    )

    # -----------------------------------------------------------------------
    # Mock Gmsh.
    #
    # It writes deterministic ASCII MSH 2.2 output with the physical names
    # expected by the conversion script.
    # -----------------------------------------------------------------------

    create_mock_executable(
        fake_bin,
        "gmsh",
        r'''out=""

while (($#)); do
    if [[ "$1" == "-o" ]]; then
        out="$2"
        shift 2
    else
        shift
    fi
done

[[ -n "$out" ]]

cat > "$out" <<'MSH'
$MeshFormat
2.2 0 8
$EndMeshFormat
$PhysicalNames
5
2 11 "inlet"
2 12 "outlet"
2 13 "walls_top"
2 14 "walls_bottom"
3 21 "fluid"
$EndPhysicalNames
$Nodes
0
$EndNodes
$Elements
0
$EndElements
MSH
''',
    )

    # -----------------------------------------------------------------------
    # Mock gmshToFoam.
    #
    # It creates the files required by the conversion script's subsequent
    # validation steps.
    # -----------------------------------------------------------------------

    create_mock_executable(
        fake_bin,
        "gmshToFoam",
        r'''mkdir -p constant/polyMesh

for item in points faces owner neighbour cellZones; do
    printf '%s generated\n' "$item" > "constant/polyMesh/$item"
done
cat > constant/polyMesh/boundary <<'BOUNDARY'
/* OpenFOAM polyBoundaryMesh mock */
4
(
    inlet
    {
        type patch;
        physicalType patch;
        nFaces 10;
        startFace 20;
    }
    outlet
    {
        type patch;
        physicalType patch;
        nFaces 10;
        startFace 30;
    }
    walls_top
    {
        type patch;
        physicalType patch;
        nFaces 10;
        startFace 40;
    }
    walls_bottom
    {
        type patch;
        physicalType patch;
        nFaces 10;
        startFace 50;
    }
)
BOUNDARY
printf 'MOCK_GMSHTOFOAM_CWD=%s\n' "$PWD"
''',
    )

    # -----------------------------------------------------------------------
    # Mock foamDictionary.
    #
    # Log to the case directory rather than relying on custom environment
    # variables crossing from Windows into WSL.
    # -----------------------------------------------------------------------

    foam_dictionary = fake_bin / "foamDictionary"
    foam_dictionary_text = r"""#!/usr/bin/env bash
set -euo pipefail
printf 'MOCK_FOAMDICTIONARY_ARGS=%s\n' "$*" >&2
entry=""
set_value=""
value_only=0
dictionary=""
while (($#)); do
    case "$1" in
        -entry) entry="$2"; shift 2 ;;
        -set) set_value="$2"; shift 2 ;;
        -value) value_only=1; shift ;;
        *) dictionary="$1"; shift ;;
    esac
done
IFS='/' read -r list_name patch_name key_name <<< "$entry"
[[ "$list_name" == "entry0" && -n "$patch_name" && -n "$key_name" && -n "$dictionary" ]]
tmp_file="${TMPDIR:-/tmp}/cfdw-foamdict-mock.$$.tmp"
value_file="${TMPDIR:-/tmp}/cfdw-foamdict-mock.$$.value"
fail_marker="system/.cfdw-mock-fail-patch-validation"
awk -v patch="$patch_name" -v key="$key_name" -v replacement="$set_value" \
    -v fail_marker="$fail_marker" -v value_file="$value_file" '
{
    if ($1 == patch) in_patch = 1
    if (in_patch && $1 == key && NF >= 2) {
        found = 1
        value = $2
        sub(/[;]$/, "", value)
        if (replacement != "" && !(system("test -f " fail_marker) == 0 && patch == "walls_top" && key == "type")) {
            indent = $0
            sub(/[^ \t].*$/, "", indent)
            $0 = indent key " " replacement ";"
            value = replacement
        }
    }
    print
    if (in_patch && $1 == "}") in_patch = 0
}
END {
    if (!found) exit 2
    print value > value_file
}
' "$dictionary" > "$tmp_file"
if [[ -n "$set_value" ]]; then
    mv -- "$tmp_file" "$dictionary"
else
    rm -f -- "$tmp_file"
fi
if [[ "$value_only" -eq 1 ]]; then
    cat "$value_file"
else
    # Deliberately emulate foamDictionary's formatted dictionary output when
    # -value is omitted. The conversion script's whitespace/semicolon cleanup
    # collapses this to typewall / physicalTypewall and must reject it.
    printf '%s %s;\n' "$key_name" "$(cat "$value_file")"
fi
rm -f -- "$value_file"
"""
    write_lf_text(foam_dictionary, foam_dictionary_text)
    foam_dictionary.chmod(0o755)

    # -----------------------------------------------------------------------
    # Mock checkMesh.
    #
    # A marker file triggers a deterministic failure. This avoids depending
    # on custom environment variables being forwarded to WSL Bash.
    # -----------------------------------------------------------------------

    create_mock_executable(
        fake_bin,
        "checkMesh",
        r'''printf 'MOCK_CHECKMESH_CWD=%s\n' "$PWD"
# Use marker files in system/ rather than environment variables. The M5
# helper copies system/ into its /tmp staging case, making these controls
# deterministic on both POSIX and Windows-hosted Bash/CTest environments.
if [[ -f system/.cfdw-mock-fail-checkmesh ]]; then
    echo 'mock checkMesh failure' >&2
    exit 19
fi
if [[ -f system/.cfdw-mock-warn-checkmesh ]]; then
    echo 'Cells with small determinant (< 0.001) found, number of cells: 72'
    echo 'Failed 1 mesh checks.'
    exit 0
fi
echo 'Mesh OK.'
''',
    )

    # Add our mock commands to PATH.
    env = os.environ.copy()

    env["PATH"] = (
        str(fake_bin)
        + os.pathsep
        + env.get("PATH", "")
    )

    # Run using a relative script path. Bash receives no absolute Windows
    # script path, avoiding Windows-to-WSL path conversion problems.
    script_argument = SCRIPT_RELATIVE_PATH

    # =======================================================================
    # TEST 1: Successful conversion and physical patch mapping.
    # =======================================================================

    success = subprocess.run(
        ["bash", script_argument],
        cwd=case,
        env=env,
        text=True,
        capture_output=True,
        check=False,
    )

    require(
        success.returncode == 0,
        "mock conversion succeeds; "
        f"return code={success.returncode}; "
        f"stdout={success.stdout}; "
        f"stderr={success.stderr}",
    )

    require(
        "__CFDW_CHECKMESH_BEGIN__" in success.stdout
        and "__CFDW_CHECKMESH_END__" in success.stdout
        and "Mesh OK." in success.stdout,
        "conversion emits a delimited checkMesh report for reliable GUI assessment",
    )

    require(
        "checkMesh -allTopology -allGeometry" in script_text,
        "conversion runs comprehensive topology and geometry checks",
    )
    require(
        "OpenFOAM-safe WSL staging directory" in success.stdout
        and "MOCK_GMSHTOFOAM_CWD=/tmp/cfdw-m5-convert." in success.stdout
        and "MOCK_CHECKMESH_CWD=/tmp/cfdw-m5-convert." in success.stdout,
        "OpenFOAM tools execute inside the WSL /tmp staging directory, not the case path containing spaces",
    )
    staged_tool_paths = [
        line.split("=", 1)[1]
        for line in success.stdout.splitlines()
        if line.startswith(("MOCK_GMSHTOFOAM_CWD=", "MOCK_CHECKMESH_CWD="))
    ]
    require(
        len(staged_tool_paths) == 2 and all(" " not in value for value in staged_tool_paths),
        "gmshToFoam and checkMesh both receive whitespace-free current working directories",
    )
    require(
        "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/inlet/type -value constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/walls_top/physicalType -value constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/inlet/type -set patch constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/walls_top/type -set wall constant/polyMesh/boundary" in success.stderr,
        "configured patch types are applied within the staged case",
    )

    require(
        (case / "constant/polyMesh/boundary").is_file(),
        "converted boundary file exists",
    )

    boundary_text = (case / "constant/polyMesh/boundary").read_text(encoding="utf-8")
    expected_patch_types = {
        "inlet": ("patch", "patch"),
        "outlet": ("patch", "patch"),
        "walls_top": ("wall", "wall"),
        "walls_bottom": ("wall", "wall"),
    }
    for patch_name, (poly_type, physical_type) in expected_patch_types.items():
        patch_match = re.search(
            r"(?ms)^[ \t]*" + re.escape(patch_name) + r"[ \t]*(?:\r?\n[ \t]*)?\{(?P<body>.*?)^[ \t]*\}",
            boundary_text,
        )
        require(patch_match is not None, f"actual boundary contains patch {patch_name}")
        patch_body = patch_match.group("body")
        require(re.search(r"(?m)^\s*type\s+" + poly_type + r"\s*;", patch_body) is not None,
                f"{patch_name} polyPatch type is correctly set to {poly_type} inside the patch block")
        require(re.search(r"(?m)^\s*physicalType\s+" + physical_type + r"\s*;", patch_body) is not None,
                f"{patch_name} physicalType is correctly set to {physical_type} inside the patch block")
    require("walls_top.type" not in boundary_text and "walls_bottom.type" not in boundary_text,
            "conversion does not append dotted top-level patch keys")

    require(
        (case / "constant/polyMesh/cellZones").is_file(),
        "converted cellZones exists",
    )

    # Verify that the converted mesh is a separate ASCII MSH 2.2 file.
    normalized_mesh = (
        case / "constant/geometry/source_openfoam_msh22.msh2"
    )

    require(
        normalized_mesh.is_file(),
        "converted MSH 2.2 file exists",
    )

    normalized_text = normalized_mesh.read_text(encoding="utf-8")

    require(
        normalized_text.startswith("$MeshFormat\n2.2 0"),
        "conversion output is ASCII MSH 2.2",
    )

    source_mesh_before = (case / "constant/geometry/source.msh").read_bytes()
    require(
        source_mesh_before == FIXTURE.read_bytes(),
        "the original Gmsh source mesh remains byte-for-byte unchanged",
    )

    # Reproduce the historical regression deliberately: without -value the
    # mock emits a formatted entry such as "type wall;". The conversion script
    # strips whitespace/semicolons and sees "typewall", so deployment must
    # stop before touching the previously accepted polyMesh.
    accepted_before_stale = case / "constant/polyMesh/accepted-before-stale-script.txt"
    accepted_before_stale.write_text("preserve accepted polyMesh\n", encoding="utf-8")
    patch_manifest = case / "system/cfdw-patch-types.tsv"
    original_patch_manifest = patch_manifest.read_text(encoding="utf-8")
    # Focus the stale-script reproduction on a wall patch so the collapsed
    # formatted value is specifically typewall / physicalTypewall.
    write_lf_text(
        patch_manifest,
        "# patchName\tpolyMeshPatchType\tengineeringBoundaryCondition\n"
        "walls_top\twall\tNo-slip wall\n",
    )
    corrected_script_text = conversion_script.read_text(encoding="utf-8")
    stale_script_text = corrected_script_text.replace(
        ' -value constant/polyMesh/boundary)',
        ' constant/polyMesh/boundary)',
    )
    require(
        stale_script_text != corrected_script_text
        and stale_script_text.count("foamDictionary -entry") == corrected_script_text.count("foamDictionary -entry"),
        "construct the old helper with the two -value flags removed",
    )
    write_lf_text(conversion_script, stale_script_text)
    stale_result = subprocess.run(
        ["bash", script_argument], cwd=case, env=env, text=True,
        capture_output=True, check=False,
    )
    require(
        stale_result.returncode == 12
        and "typewall" in stale_result.stderr
        and "physicalTypewall" in stale_result.stderr,
        "the regression mock reproduces the old typewall/physicalTypewall readback failure",
    )
    require(
        accepted_before_stale.is_file()
        and accepted_before_stale.read_text(encoding="utf-8") == "preserve accepted polyMesh\n",
        "the old readback failure is rejected before deploying over the previously accepted mesh",
    )
    write_lf_text(conversion_script, corrected_script_text)
    write_lf_text(patch_manifest, original_patch_manifest)

    # The already-converted M5 path must use the same safe staging approach.
    direct_check = subprocess.run(
        ["bash", "system/cfdw-check-mesh.sh"],
        cwd=case,
        env=env,
        text=True,
        capture_output=True,
        check=False,
    )
    direct_cwd = next(
        (line.split("=", 1)[1] for line in direct_check.stdout.splitlines()
         if line.startswith("MOCK_CHECKMESH_CWD=")),
        "",
    )
    require(
        direct_check.returncode == 0
        and "__CFDW_CHECKMESH_BEGIN__" in direct_check.stdout
        and "__CFDW_CHECKMESH_END__" in direct_check.stdout
        and direct_cwd.startswith("/tmp/cfdw-m5-checkmesh.")
        and " " not in direct_cwd,
        "already-converted checkMesh executes under a whitespace-free /tmp directory for a case path containing spaces",
    )
    require(
        (case / "constant/polyMesh/boundary").is_file()
        and (case / "constant/polyMesh/cellZones").is_file(),
        "standalone checkMesh staging leaves the accepted original polyMesh unchanged",
    )

    # Verify foamDictionary patch mapping output without relying on a log
    # file inside the temporary Linux staging area (which is intentionally
    # deleted after the transaction completes).
    require(
        "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/walls_top/type -set wall constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/walls_bottom/type -set wall constant/polyMesh/boundary" in success.stderr,
        "configured wall patches are mapped to wall polyPatch types",
    )

    require(
        "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/inlet/type -value constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/walls_top/physicalType -value constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/inlet/type -set patch constant/polyMesh/boundary" in success.stderr
        and "MOCK_FOAMDICTIONARY_ARGS=-entry entry0/outlet/type -set patch constant/polyMesh/boundary" in success.stderr,
        "inlet and outlet retain generic patch polyPatch types",
    )

    require(
        not (case / "constant/polyMesh.cfdw-backup").exists(),
        "successful conversion clears its backup directory",
    )

    # =======================================================================
    # TEST 2: Quality warnings are reported but are not confused with a
    # process failure or an automatic clean pass.
    # =======================================================================

    warning_marker = case / "system/.cfdw-mock-warn-checkmesh"
    warning_marker.write_text("warning\n", encoding="utf-8")
    warned = subprocess.run(
        ["bash", script_argument],
        cwd=case,
        env=env,
        text=True,
        capture_output=True,
        check=False,
    )
    require(
        warned.returncode == 0
        and "Failed 1 mesh checks." in warned.stdout
        and "__CFDW_CHECKMESH_BEGIN__" in warned.stdout
        and "__CFDW_CHECKMESH_END__" in warned.stdout,
        "completed checkMesh quality warnings are retained in the conversion report; "
        f"return code={warned.returncode}; stdout={warned.stdout}; stderr={warned.stderr}",
    )
    warning_marker.unlink(missing_ok=True)
    require(
        (case / "constant/polyMesh/boundary").is_file()
        and not (case / "constant/polyMesh.cfdw-backup").exists(),
        "quality warnings do not trigger fatal-process rollback of the converted polyMesh",
    )

    # =======================================================================
    # TEST 3: Failed checkMesh must restore the previously accepted mesh.
    # =======================================================================

    previous_mesh_marker = (
        case
        / "constant/polyMesh/previous-accepted-mesh.txt"
    )

    previous_mesh_marker.write_text(
        "preserve-me\n",
        encoding="utf-8",
    )

    # Force the mock checkMesh executable to return status 19.
    failure_marker = case / "system/.cfdw-mock-fail-checkmesh"
    failure_marker.write_text("fail\n", encoding="utf-8")
    failed = subprocess.run(
        ["bash", script_argument],
        cwd=case,
        env=env,
        text=True,
        capture_output=True,
        check=False,
    )

    require(
        failed.returncode == 19,
        "checkMesh failure propagates non-zero status 19; "
        f"actual return code={failed.returncode}; "
        f"stdout={failed.stdout}; "
        f"stderr={failed.stderr}",
    )
    failure_marker.unlink(missing_ok=True)

    require(
        previous_mesh_marker.is_file(),
        "previously accepted polyMesh is restored after failure",
    )

    require(
        previous_mesh_marker.read_text(encoding="utf-8") == "preserve-me\n",
        "restored mesh retains its original contents",
    )

    require(
        not (case / "constant/polyMesh.cfdw-backup").exists(),
        "rollback consumes the backup after restoration",
    )



    # =======================================================================
    # TEST 4: A patch-type update that does not persist must stop deployment.
    # =======================================================================

    accepted_marker = case / "constant/polyMesh/accepted-before-patch-validation.txt"
    accepted_marker.write_text("keep accepted mesh\n", encoding="utf-8")
    patch_failure_marker = case / "system/.cfdw-mock-fail-patch-validation"
    patch_failure_marker.write_text("fail one patch update\n", encoding="utf-8")
    patch_failure = subprocess.run(
        ["bash", script_argument], cwd=case, env=env, text=True,
        capture_output=True, check=False,
    )
    require(
        patch_failure.returncode == 12
        and "failed to apply polyPatch types" in patch_failure.stderr,
        "a patch type that does not persist is rejected before mesh deployment; "
        f"return code={patch_failure.returncode}; stdout={patch_failure.stdout}; stderr={patch_failure.stderr}",
    )
    require(
        accepted_marker.is_file()
        and accepted_marker.read_text(encoding="utf-8") == "keep accepted mesh\n",
        "patch-type verification failure preserves the previously accepted original polyMesh",
    )
    patch_failure_marker.unlink(missing_ok=True)


print(
    "M5 conversion shell mock: clean checkMesh, quality-warning retention, "
    "physical patch mapping, source preservation and rollback passed"
)
