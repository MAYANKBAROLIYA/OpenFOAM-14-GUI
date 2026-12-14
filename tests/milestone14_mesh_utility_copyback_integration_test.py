#!/usr/bin/env python3
"""Execute the real WSL utility wrapper against a fake snappyHexMesh command.

The fake DrvFS stat result and a one-shot mv failure reproduce the reported
Windows-mounted directory-rename error while keeping the test self-contained.
"""
from __future__ import annotations

from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/backends/openfoam/wsl_utils.cpp").read_text(encoding="utf-8")
match = re.search(r'static const std::string wrapper = R"CFDW\((.*?)\)CFDW";', source, re.S)
if not match:
    raise SystemExit("FAIL: could not extract the production WSL utility wrapper")
wrapper = match.group(1)


def write_executable(path: Path, content: str) -> None:
    path.write_text(content, encoding="utf-8")
    path.chmod(0o755)


def run_case(root: Path, *, fail_copy: bool = False, fs_type: str = "9p", deny_directory_rename: bool = True) -> subprocess.CompletedProcess[str]:
    case = root / ("CFD case with spaces" + (" rollback" if fail_copy else ""))
    constant = case / "constant"
    old_mesh = constant / "polyMesh"
    old_mesh.mkdir(parents=True)
    (old_mesh / "old-boundary").write_text("previous mesh must survive\n", encoding="utf-8")

    fake_bin = root / ("fake-bin-rollback" if fail_copy else "fake-bin-success")
    fake_bin.mkdir()
    write_executable(fake_bin / "stat", f"""#!/bin/sh
if [ \"$1\" = \"-f\" ] && [ \"$2\" = \"-c\" ]; then echo {fs_type}; exit 0; fi
exec /usr/bin/stat \"$@\"
""")
    write_executable(fake_bin / "sleep", "#!/bin/sh\nexit 0\n")
    write_executable(fake_bin / "mv", """#!/bin/bash
src=\"${@: -2:1}\"
dst=\"${@: -1}\"
if [ \"${CFDW_TEST_DENY_MV:-0}\" = \"1\" ]; then
  case \"$src\" in
    */.polyMesh.cfdw-new.*)
      case \"$dst\" in
        */constant/polyMesh) echo \"simulated WSL/Windows directory rename permission denied\" >&2; exit 1 ;;
      esac ;;
  esac
fi
exec /usr/bin/mv \"$@\"
""")
    if fail_copy:
        write_executable(fake_bin / "cp", """#!/bin/bash
dst=\"${@: -1}\"
case \"$dst\" in */constant/polyMesh/) echo \"simulated copy denial\" >&2; exit 1 ;; esac
exec /usr/bin/cp \"$@\"
""")

    bashrc = root / ("fake-openfoam-rollback.bashrc" if fail_copy else "fake-openfoam-success.bashrc")
    deny_mv = "1" if deny_directory_rename else "0"
    bashrc.write_text(
        f'export PATH="{fake_bin}:$PATH"\nexport CFDW_TEST_DENY_MV="{deny_mv}"\n',
        encoding="utf-8",
    )
    program_dir = root / ("fake-program-rollback" if fail_copy else "fake-program-success")
    program_dir.mkdir()
    fake_program = program_dir / "snappyHexMesh"
    write_executable(fake_program, """#!/bin/bash
rm -rf constant/polyMesh
mkdir -p constant/polyMesh
printf 'new-points\\n' > constant/polyMesh/points
printf 'new-boundary\\n' > constant/polyMesh/boundary
chmod 750 constant/polyMesh
exit 0
""")

    return subprocess.run(
        ["bash", "-c", wrapper, "cfdworkbench-test", str(bashrc), str(case), str(fake_program)],
        text=True, capture_output=True, timeout=30, check=False,
    )


with tempfile.TemporaryDirectory(prefix="cfdw-copyback-success-") as tmp:
    root = Path(tmp)
    result = run_case(root)
    case = root / "CFD case with spaces" / "constant" / "polyMesh"
    assert result.returncode == 0, f"fallback copy-back should succeed:\n{result.stdout}\n{result.stderr}"
    assert (case / "points").read_text(encoding="utf-8") == "new-points\n"
    assert (case / "boundary").read_text(encoding="utf-8") == "new-boundary\n"
    assert not (case / "old-boundary").exists()
    assert (case.stat().st_mode & 0o777) == 0o750, "copy fallback must preserve polyMesh directory permissions"
    assert "Windows-mounted directory rename was denied" in result.stderr
    assert "transactionally copied constant/polyMesh" in result.stderr
    print("PASS: Windows-mounted rename denial falls back to verified directory-content copy")

with tempfile.TemporaryDirectory(prefix="cfdw-copyback-ext4-") as tmp:
    root = Path(tmp)
    result = run_case(root, fs_type="ext2/ext4", deny_directory_rename=False)
    case = root / "CFD case with spaces" / "constant" / "polyMesh"
    assert result.returncode == 0, f"native WSL atomic commit should succeed:\n{result.stderr}"
    assert (case / "points").read_text(encoding="utf-8") == "new-points\n"
    assert not (case / "old-boundary").exists()
    assert (case.stat().st_mode & 0o777) == 0o750
    assert "Windows-mounted directory rename was denied" not in result.stderr
    print("PASS: native WSL filesystem retains the fast atomic directory-rename path")

with tempfile.TemporaryDirectory(prefix="cfdw-copyback-rollback-") as tmp:
    root = Path(tmp)
    result = run_case(root, fail_copy=True)
    case = root / "CFD case with spaces rollback" / "constant" / "polyMesh"
    assert result.returncode == 76, f"failed synchronization should return 76:\n{result.stderr}"
    assert (case / "old-boundary").read_text(encoding="utf-8") == "previous mesh must survive\n"
    assert not (case / "points").exists()
    assert "generated mesh candidate retained" in result.stderr
    print("PASS: failed fallback restores the previous mesh and retains the new candidate")
