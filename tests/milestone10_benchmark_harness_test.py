#!/usr/bin/env python3
"""Regression tests for the additive M10 benchmark and acceptance harness."""
from __future__ import annotations

import csv
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS = ROOT / "scripts"
BENCHMARKS = ROOT / "benchmarks/M10"


class Milestone10HarnessTests(unittest.TestCase):
    def run_script(self, script: Path, *args: str, expect: int = 0) -> subprocess.CompletedProcess[str]:
        result = subprocess.run([sys.executable, str(script), *args], cwd=ROOT,
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                check=False, timeout=20)
        self.assertEqual(result.returncode, expect, msg=result.stdout + result.stderr)
        return result

    def test_source_preflight_covers_2d_and_3d_cases(self) -> None:
        result = self.run_script(SCRIPTS / "validate_milestone10.py", "preflight")
        payload = json.loads(result.stdout)
        self.assertEqual(payload["status"], "PASS")
        self.assertEqual({case["name"] for case in payload["cases"]},
                         {"poiseuille", "cavity", "duct"})
        self.assertEqual(next(c for c in payload["cases"] if c["name"] == "cavity")["dimension"], 2)
        self.assertEqual(next(c for c in payload["cases"] if c["name"] == "duct")["dimension"], 3)

    def test_optional_dfg_cylinder_case_is_audited_as_a_re20_2d_case(self) -> None:
        result = self.run_script(SCRIPTS / "validate_milestone10.py", "preflight", "--include-cylinder")
        payload = json.loads(result.stdout)
        cylinder = next(case for case in payload["cases"] if case["name"] == "dfg_cylinder_re20")
        self.assertEqual(cylinder["dimension"], 2)
        self.assertAlmostEqual(cylinder["reynolds_number"], 20.0)
        geo = (BENCHMARKS / "2D/DFGCylinderRe20/geometry/dfg_cylinder_re20.geo").read_text()
        self.assertIn('Physical Surface("cylinder", 6)', geo)
        self.assertIn('Physical Surface("frontAndBack", 2)', geo)

    def test_dfg_comparator_checks_drag_lift_and_pressure_drop(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            coefficients = tmp / "coefficient.dat"
            probes = tmp / "p"
            coefficients.write_text(
                "# Time Cm Cd Cl\n"
                "1000 0 5.57953523384 0.010618948146\n", encoding="utf-8")
            probes.write_text(
                "# Probe 0 (0.15 0.2 0.0005)\n"
                "# Probe 1 (0.25 0.2 0.0005)\n"
                "1000 0.12 0.00247983303\n", encoding="utf-8")
            result = self.run_script(SCRIPTS / "compare_dfg_cylinder.py",
                                     str(coefficients), str(probes))
            payload = json.loads(result.stdout.split("\nPASS:", 1)[0])
            self.assertAlmostEqual(payload["measured"]["Cd"], 5.57953523384)
            self.assertTrue(all(payload["checks"].values()))

    def test_cavity_has_explicit_2d_moving_lid_and_both_ghia_samples(self) -> None:
        case = BENCHMARKS / "2D/LidDrivenCavity"
        mesh = (case / "system/blockMeshDict").read_text()
        velocity = (case / "0/U").read_text()
        sampling = (case / "system/cfdworkbenchPostProcessingDict").read_text()
        self.assertIn("(128 128 1)", mesh)
        self.assertIn("frontAndBack", mesh)
        self.assertRegex(mesh, r"frontAndBack\s*\{\s*type\s+empty")
        self.assertIn("movingLid", velocity)
        self.assertIn("fixedValue", velocity)
        self.assertIn("value           uniform (1 0 0);", velocity)
        self.assertIn("stationaryWalls", velocity)
        self.assertIn("noSlip", velocity)
        self.assertIn("uCentreline", sampling)
        self.assertIn("vCentreline", sampling)

    def test_3d_duct_is_not_a_2d_empty_extrusion(self) -> None:
        case = BENCHMARKS / "3D/SquareDuct"
        mesh = (case / "system/blockMeshDict").read_text()
        velocity = (case / "0/U").read_text()
        self.assertIn("(120 24 24)", mesh)
        self.assertNotIn("empty", mesh.lower())
        self.assertIn("walls", mesh)
        self.assertIn("noSlip", velocity)
        self.assertIn("midDuct", (case / "system/cfdworkbenchPostProcessingDict").read_text())

    def test_foundation14_postprocess_dicts_have_root_level_function_objects(self) -> None:
        files = (
            BENCHMARKS / "2D/DFGCylinderRe20/system/cfdworkbenchPostProcessingDict",
            BENCHMARKS / "2D/LidDrivenCavity/system/cfdworkbenchPostProcessingDict",
            BENCHMARKS / "3D/SquareDuct/system/cfdworkbenchPostProcessingDict",
            BENCHMARKS / "config/poiseuillePostProcessingDict",
        )
        for path in files:
            content = path.read_text()
            self.assertNotRegex(content, r"(?m)^\s*functions\s*\{")
            self.assertNotRegex(content, r"(?m)^\s*cfdwReadFields\s*\{")
            self.assertNotRegex(content, r"(?m)^\s*type\s+readFields;")

    def test_ghia_reference_data_has_17_points_on_each_centreline(self) -> None:
        for filename, coordinate, value in (
            ("ghia_re100_u.csv", "y_over_L", "u_over_Ulid"),
            ("ghia_re100_v.csv", "x_over_L", "v_over_Ulid"),
        ):
            with (BENCHMARKS / "reference" / filename).open(newline="") as stream:
                reader = csv.DictReader(stream)
                rows = list(reader)
            self.assertEqual(len(rows), 17)
            self.assertIn(coordinate, reader.fieldnames)
            self.assertIn(value, reader.fieldnames)

    def test_ghia_comparator_passes_exact_reference_profiles(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            profiles = []
            for stem, coordinate, value in (
                ("u", "y_over_L", "u_over_Ulid"),
                ("v", "x_over_L", "v_over_Ulid"),
            ):
                source = BENCHMARKS / "reference" / f"ghia_re100_{stem}.csv"
                profile = tmp / f"{stem}.csv"
                with source.open(newline="") as src, profile.open("w", newline="") as dst:
                    rows = list(csv.DictReader(src))
                    writer = csv.writer(dst)
                    writer.writerow(("coordinate", "velocity"))
                    for row in rows:
                        writer.writerow((row[coordinate], row[value]))
                profiles.append(profile)
            result = self.run_script(SCRIPTS / "compare_ghia_cavity.py",
                                     "--u-profile", str(profiles[0]),
                                     "--v-profile", str(profiles[1]),
                                     "--max-rms-error", "1e-8", "--max-abs-error", "1e-8")
            payload = json.loads(result.stdout.split("\nPASS:", 1)[0])
            self.assertLess(payload["u_centerline"]["rms_error_over_lid_speed"], 1e-12)
            self.assertLess(payload["v_centerline"]["max_abs_error_over_lid_speed"], 1e-12)

    def test_ghia_comparator_fails_a_corrupted_profile(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            profile_paths = []
            for name, ref_name in (("u", "ghia_re100_u.csv"), ("v", "ghia_re100_v.csv")):
                with (BENCHMARKS / "reference" / ref_name).open(newline="") as stream:
                    rows = list(csv.DictReader(stream))
                path = tmp / f"{name}.csv"
                with path.open("w", newline="") as stream:
                    writer = csv.writer(stream)
                    writer.writerow(("coordinate", "velocity"))
                    for i, row in enumerate(rows):
                        coord_key = "y_over_L" if name == "u" else "x_over_L"
                        val_key = "u_over_Ulid" if name == "u" else "v_over_Ulid"
                        value = float(row[val_key]) + (0.5 if i == 8 else 0.0)
                        writer.writerow((row[coord_key], value))
                profile_paths.append(path)
            self.run_script(SCRIPTS / "compare_ghia_cavity.py",
                            "--u-profile", str(profile_paths[0]),
                            "--v-profile", str(profile_paths[1]),
                            "--max-rms-error", "0.01", "--max-abs-error", "0.02", expect=1)

    def test_foam_raw_converter_selects_explicit_vector_component(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            raw = tmp / "sample_U.xy"
            raw.write_text(
                "# y Ux Uy Uz\n"
                "0.0 (0 0 0)\n"
                "0.5 (2.0 -1.0 0)\n"
                "1.0 (0 0 0)\n", encoding="utf-8")
            out = tmp / "profile.csv"
            self.run_script(SCRIPTS / "foam_sets_to_csv.py", str(raw), str(out),
                            "--coordinate-index", "0", "--value-index", "1")
            with out.open(newline="") as stream:
                rows = list(csv.DictReader(stream))
            self.assertEqual(len(rows), 3)
            self.assertAlmostEqual(float(rows[1]["velocity"]), 2.0)

    def test_foam_raw_converter_rejects_duplicate_sample_coordinates(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            raw = tmp / "duplicate.xy"
            raw.write_text("0 (0 0 0)\n0.5 (1 0 0)\n0.5 (1 0 0)\n", encoding="utf-8")
            self.run_script(SCRIPTS / "foam_sets_to_csv.py", str(raw), str(tmp / "out.csv"), expect=2)

    def test_rectangular_duct_comparator_matches_exact_series(self) -> None:
        # Use the benchmark's exact closed-form series to generate a mathematical
        # comparator self-test. This is a unit test of the comparator, not CFD data.
        sys.path.insert(0, str(SCRIPTS))
        try:
            from compare_rectangular_duct import exact_velocity
        finally:
            sys.path.pop(0)
        with tempfile.TemporaryDirectory() as directory:
            profile = Path(directory) / "duct.csv"
            with profile.open("w", newline="") as stream:
                writer = csv.writer(stream)
                writer.writerow(("y_m", "Ux_m_per_s"))
                for i in range(101):
                    y = 0.02 * i / 100
                    u = exact_velocity(y, 0.01, 0.02, 0.02, 1e-5, 0.06, 2.0)
                    writer.writerow((f"{y:.12g}", f"{u:.12g}"))
            result = self.run_script(SCRIPTS / "compare_rectangular_duct.py", str(profile),
                                     "--max-relative-l2", "1e-8")
            payload = json.loads(result.stdout.split("\nPASS:", 1)[0])
            self.assertLess(payload["relative_profile_l2_error"], 1e-8)

    def test_runner_shell_syntax(self) -> None:
        script = SCRIPTS / "run-milestone10-foundation14.sh"
        if os.name == "nt":
            bash = shutil.which("bash")
            if not bash:
                self.skipTest("Bash is unavailable on this Windows host")
            identity = str(Path(bash).resolve()).replace("\\", "/").lower()
            if "/git/" in identity:
                cygpath = shutil.which("cygpath")
                if not cygpath:
                    self.skipTest("Git Bash cygpath is unavailable")
                script_arg = subprocess.run([cygpath, "-u", str(script)], check=True,
                                            text=True, capture_output=True).stdout.strip()
            else:
                wsl = shutil.which("wsl.exe") or shutil.which("wsl")
                if not wsl:
                    self.skipTest("WSL path conversion is unavailable")
                script_arg = subprocess.run([wsl, "-e", "wslpath", "-a", str(script)],
                                             check=True, text=True, capture_output=True).stdout.strip()
            command = [bash, "-n", script_arg]
        else:
            command = ["bash", "-n", str(script)]
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, check=False)
        self.assertEqual(result.returncode, 0, msg=result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
