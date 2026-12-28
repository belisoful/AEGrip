#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Copies the host-neutral tools from a pinned OfxGrip commit (Docs/Layering.md, section 7).

  scripts/import-tools.py import   Write every listed file: source, renames, then AEGrip's patch.
  scripts/import-tools.py record   Store the edits made to imported files as patches.
  scripts/import-tools.py check    Fail when an imported file differs from its recorded state.
  scripts/import-tools.py status   List what changed in OfxGrip since the pin, and tools not taken.

scripts/tools.json lists the commit, the units, the tests, single files under "files", and files that
keep every byte and their path under "verbatim". "adapter" lists the units of OfxGrip's native layer that
the OfxGrip adapter takes. They go to adapters/ofxgrip/, without their folder, into its namespace. A name that ends in a slash is a whole folder.
"omit" names the files to leave out. scripts/patches/ holds one patch per changed file. scripts/tools.lock.json holds the digest of each imported file, so `check` needs no
OfxGrip checkout. With one present, `check` also builds each file again and compares it.
"""
import argparse
import hashlib
import json
import pathlib
import re
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
RENAMES = (
    ("OFXGRIP", "AEGRIP"), ("OfxGrip", "AEGrip"), ("ofxgrip", "aegrip"),
    # The native layer's folders. The FxGrip adapter's shared files include a few of its headers.
    ("ofx/host/", "ae/host/"), ("ofx/features/", "ae/features/"), ("ofx/components/", "ae/effect/"),
)
# The files of the OfxGrip adapter lie in one folder and in a namespace of their own.
ADAPTER_RENAMES = (
    ("ofxgrip/ofx/components/Priority", "aegrip/ae/effect/Priority"), ("ofxgrip/ofx/host/", "aegrip/ae/host/"),
    *((f"ofxgrip/ofx/{folder}/", "@adapter@/") for folder in ("api", "archetypes", "components", "effect", "features")),
    ("OFXGRIP_NAMESPACE", "AEGRIP_OFXGRIP_NAMESPACE"), ("ofxgrip::", "aegrip::@ofx@::"),
    ("OFXGRIP", "AEGRIP"), ("OfxGrip", "AEGrip"), ("ofxgrip", "aegrip"),
    ("AEGRIP_AEGRIP_NAMESPACE", "AEGRIP_OFXGRIP_NAMESPACE"), ("@ofx@", "ofxgrip"), ("@adapter@", "aegrip/adapters/ofxgrip"),
    ("#pragma once\n\n", "#pragma once\n\n#include <aegrip/adapters/ofxgrip/Namespace.hpp>\n\n"),
)
# Git for Windows turns line endings on its own, also in the files it patches.
GIT = ("git", "-c", "core.autocrlf=false")
SUFFIXES = (".hpp", ".cpp", ".mm")
# A version of OfxGrip becomes the one a tool arrives in. The gap may hold a line break inside a comment.
VERSION = re.compile(r"(\bOfxGrip)(\s+)\d+\.\d+\.\d+")


class ImportProblem(Exception):
    """A problem the developer has to solve."""


def digest(data):
    return hashlib.sha256(data).hexdigest()


def rename(text, renames=RENAMES):
    text = VERSION.sub(r"\g<1>\g<2>0.1.0", text)
    for old, new in renames:
        text = text.replace(old, new)
    return text


class Importer:
    def __init__(self, root, source):
        self.root = pathlib.Path(root)
        self.source = pathlib.Path(source)
        self.config = json.loads((self.root / "scripts/tools.json").read_text(encoding="utf-8"))
        self.lock_path = self.root / "scripts/tools.lock.json"
        self.lock = json.loads(self.lock_path.read_text(encoding="utf-8")) if self.lock_path.exists() else {}
        self.patches = self.root / "scripts/patches"
        self.contents = {}

    # ---- the source repository ----

    def git(self, *arguments, given=None):
        result = subprocess.run(["git", "-C", str(self.source), *arguments], input=given, capture_output=True)
        if result.returncode != 0:
            raise ImportProblem(f"git {' '.join(arguments)}: {result.stderr.decode(errors='replace').strip()}")
        return result.stdout

    def has_source(self):
        try:
            self.git("cat-file", "-e", self.config["commit"] + "^{commit}")
        except (ImportProblem, OSError):
            return False
        return True

    def tree(self, commit):
        return self.git("ls-tree", "-r", "--name-only", commit).decode().split("\n")

    def pairs(self):
        """The source path and the path here of every listed file."""
        tree = set(self.tree(self.config["commit"]))
        pairs = []
        for unit in self.config["units"]:
            found = [f"{base}/{unit}{suffix}" for base in ("include/ofxgrip", "src") for suffix in SUFFIXES]
            found = [path for path in found if path in tree and path not in self.config.get("omit", [])]
            if not found:
                raise ImportProblem(f"{unit} is not in OfxGrip at {self.config['commit']}")
            pairs += [(path, rename(path)) for path in found]
        pairs += self.adapter_pairs(tree)
        for test in self.config["tests"]:
            path = f"tests/{test}"
            if path not in tree:
                raise ImportProblem(f"{path} is not in OfxGrip at {self.config['commit']}")
            pairs.append((path, path))
        pairs += [(path, rename(path)) for path in self.listed("files", tree)]
        pairs += [(path, path) for path in self.listed("verbatim", tree)]
        return pairs

    def adapter_pairs(self, tree):
        pairs = []
        for unit in self.config.get("adapter", []):
            name = unit.rsplit("/", 1)[-1]
            bases = (("include/ofxgrip/ofx", "include/aegrip/adapters/ofxgrip"), ("src/ofx", "src/adapters/ofxgrip"))
            found = [(f"{base}/{unit}{suffix}", f"{target}/{name}{suffix}") for base, target in bases for suffix in SUFFIXES]
            found = [pair for pair in found if pair[0] in tree and pair[0] not in self.config.get("omit", [])]
            if not found:
                raise ImportProblem(f"ofx/{unit} is not in OfxGrip at {self.config['commit']}")
            pairs += found
        return pairs

    def is_adapter(self, source_path):
        name = re.sub(r"^(include/ofxgrip|src)/ofx/|\.[a-z]+$", "", source_path)
        return name in self.config.get("adapter", [])

    def listed(self, key, tree):
        out = []
        for name in self.config.get(key, []):
            found = sorted(path for path in tree if path == name or (name.endswith("/") and path.startswith(name)))
            if not found:
                raise ImportProblem(f"{name} is not in OfxGrip at {self.config['commit']}")
            out += [path for path in found if path not in self.config.get("omit", [])]
        return out

    def is_verbatim(self, source_path):
        return any(source_path == name or (name.endswith("/") and source_path.startswith(name)) for name in self.config.get("verbatim", []))

    def load(self, source_paths):
        """Reads files of the pinned commit with one git process. One process per file takes minutes on Windows."""
        answer = self.git("cat-file", "--batch", given="".join(f"{self.config['commit']}:{path}\n" for path in source_paths).encode("utf-8"))
        at = 0
        for path in source_paths:
            end = answer.index(b"\n", at)
            header = answer[at:end].split(b" ")
            if len(header) != 3 or header[1] != b"blob":
                raise ImportProblem(f"{path} is not a file in OfxGrip at {self.config['commit']}")
            at = end + 1 + int(header[2])
            self.contents[path] = answer[end + 1:at]
            at += 1

    def renamed(self, source_path):
        if source_path not in self.contents:
            self.load([source_path])
        data = self.contents[source_path]
        if self.is_verbatim(source_path):
            return data
        text = data.decode("utf-8")
        return rename(text, ADAPTER_RENAMES if self.is_adapter(source_path) else RENAMES).encode("utf-8")

    # ---- patches ----

    def patch_path(self, path):
        return self.patches / (path + ".patch")

    def patched(self, path, base):
        patch = self.patch_path(path)
        if not patch.exists():
            return base
        # git apply runs in a folder outside every repository, where it touches only this file.
        with tempfile.TemporaryDirectory() as folder:
            target = pathlib.Path(folder) / path
            target.parent.mkdir(parents=True)
            target.write_bytes(base)
            apply = [*GIT, "apply", "-p1", "--whitespace=nowarn", str(patch.resolve())]
            result = subprocess.run(apply, cwd=folder, capture_output=True)
            if result.returncode != 0:
                # OfxGrip took the change over: the patch comes off the source, so the source holds all of it.
                if subprocess.run([*apply, "--reverse", "--check"], cwd=folder, capture_output=True).returncode == 0:
                    return base
                raise ImportProblem(f"the patch for {path} does not apply: {result.stderr.decode(errors='replace').strip()}")
            return target.read_bytes()

    def patched_together(self, bases):
        """What `patched` gives for each file, with one git process for all patches."""
        patches = {path: self.patch_path(path).read_bytes() for path in bases if self.patch_path(path).exists()}
        # A patch that names another file takes the way of its own, which fails.
        alone = all(data.startswith(f"diff --git a/{path} b/{path}\n".encode("utf-8")) and data.count(b"\ndiff --git ") == 0 for path, data in patches.items())
        if patches and alone:
            with tempfile.TemporaryDirectory() as folder:
                for path in patches:
                    target = pathlib.Path(folder) / path
                    target.parent.mkdir(parents=True, exist_ok=True)
                    target.write_bytes(bases[path])
                apply = [*GIT, "apply", "-p1", "--whitespace=nowarn", "-"]
                if subprocess.run(apply, cwd=folder, input=b"".join(patches.values()), capture_output=True).returncode == 0:
                    return {path: (pathlib.Path(folder) / path).read_bytes() if path in patches else base for path, base in bases.items()}
        # One patch does not apply, and git then applies none. One by one tells which, and why.
        return {path: self.patched(path, base) for path, base in bases.items()}

    def built(self, pairs):
        """The bytes the import writes, by the path here."""
        self.load([source for source, _ in pairs])
        return self.patched_together({path: self.renamed(source) for source, path in pairs})

    def make_patch(self, path, base, current):
        with tempfile.TemporaryDirectory() as folder:
            for side, data in (("a", base), ("b", current)):
                target = pathlib.Path(folder) / side / path
                target.parent.mkdir(parents=True)
                target.write_bytes(data)
            result = subprocess.run([*GIT, "diff", "--no-index", "--no-color", "--no-ext-diff", "--no-prefix", f"a/{path}", f"b/{path}"], cwd=folder, capture_output=True)
            if result.returncode != 1:
                raise ImportProblem(f"git diff failed for {path}: {result.stderr.decode(errors='replace').strip()}")
            # The index line changes with git's settings and carries nothing the patch needs.
            return b"".join(line for line in result.stdout.splitlines(keepends=True) if not line.startswith(b"index "))

    # ---- commands ----

    def write_lock(self, files):
        self.lock = {"commit": self.config["commit"], "files": dict(sorted(files.items()))}
        self.lock_path.write_text(json.dumps(self.lock, indent=2) + "\n", encoding="utf-8", newline="\n")

    def edited(self):
        """The imported files whose bytes are not the recorded ones."""
        out = []
        for path, expected in self.lock.get("files", {}).items():
            file = self.root / path
            if not file.exists():
                out.append((path, "is missing"))
            elif digest(file.read_bytes()) != expected:
                out.append((path, "is edited"))
        return out

    def run_import(self):
        blocked = [path for path, why in self.edited() if why == "is edited"]
        if blocked:
            raise ImportProblem("run `record` first, or the import would lose the edits in:\n  " + "\n  ".join(blocked))
        # Everything is built before the first file is written.
        built = self.built(self.pairs())
        known = self.lock.get("files", {})
        for path, data in built.items():
            file = self.root / path
            if path not in known and file.exists() and file.read_bytes() != data:
                raise ImportProblem(f"{path} exists and is not an imported file")
        for path, data in built.items():
            file = self.root / path
            file.parent.mkdir(parents=True, exist_ok=True)
            if not file.exists() or file.read_bytes() != data:
                file.write_bytes(data)
        left = sorted(set(known) - set(built))
        self.write_lock({path: digest(data) for path, data in built.items()})
        print(f"{len(built)} files from OfxGrip {self.config['commit']}")
        for path in left:
            print(f"no longer imported, and left in place: {path}")
        return 0

    def run_record(self):
        files = {}
        pairs = self.pairs()
        self.load([source for source, _ in pairs])
        for source, path in pairs:
            file = self.root / path
            if not file.exists():
                if path in self.lock.get("files", {}):
                    raise ImportProblem(f"{path} is missing. Run `import` first")
                # A file added to tools.json arrives with the next import.
                print(f"not imported yet: {path}")
                continue
            current, base = file.read_bytes(), self.renamed(source)
            files[path] = digest(current)
            patch = self.patch_path(path)
            if current == base:
                if patch.exists():
                    print(f"{path} matches its source. Delete {patch.relative_to(self.root)}")
                continue
            data = self.make_patch(path, base, current)
            if not patch.exists() or patch.read_bytes() != data:
                patch.parent.mkdir(parents=True, exist_ok=True)
                patch.write_bytes(data)
                print(f"recorded {patch.relative_to(self.root)}")
        self.write_lock(files)
        return 0

    def run_check(self):
        problems = [f"{path} {why}" for path, why in self.edited()]
        if self.lock.get("commit") != self.config["commit"]:
            problems.append("tools.lock.json is for another commit")
        rebuilt = self.has_source()
        if rebuilt:
            pairs = self.pairs()
            if {path for _, path in pairs} != set(self.lock.get("files", {})):
                problems.append("tools.lock.json lists other files than tools.json")
            for path, data in self.built(pairs).items():
                file = self.root / path
                if file.exists() and file.read_bytes() != data:
                    problems.append(f"{path} is not what the import writes")
        for problem in problems:
            print(problem, file=sys.stderr)
        if problems:
            print("Run scripts/import-tools.py record after an edit, or import after a new pin.", file=sys.stderr)
            return 1
        print(f"{len(self.lock['files'])} imported files match" + ("" if rebuilt else " (digests only: no OfxGrip checkout)"))
        return 0

    def run_status(self, commit):
        pin = self.config["commit"]
        tree = self.tree(commit)
        changed = set(self.git("diff", "--name-only", pin, commit).decode().split("\n"))
        print(f"OfxGrip {self.git('rev-parse', '--short', commit).decode().strip()} against the pin {pin}")
        for source, _ in self.pairs():
            if source in changed:
                print(f"  changed: {source}")
        units = set()
        for path in tree:
            match = re.fullmatch(r"(?:include/ofxgrip|src)/((?:core|gpu|mac|win|inference)/.+)\.(?:hpp|cpp|mm)", path)
            if match:
                units.add(match.group(1))
        missing = sorted(units - set(self.config["units"]))
        print(f"  not taken ({len(missing)}): " + ", ".join(missing))
        return 0


def main(arguments=None):
    parser = argparse.ArgumentParser(description="Copies the host-neutral tools from a pinned OfxGrip commit.")
    parser.add_argument("command", choices=("import", "record", "check", "status"))
    parser.add_argument("--source", default=str(ROOT.parent / "OfxGrip"), help="the OfxGrip checkout")
    parser.add_argument("--root", default=str(ROOT), help="the AEGrip checkout")
    parser.add_argument("--commit", default="origin/main", help="the OfxGrip commit `status` compares with")
    options = parser.parse_args(arguments)
    importer = Importer(options.root, options.source)
    try:
        if options.command == "status":
            return importer.run_status(options.commit)
        return {"import": importer.run_import, "record": importer.run_record, "check": importer.run_check}[options.command]()
    except ImportProblem as problem:
        print(problem, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
