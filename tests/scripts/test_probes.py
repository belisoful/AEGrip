#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Tests scripts/probes.py and scripts/probe-report.py, and that the run list leaves out no question."""
import importlib.util
import json
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
INSTALL = ROOT / "scripts/probes.py"
REPORT = ROOT / "scripts/probe-report.py"


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem.replace("-", "_"), path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def text(path):
    return (ROOT / path).read_text(encoding="utf-8")


def questions():
    return re.findall(r"^\| (L-\d\d) \|", text("Docs/Plan.md"), re.MULTILINE)


def quirks():
    return sorted(set(re.findall(r"Q-(?:AE|PPRO|ADOBE-ANY)-\d{3}", text("src/ae/host/Quirks.cpp"))))


def covered():
    """The IDs of the run list, with the ones inside a range such as `L-49 to L-52`."""
    live = text("Docs/Live.md").split("## 4.", 1)[1]
    return set(re.findall(r"L-\d\d|Q-(?:AE|PPRO|ADOBE-ANY)-\d{3}", live))


class RunList(unittest.TestCase):
    def test_the_questions_are_numbered_in_order(self):
        self.assertEqual(questions(), [f"L-{number:02}" for number in range(1, len(questions()) + 1)])
        self.assertGreater(len(questions()), 50)

    def test_every_question_and_quirk_has_a_step(self):
        self.assertGreater(len(quirks()), 50)
        self.assertEqual(sorted(set(questions() + quirks()) - covered()), [])

    def test_every_id_of_the_run_list_exists(self):
        self.assertEqual(sorted(covered() - set(questions() + quirks())), [])

    def test_every_bundle_of_the_run_list_can_be_installed(self):
        names = set(re.findall(r"`(?:scripts/probes\.py install )?(Probe[A-Z]\w+)", text("Docs/Live.md")))
        self.assertTrue(names)
        self.assertEqual(sorted(names - set(load(INSTALL).KNOWN)), [])

    def test_the_script_knows_every_probe_of_the_build(self):
        built = {f"Probe{name}" for name in re.findall(r"^aegrip_add_probe\((\w+)", text("probes/CMakeLists.txt"), re.MULTILINE)}
        module = load(INSTALL)
        self.assertEqual(built, set(module.PROBES + module.BY_NAME_ONLY))


    def test_the_run_list_names_the_files_that_the_script_makes(self):
        script = text("scripts/live-media.swift")
        made = {f"{name}.mov" for name in re.findall(r'Clip\(name: "(\w+)"', script)} | set(re.findall(r'"([A-Z]\w+\.png)"', script))
        self.assertEqual(len(made), 5)
        self.assertEqual(set(re.findall(r"`(\w+\.(?:mov|png))`", text("Docs/Live.md"))), made)


class Report(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.logs = pathlib.Path(folder.name)

    def write(self, name, *lines):
        (self.logs / name).write_text("".join(line if isinstance(line, str) else json.dumps(line) + "\n" for line in lines), encoding="utf-8")

    def run_script(self, *arguments):
        return subprocess.run([sys.executable, str(REPORT), "--logs", str(self.logs), *arguments], capture_output=True, text=True, encoding="utf-8")

    def test_every_id_exists(self):
        self.assertEqual(sorted(set(load(REPORT).EVIDENCE) - set(questions() + quirks())), [])

    def test_every_event_is_one_that_its_probe_writes(self):
        shared = "".join(path.read_text(encoding="utf-8") for path in (ROOT / "probes/common").glob("*.?pp"))
        folders = {"ProjectOld": "Project"}
        for identifier, looks in load(REPORT).EVIDENCE.items():
            for look in looks:
                for probe in look.probes:
                    own = "" if probe == "*" else "".join(path.read_text(encoding="utf-8") for path in (ROOT / "probes" / folders.get(probe, probe)).glob("Probe*.cpp"))
                    self.assertTrue(f'"{look.event}"' in shared + own, f"{identifier}: {probe} writes no {look.event}")

    def test_equal_rows_are_counted_once(self):
        self.write("Pixels-1-1.jsonl", {"event": "output", "world": {"origin": [0, 0], "width": 40}}, {"event": "output", "world": {"origin": [0, 0], "width": 40}}, {"event": "output", "world": {"origin": [-5, 0], "width": 50}})
        result = self.run_script("L-12")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertRegex(result.stdout, r"2 × Pixels: world\.origin=\[0, 0\]  world\.width=40")
        self.assertRegex(result.stdout, r"1 × Pixels: world\.origin=\[-5, 0\]")

    def test_the_last_of_many_rows_is_printed(self):
        self.write("Pixels-1-1.jsonl", *({"event": "filter_render", "ms": number, "footprint": number} for number in range(2000)))
        result = self.run_script("L-18")
        self.assertIn("footprint=0\n", result.stdout)
        self.assertIn("footprint=1999\n", result.stdout)
        self.assertRegex(result.stdout, r"footprint=9\d\d\n")
        self.assertIn("1976 more", result.stdout)

    def test_a_condition_keeps_other_lines_out(self):
        self.write("Clip-1-1.jsonl", {"event": "call", "name": "RENDER", "extra": {"layer_width": 1}}, {"event": "call", "name": "USER_CHANGED_PARAM", "extra": {"layer_width": 2}})
        result = self.run_script("L-47")
        self.assertIn("extra.layer_width=2", result.stdout)
        self.assertNotIn("extra.layer_width=1", result.stdout)

    def test_a_line_that_a_crash_cut_off_is_counted(self):
        self.write("Scene-1-1.jsonl", {"event": "progress_ended", "cancelled": True}, '{"event":"camera","ms":')
        result = self.run_script()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("1 lines are cut off", result.stdout)
        self.assertIn("cancelled=true", result.stdout)
        self.assertIn("Nothing logged yet for L-01", result.stdout)

    def test_an_id_without_a_log_says_so(self):
        self.write("Scene-1-1.jsonl", {"event": "start"})
        self.assertIn("Live.md", self.run_script("L-02").stderr)


class Install(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.build = pathlib.Path(folder.name) / "build"
        self.shared = pathlib.Path(folder.name) / "shared"
        self.shared.mkdir()
        self.module = load(INSTALL)
        self.suffix = self.module.suffix()
        for name in self.module.KNOWN:
            parent = self.build / ("plugins/" + name if name in self.module.SAMPLES else "probes")
            parent.mkdir(parents=True, exist_ok=True)
            if sys.platform == "win32":
                (parent / (name + self.suffix)).write_text(name)
            else:
                (parent / (name + self.suffix) / "Contents").mkdir(parents=True)
                (parent / (name + self.suffix) / "Contents/PkgInfo").write_text(name)

    def run_script(self, *arguments):
        return subprocess.run([sys.executable, str(INSTALL), *arguments, "--build", str(self.build), "--to", str(self.shared)], capture_output=True, text=True)

    def present(self):
        folder = self.shared / self.module.SUBFOLDER
        return sorted(path.name.removesuffix(self.suffix) for path in folder.iterdir()) if folder.exists() else []

    def test_install_leaves_out_the_builds_that_can_do_harm(self):
        self.assertEqual(self.run_script("install").returncode, 0)
        self.assertEqual(self.present(), sorted(self.module.SAMPLES + self.module.PROBES))
        self.assertEqual(self.run_script("install").returncode, 0, "a second install replaces the first")

    def test_the_old_and_the_new_release_replace_each_other(self):
        self.run_script("install", "ProbeProjectOld")
        self.assertEqual(self.present(), ["ProbeProjectOld"])
        self.run_script("install", "ProbeProject")
        self.assertEqual(self.present(), ["ProbeProject"])
        self.assertNotEqual(self.run_script("install", "ProbeProject", "ProbeProjectOld").returncode, 0)

    def test_remove_leaves_other_files_alone(self):
        self.run_script("install")
        stranger = self.shared / self.module.SUBFOLDER / "Other.txt"
        stranger.write_text("not ours")
        (self.shared / "Neighbor.plugin").mkdir()
        self.assertEqual(self.run_script("remove").returncode, 0)
        self.assertEqual(self.present(), ["Other.txt"])
        self.assertTrue((self.shared / "Neighbor.plugin").exists())
        stranger.unlink()
        self.run_script("remove")
        self.assertFalse((self.shared / self.module.SUBFOLDER).exists())

    def test_a_missing_build_or_folder_changes_nothing(self):
        self.assertNotEqual(self.run_script("install", "Nothing").returncode, 0)
        self.build = self.build / "elsewhere"
        self.assertNotEqual(self.run_script("install").returncode, 0)
        self.assertEqual(self.present(), [])


if __name__ == "__main__":
    unittest.main()
