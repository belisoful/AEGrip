#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Tests that a build embeds a kernel file that was added after the configure step.
The arguments are the cmake program, the generator, the build program, and the C++ compiler."""
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
CMAKE, GENERATOR, MAKE, COMPILER = "cmake", "Ninja", "ninja", "c++"
OPTIONAL = (".spv", ".spirv.json", ".ptx", ".cuda.json", ".cl")

PROJECT = """cmake_minimum_required(VERSION 3.24)
project(KernelFiles CXX)
add_library(aegrip_kernels INTERFACE)
add_library(AEGrip::kernels ALIAS aegrip_kernels)
add_library(holder STATIC holder.cpp)
include("{root}/cmake/AEGripKernels.cmake")
aegrip_add_kernels(TARGET holder KERNELS GripInspect.slang)
add_custom_target(nothing)
"""


class KernelFiles(unittest.TestCase):
    def run_cmake(self, *arguments):
        result = subprocess.run([CMAKE, *map(str, arguments)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_a_file_added_after_the_configure_step_is_embedded(self):
        with tempfile.TemporaryDirectory() as folder:
            root = pathlib.Path(folder).resolve() / "repository"
            project = root / "project"
            build = root / "build"
            shutil.copytree(ROOT / "cmake", root / "cmake")
            (root / "kernels").mkdir()
            shutil.copy(ROOT / "kernels/GripKernel.slang", root / "kernels")
            project.mkdir()
            for file in (ROOT / "tests/fixtures/kernels").glob("GripInspect.*"):
                if not file.name.endswith(OPTIONAL):
                    shutil.copy(file, project)
            (project / "holder.cpp").write_text("int holder() { return 1; }\n", encoding="utf-8")
            (project / "CMakeLists.txt").write_text(PROJECT.format(root=root.as_posix()), encoding="utf-8")
            self.run_cmake("-G", GENERATOR, f"-DCMAKE_MAKE_PROGRAM={MAKE}", f"-DCMAKE_CXX_COMPILER={COMPILER}", "-S", project, "-B", build)
            adapter = build / "holder_kernel_GripInspect.cpp"
            before = adapter.read_text(encoding="utf-8")
            (project / "GripInspect.cl").write_text("kernel void Late() {}\n", encoding="utf-8")
            self.run_cmake("--build", build, "--target", "nothing")
            self.assertNotEqual(adapter.read_text(encoding="utf-8"), before)


if __name__ == "__main__":
    if len(sys.argv) > 4:
        CMAKE, GENERATOR, MAKE, COMPILER = sys.argv[1:5]
    unittest.main(argv=sys.argv[:1])
