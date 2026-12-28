#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Tests scripts/import-tools.py against a small source repository in a temporary folder."""
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
import unittest.mock

SCRIPT = pathlib.Path(__file__).resolve().parents[2] / "scripts/import-tools.py"
HEADER = "/*! Introduced in OfxGrip\n    0.5.0. */\nOFXGRIP_NAMESPACE_BEGIN\nint one();\nint two();\nint three();\nint four();\nint five();\nint six();\nOFXGRIP_NAMESPACE_END\n"


class ImportTools(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.source = pathlib.Path(folder.name) / "source"
        self.root = pathlib.Path(folder.name) / "root"
        self.header = self.root / "include/aegrip/core/One.hpp"
        self.write(self.source / "include/ofxgrip/core/One.hpp", HEADER)
        self.write(self.source / "src/core/One.cpp", "#include <ofxgrip/core/One.hpp>\n")
        self.write(self.source / "src/core/Two.cpp", "int second;\n")
        self.write(self.source / "tests/core/OneTests.cpp", "using namespace ofxgrip;\n")
        self.git("init", "-q")
        self.commit()

    def write(self, path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8", newline="\n")

    def git(self, *arguments):
        command = ["git", "-C", str(self.source), "-c", "user.name=Test", "-c", "user.email=test@example.com", "-c", "commit.gpgsign=false", "-c", "core.autocrlf=false"]
        return subprocess.run([*command, *arguments], check=True, capture_output=True, text=True).stdout.strip()

    def commit(self, **changes):
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "state")
        config = {"source": "OfxGrip", "commit": self.git("rev-parse", "HEAD"), "units": ["core/One"], "tests": ["core/OneTests.cpp"], **changes}
        self.write(self.root / "scripts/tools.json", json.dumps(config))

    def run_script(self, command, *more, source=None):
        arguments = [sys.executable, str(SCRIPT), command, "--root", str(self.root), "--source", str(source or self.source), *more]
        return subprocess.run(arguments, capture_output=True, text=True)

    def assert_ok(self, result):
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_import_renames_and_states_the_version(self):
        self.assert_ok(self.run_script("import"))
        text = self.header.read_text(encoding="utf-8")
        self.assertIn("Introduced in AEGrip\n    0.1.0.", text)
        self.assertIn("AEGRIP_NAMESPACE_BEGIN", text)
        self.assertEqual((self.root / "tests/core/OneTests.cpp").read_text(encoding="utf-8"), "using namespace aegrip;\n")
        self.assert_ok(self.run_script("check"))

    def test_an_adapter_unit_goes_into_the_adapters_folder_and_namespace(self):
        self.write(self.source / "include/ofxgrip/ofx/components/Mix.hpp", "#pragma once\n\n#include <ofxgrip/core/One.hpp>\n#include <ofxgrip/ofx/effect/Frame.hpp>\nOFXGRIP_NAMESPACE_BEGIN\n")
        self.write(self.source / "src/ofx/components/Mix.cpp", "#include <ofxgrip/ofx/components/Mix.hpp>\n")
        self.commit(adapter=["components/Mix"])
        self.assert_ok(self.run_script("import"))
        text = (self.root / "include/aegrip/adapters/ofxgrip/Mix.hpp").read_text(encoding="utf-8")
        for expected in ("<aegrip/adapters/ofxgrip/Namespace.hpp>", "<aegrip/core/One.hpp>", "<aegrip/adapters/ofxgrip/Frame.hpp>", "AEGRIP_OFXGRIP_NAMESPACE_BEGIN"):
            self.assertIn(expected, text)
        self.assertEqual((self.root / "src/adapters/ofxgrip/Mix.cpp").read_text(encoding="utf-8"), "#include <aegrip/adapters/ofxgrip/Mix.hpp>\n")
        self.assert_ok(self.run_script("check"))

    def test_an_unrecorded_edit_fails_the_check_and_blocks_the_import(self):
        self.assert_ok(self.run_script("import"))
        self.header.write_text(self.header.read_text(encoding="utf-8").replace("two", "deux"), encoding="utf-8", newline="\n")
        self.assertEqual(self.run_script("check").returncode, 1)
        self.assertEqual(self.run_script("check", source=self.root / "none").returncode, 1)
        self.assertEqual(self.run_script("import").returncode, 1)
        self.assertIn("deux", self.header.read_text(encoding="utf-8"))

    def test_a_recorded_edit_survives_a_new_pin(self):
        self.assert_ok(self.run_script("import"))
        self.header.write_text(self.header.read_text(encoding="utf-8").replace("two", "deux"), encoding="utf-8", newline="\n")
        self.assert_ok(self.run_script("record"))
        self.assert_ok(self.run_script("check"))
        self.write(self.source / "include/ofxgrip/core/One.hpp", HEADER.replace("OFXGRIP_NAMESPACE_END", "int seven();\nOFXGRIP_NAMESPACE_END"))
        self.commit()
        self.assertEqual(self.run_script("check").returncode, 1)
        self.assert_ok(self.run_script("import"))
        text = self.header.read_text(encoding="utf-8")
        self.assertIn("deux", text)
        self.assertIn("seven", text)

    def test_an_edit_can_be_recorded_before_a_new_unit_arrives(self):
        self.assert_ok(self.run_script("import"))
        self.header.write_text(self.header.read_text(encoding="utf-8").replace("two", "deux"), encoding="utf-8", newline="\n")
        self.commit_empty(units=["core/One", "core/Two"])
        self.assert_ok(self.run_script("record"))
        self.assertEqual(self.run_script("check").returncode, 1)
        self.assert_ok(self.run_script("import"))
        self.assertIn("deux", self.header.read_text(encoding="utf-8"))
        self.assertTrue((self.root / "src/core/Two.cpp").exists())
        self.assert_ok(self.run_script("check"))

    def test_a_patch_that_no_longer_applies_writes_nothing(self):
        self.assert_ok(self.run_script("import"))
        self.header.write_text(self.header.read_text(encoding="utf-8").replace("two", "deux"), encoding="utf-8", newline="\n")
        self.assert_ok(self.run_script("record"))
        before = self.header.read_bytes()
        self.write(self.source / "include/ofxgrip/core/One.hpp", HEADER.replace("two", "zwei"))
        self.write(self.source / "src/core/One.cpp", "#include <ofxgrip/core/One.hpp>\nint changed;\n")
        self.commit()
        result = self.run_script("import")
        self.assertEqual(result.returncode, 1)
        self.assertIn("does not apply", result.stderr)
        self.assertEqual(self.header.read_bytes(), before)
        self.assertNotIn("changed", (self.root / "src/core/One.cpp").read_text(encoding="utf-8"))

    def test_a_patch_the_source_took_over_is_no_obstacle(self):
        self.assert_ok(self.run_script("import"))
        self.header.write_text(self.header.read_text(encoding="utf-8").replace("two", "deux"), encoding="utf-8", newline="\n")
        self.assert_ok(self.run_script("record"))
        self.write(self.source / "include/ofxgrip/core/One.hpp", HEADER.replace("two", "deux").replace("OFXGRIP_NAMESPACE_END", "int seven();\nOFXGRIP_NAMESPACE_END"))
        self.commit()
        self.assert_ok(self.run_script("import"))
        self.assertIn("seven", self.header.read_text(encoding="utf-8"))
        self.assert_ok(self.run_script("check"))
        self.assertIn("matches its source", self.run_script("record").stdout)

    def test_the_import_keeps_a_file_of_another_origin(self):
        own = self.root / "src/core/One.cpp"
        self.write(own, "int mine;\n")
        self.assertEqual(self.run_script("import").returncode, 1)
        self.assertEqual(own.read_text(encoding="utf-8"), "int mine;\n")

    def test_an_omitted_file_is_not_written(self):
        self.commit_empty(omit=["src/core/One.cpp"])
        self.assert_ok(self.run_script("import"))
        self.assertFalse((self.root / "src/core/One.cpp").exists())

    def test_a_listed_file_is_renamed_and_a_verbatim_folder_keeps_its_bytes(self):
        self.write(self.source / "cmake/OfxGripKernels.cmake", "function(ofxgrip_add_kernels)\n")
        self.write(self.source / "external/lib/a.h", "// OfxGrip's copy\r\n")
        self.write(self.source / "external/lib/b.h", "// left out\n")
        self.commit(files=["cmake/OfxGripKernels.cmake"], verbatim=["external/lib/"], omit=["external/lib/b.h"])
        self.assert_ok(self.run_script("import"))
        self.assertEqual((self.root / "cmake/AEGripKernels.cmake").read_text(encoding="utf-8"), "function(aegrip_add_kernels)\n")
        self.assertEqual((self.root / "external/lib/a.h").read_bytes(), (self.source / "external/lib/a.h").read_bytes())
        self.assertFalse((self.root / "external/lib/b.h").exists())
        self.assert_ok(self.run_script("check"))

    def test_a_setting_that_turns_line_endings_changes_nothing(self):
        setting = {"GIT_CONFIG_COUNT": "1", "GIT_CONFIG_KEY_0": "core.autocrlf", "GIT_CONFIG_VALUE_0": "true"}
        with unittest.mock.patch.dict(os.environ, setting):
            self.assert_ok(self.run_script("import"))
            self.header.write_bytes(self.header.read_bytes().replace(b"two", b"deux"))
            self.assert_ok(self.run_script("record"))
            self.assert_ok(self.run_script("check"))
            edited = self.header.read_bytes()
            self.assert_ok(self.run_script("import"))
        self.assertEqual(self.header.read_bytes(), edited)

    def test_a_listed_file_that_does_not_exist_fails(self):
        self.commit_empty(files=["cmake/None.cmake"])
        self.assertEqual(self.run_script("import").returncode, 1)

    def commit_empty(self, **changes):
        self.write(self.source / "note.txt", "a\n")
        self.commit(**changes)

    def test_the_status_names_changes_and_new_tools(self):
        self.write(self.source / "include/ofxgrip/core/One.hpp", HEADER + "// later\n")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "later")
        result = self.run_script("status", "--commit", "HEAD")
        self.assert_ok(result)
        self.assertIn("changed: include/ofxgrip/core/One.hpp", result.stdout)
        self.assertIn("core/Two", result.stdout)


if __name__ == "__main__":
    unittest.main()
