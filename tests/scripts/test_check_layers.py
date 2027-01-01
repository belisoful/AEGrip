#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Tests cmake/AEGripCheckLayers.cmake on small trees. The first argument is the cmake program."""
import ctypes
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
CMAKE = "cmake"


class CheckLayers(unittest.TestCase):
    def check(self, files, spelled=str):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder)
            (root / "cmake").mkdir()
            shutil.copy(ROOT / "cmake/AEGripCheckLayers.cmake", root / "cmake")
            (root / "cmake/AEGripLayers.cmake").write_text(
                "set(AEGRIP_LAYER_ORDER tools stores ae/host ae/effect ae/ext ae/features ae/archetypes ae/bridge adapters)\n"
                "set(AEGRIP_LAYER_TOOLS core/Types)\nset(AEGRIP_LAYER_STORES)\n", encoding="utf-8")
            for path, text in {"include/aegrip/core/Types.hpp": "", **files}.items():
                (root / path).parent.mkdir(parents=True, exist_ok=True)
                (root / path).write_text(text, encoding="utf-8")
            return subprocess.run([CMAKE, f"-DAEGRIP_ROOT={spelled(root)}", "-P", str(root / "cmake/AEGripCheckLayers.cmake")], capture_output=True, text=True)

    def assert_problem(self, files, words):
        result = self.check(files)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(words, " ".join(result.stderr.split()))

    def test_includes_that_point_down_pass(self):
        result = self.check({
            "include/aegrip/ae/effect/Effect.hpp": "#include <aegrip/core/Types.hpp>\n#include <vector>\n",
            "include/aegrip/ae/ui/Overlay.hpp": "#include <aegrip/ae/effect/Effect.hpp>\n",
            "src/ae/bridge/Entry.cpp": "#include <aegrip/ae/effect/Effect.hpp>\n#include \"AE_Effect.h\"\n#include <PrSDKGPUFilter.h>\n",
            "include/aegrip/adapters/fxgrip/Effect.hpp": "#include <aegrip/ae/effect/Effect.hpp>\n",
        })
        self.assertEqual(result.returncode, 0, result.stderr)

    def test_an_include_that_points_up_fails(self):
        self.assert_problem({"include/aegrip/core/Types.hpp": "#include <aegrip/ae/effect/Effect.hpp>\n", "include/aegrip/ae/effect/Effect.hpp": ""}, "ae/effect, a layer above")

    def test_only_the_bridge_includes_an_adobe_header(self):
        for header in ("AE_Effect.h", "AEConfig.h", "PrSDKPixelFormat.h", "SPBasic.h", "Headers/AE_EffectCB.h"):
            self.assert_problem({"src/ae/effect/Effect.cpp": f"#include \"{header}\"\n"}, "an Adobe header")

    def test_an_adapter_stays_on_the_public_api(self):
        adapter = "include/aegrip/adapters/fxgrip/Effect.hpp"
        self.assert_problem({adapter: "#include <aegrip/adapters/ofxgrip/Effect.hpp>\n", "include/aegrip/adapters/ofxgrip/Effect.hpp": ""}, "the other adapter")
        self.assert_problem({adapter: "#include <aegrip/raw/Suites.hpp>\n", "include/aegrip/raw/Suites.hpp": ""}, "the bridge")
        self.assert_problem({"src/adapters/fxgrip/Effect.cpp": "#include \"../../ae/effect/Private.hpp\"\n", "src/ae/effect/Private.hpp": ""}, "a private header")

    @unittest.skipUnless(sys.platform == "win32", "only Windows has short names")
    def test_a_short_name_of_the_root_changes_nothing(self):
        def short(root):
            name = ctypes.create_unicode_buffer(1024)
            self.assertNotEqual(ctypes.windll.kernel32.GetShortPathNameW(str(root), name, len(name)), 0)
            return name.value

        files = {"src/adapters/fxgrip/Effect.cpp": "#include \"../../ae/effect/Private.hpp\"\n", "src/ae/effect/Private.hpp": ""}
        result = self.check(files, short)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("a private header", " ".join(result.stderr.split()))

    def test_no_file_includes_a_sibling_library(self):
        for header in ("ofxgrip/core/Types.hpp", "FxGrip/FxGrip.h", "ofxImageEffect.h"):
            self.assert_problem({"src/adapters/ofxgrip/Effect.cpp": f"#include <{header}>\n"}, "a sibling library")

    def test_a_file_outside_the_lists_fails(self):
        self.assert_problem({"src/core/New.cpp": ""}, "belongs to no layer")
        self.assert_problem({"src/ae/host/Profile.cpp": "#include <aegrip/other/New.hpp>\n"}, "a file of no layer")


if __name__ == "__main__":
    if len(sys.argv) > 1:
        CMAKE = sys.argv.pop(1)
    unittest.main()
