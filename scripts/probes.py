#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Copies the probes and the samples to the folder After Effects and Premiere Pro share, and removes them.

    scripts/probes.py status  [--to FOLDER]
    scripts/probes.py install [NAME ...] [--build FOLDER] [--to FOLDER] [--unsigned]
    scripts/probes.py remove  [NAME ...] [--to FOLDER]

Everything goes into the subfolder "AEGrip Live" of FOLDER, and the script touches nothing outside it. Without
names, `install` takes every plug-in but the ones of `BY_NAME_ONLY`, and `remove` takes all of them. A host
reads the folder when it starts, so quit it first. `--unsigned` strips the signature of the copies (Mac only).
"""
import argparse
import pathlib
import shutil
import subprocess
import sys

SUBFOLDER = "AEGrip Live"
SAMPLES = ["Soften", "Spotlight", "Vignette"]
PROBES = ["ProbeCalls", "ProbeParams", "ProbePixels", "ProbePanels", "ProbeScene", "ProbeClip", "ProbeProject", "ProbeNames"]
# The old release has the identity of ProbeProject. The others can keep a host from starting, or crash it.
BY_NAME_ONLY = ["ProbeProjectOld", "ProbeRefusal", "ProbeFlags", "ProbeFlatPlace"]
KNOWN = SAMPLES + PROBES + BY_NAME_ONLY
SAME_IDENTITY = {"ProbeProject": "ProbeProjectOld", "ProbeProjectOld": "ProbeProject"}


def shared_folder():
    if sys.platform == "win32":
        return pathlib.Path("C:/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore")
    return pathlib.Path("/Library/Application Support/Adobe/Common/Plug-ins/7.0/MediaCore")


def suffix():
    return ".aex" if sys.platform == "win32" else ".plugin"


def built(build, name):
    """The one built copy of a plug-in, or an error."""
    folders = [build / "plugins" / name, build / "probes", build / "probes" / name]
    found = [folder / (name + suffix()) for folder in folders if (folder / (name + suffix())).exists()]
    if len(found) != 1:
        raise SystemExit(f"{name}{suffix()} is not in {build}. Build the preset first.")
    return found[0]


def discard(path):
    if path.is_dir():
        shutil.rmtree(path)
    else:
        path.unlink()


def install(names, build, folder, unsigned):
    if not folder.parent.is_dir():
        raise SystemExit(f"{folder.parent} does not exist. Install After Effects or Premiere Pro first, or state --to.")
    sources = {name: built(build, name) for name in names}
    folder.mkdir(exist_ok=True)
    for name, source in sources.items():
        for old in (name, SAME_IDENTITY.get(name)):
            if old and (folder / (old + suffix())).exists():
                discard(folder / (old + suffix()))
        target = folder / source.name
        if source.is_dir():
            shutil.copytree(source, target, symlinks=True)
        else:
            shutil.copy2(source, target)
        if unsigned:
            subprocess.run(["codesign", "--remove-signature", str(target)], check=True)
        print(f"installed {target}")


def remove(names, folder):
    for name in names:
        target = folder / (name + suffix())
        if target.exists():
            discard(target)
            print(f"removed {target}")
    if folder.is_dir() and not any(folder.iterdir()):
        folder.rmdir()


def status(folder):
    present = [name for name in KNOWN if (folder / (name + suffix())).exists()]
    print(f"{folder}: " + (", ".join(present) if present else "nothing of AEGrip"))


def main():
    root = pathlib.Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["status", "install", "remove"])
    parser.add_argument("names", nargs="*", metavar="NAME")
    parser.add_argument("--build", type=pathlib.Path, default=root / "build" / ("windows-release" if sys.platform == "win32" else "release-universal"))
    parser.add_argument("--to", type=pathlib.Path, default=shared_folder())
    parser.add_argument("--unsigned", action="store_true")
    options = parser.parse_args()
    unknown = sorted(set(options.names) - set(KNOWN))
    if unknown:
        parser.error(f"unknown names: {', '.join(unknown)}. Known: {', '.join(KNOWN)}")
    if options.unsigned and sys.platform != "darwin":
        parser.error("--unsigned works on the Mac only")
    folder = options.to / SUBFOLDER
    if options.command == "install":
        names = options.names or SAMPLES + PROBES
        if any(SAME_IDENTITY.get(name) in names for name in names):
            parser.error("ProbeProject and ProbeProjectOld are the same effect. Install one of them")
        install(names, options.build, folder, options.unsigned)
    elif options.command == "remove":
        remove(options.names or KNOWN, folder)
    status(folder)


if __name__ == "__main__":
    main()
