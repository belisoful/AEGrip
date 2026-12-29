#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright © 2026 Belisoful
"""Prints what the probes' logs say about the points of Docs/Live.md.

    scripts/probe-report.py [ID ...] [--logs FOLDER] [--last]

An ID is a question (L-12) or a quirk (Q-PPRO-002). Without one, every ID that the logs can speak to is
printed. `--last` reads the newest file of each probe only. The script states what the host did. The answer
to the question is the reader's.
"""
import argparse
import collections
import json
import os
import pathlib
import sys

MOST_ROWS = 24


class Look:
    """Lines of one event, and the fields to show. `where` keeps the lines whose fields have these values."""

    def __init__(self, probes, event, fields, **where):
        self.probes = probes.split()
        self.event = event
        self.fields = fields.split()
        self.where = {key.replace("__", "."): value for key, value in where.items()}


def field(line, path):
    """A field by its path with dots, or None."""
    for key in path.split("."):
        if not isinstance(line, dict) or key not in line:
            return None
        line = line[key]
    return line


EVERY = "*"
WORLD = "world.origin world.width world.height world.row_bytes world.format world.pixel_aspect"

EVIDENCE = {
    "L-01": [Look("Panels", "panel_draw", "control instance row_id panel")],
    "L-03": [Look("Panels", "panel_drag", "row_id at ok")],
    "L-04": [Look("Panels", "call", "extra.type extra.row extra.area extra.window", name="EVENT"), Look("Panels", "panel_key", "row_id key")],
    "L-05": [Look("Panels", "panel_draw", "text_size canvas")],
    "L-06": [Look("Params", "write", "ok detail"), Look("Params", "raw_write", "index"), Look("Params", "change_values", "number")],
    "L-07": [Look("Panels", "register_ui", "events error"), Look("Panels", "add_param", "name type drawn error"),
             Look("Panels", "premiere_draw", "panel_suite draw_suite surface_suite reference_error surface_error paint_error")],
    "L-08": [Look("Pixels Params Clip", "call", "extra.input.row_bytes extra.input.premiere_format extra.input.first_quarter extra.input.last_quarter", name="RENDER"),
             Look("Pixels Params Clip", "done", "extra.written.row_bytes extra.written.first_quarter extra.written.last_quarter", name="RENDER")],
    "L-09": [Look(EVERY, "registration", "host version"), Look(EVERY, "registered", "name match_name error")],
    "L-10": [Look(EVERY, "call", "name thread main renders_beside")],
    "L-11": [Look(EVERY, "host", "application api_major api_minor built_api_major built_api_minor")],
    "L-12": [Look("Pixels Params", "layer_pixels", WORLD), Look("Pixels Params", "output", WORLD), Look("Pixels", "render_frame", "area output source")],
    "L-13": [Look("Pixels", "call", "in.width in.height in.downsample extra.asked.ltrb", name="SMART_PRE_RENDER"), Look("Pixels", "checkout_layer", "largest.ltrb result.ltrb")],
    "L-14": [Look("Pixels", "render_frame", "mode gpu area", mode=6), Look("Pixels", "output", "error world.width world.height")],
    "L-15": [Look("Calls", "call", "sequence const_sequence thread main", name="SMART_PRE_RENDER"), Look("Calls", "instance_restored", "id count thread main")],
    "L-16": [Look("Calls", "done", "name error message")],
    "L-17": [Look("Pixels", "layer_pixels", "world.format world.first_quarter world.middle")],
    "L-18": [Look("Pixels", "call", "ms footprint renders_beside", name="SMART_RENDER_GPU"), Look("Pixels", "filter_render", "ms footprint beside")],
    "L-19": [Look("Params", "filter_param", "index param.form param.value param.hex", index=5)],
    "L-20": [Look("Params", "filter_param", "index param.form param.bytes param.at again.at", index=10), Look("Pixels", "filter_param", "index param.form param.bytes param.at again.at", index=3),
             Look("Pixels", "filter_render", "footprint")],
    "L-21": [Look("Params", "filter_param", "index param.form param.value", index=4), Look("Params", "filter_param", "index param.form param.value", index=6)],
    "L-22": [Look("Pixels", "filter_param", "param.form param.value", index=1), Look("Params", "filter_param", "param.form param.value", index=8)],
    "L-23": [Look("Params Pixels", "filter_param_count", "count error")],
    "L-24": [Look("Pixels", "filter_render", "params.downsample params.width params.height"), Look("Pixels", "filter_input", "index frame.ltrb frame.row_bytes")],
    "L-25": [Look("Pixels Params", "filter_render", "params.clip_time params.sequence_time"), Look("Pixels Params", "clip_time", "clip_time media_time rate transform_error rate_error")],
    "L-26": [Look("Pixels Params", "gpu_filter_entry", "ms startup index"), Look("Pixels Params", "call", "ms name", name="GLOBAL_SETUP")],
    "L-27": [Look("Pixels", "call", "in.field in.width in.height extra.input.height", name="RENDER"), Look("Params", "render_values", "point")],
    "L-28": [Look("Pixels", "filter_render", "params.field params.field_type params.height"), Look("Pixels", "filter_input", "frame.ltrb")],
    "L-29": [Look("Calls", "call", "name sequence.at sequence.sum", name="SEQUENCE_RESETUP"), Look("Calls", "done", "name extra.sequence.at extra.sequence.sum", name="SEQUENCE_FLATTEN"),
             Look("Calls", "instance_destroyed", "id count")],
    "L-30": [Look("Pixels", "filter_render", "params.width params.height"), Look("Pixels", "filter_rendered", "error frame.ltrb")],
    "L-31": [Look("Pixels", "done", "error extra.gpu_possible extra.largest.ltrb", name="SMART_PRE_RENDER")],
    "L-32": [Look("Pixels Calls", "call", "ms name in.effect"), Look("Pixels", "filter_create", "ms node")],
    "L-33": [Look("Clip", "depends_on_name", "where error")],
    "L-34": [Look("Clip", "clip", "where known name file speed media_rate")],
    "L-35": [Look("Clip", "clip", "speed start duration track_start media_frame sequence_time sequence_scale")],
    "L-36": [Look("Calls", "call", "sequence thread main", name="RENDER"), Look("Calls", "pre_render", "id count")],
    "L-37": [Look("Calls", "done", "name extra.sequence.bytes", name="GET_FLATTENED_SEQUENCE_DATA")],
    "L-38": [Look("Project ProjectOld", "call", "name extra.function extra.id", name="ARBITRARY_CALLBACK")],
    "L-39": [Look("Project", "project_values", "first same added added_slider"), Look("Project", "call", "extra.function extra.id", name="ARBITRARY_CALLBACK")],
    "L-40": [Look("Params", "render_frame", "vertices first_vertex downsample layer_width layer_height")],
    "L-41": [Look("Params", "render_values", "point point3d"), Look("Params", "render_frame", "downsample")],
    "L-42": [Look("Calls", "done", "error message out_flags", name="USER_CHANGED_PARAM")],
    "L-43": [Look("Scene", "analysis", "duration now"), Look("Scene", "analysis_frame", "second middle"), Look("Scene", "analysis_refused", "detail")],
    "L-44": [Look("Scene", "analysis_frame", "bounds layer")],
    "L-45": [Look("Scene", "analysis", "layer_width layer_height"), Look("Scene", "analysis_frame", "bounds")],
    "L-46": [Look("Scene", "progress_ended", "cancelled")],
    "L-47": [Look("Clip Pixels", "call", "extra.layer_data extra.layer_width", name="USER_CHANGED_PARAM")],
    "L-48": [Look("Scene", "later_done", "ms"), Look("Scene", "render_state", "ms later", later=1), Look("Scene", "render_state", "ms later", later=2)],
    "L-49": [Look("Scene", "camera", "thread main"), Look("Scene", "no_camera", "thread main"), Look("Scene", "lights", "thread main count"),
             Look("Scene", "background", "thread main color"), Look("Scene", "no_background", "thread main")],
    "L-50": [Look("Scene", "camera", "matrix distance image_width image_height"), Look("Scene", "no_camera", "second")],
    "L-51": [Look("Scene", "camera", "image_width image_height downsample pixel_aspect")],
    "L-52": [Look("Scene", "light", "kind intensity cone_angle cone_feather matrix")],
    "Q-AE-001": [Look("Calls", "pre_render", "id count thread"), Look("Calls", "render", "id count thread")],
    "Q-AE-002": [Look("Calls", "call", "sequence const_sequence", name="SMART_RENDER")],
    "Q-AE-003": [Look("Calls", "call", "thread renders_beside", name="SMART_RENDER")],
    "Q-AE-007": [Look("Params", "raw_look", "index ui_flags error"), Look("Params", "look", "hidden_ok enabled_ok name_ok")],
    "Q-AE-008": [Look("Pixels", "done", "extra.result.ltrb extra.largest.ltrb", name="SMART_PRE_RENDER"), Look("Pixels", "output", "world.width world.height world.origin")],
    "Q-AE-009": [Look(EVERY, "register_aegp", "error main"), Look("Scene", "camera", "main")],
    "Q-AE-011": [Look("Calls", "counts", "sequence arbitrary")],
    "Q-AE-012": [Look("Pixels Params", "call", "extra.gpu extra.device", name="GPU_DEVICE_SETUP"), Look("Pixels Params", "layer_pixels", "world.format world.row_bytes")],
    "Q-AE-013": [Look(EVERY, "render_engine", "error answer")],
    "Q-AE-014": [Look("Scene", "analysis_frame", "bounds")],
    "Q-AE-016": [Look("Calls", "script", "error answer problem")],
    "Q-AE-017": [Look("Scene", "time_remap", "layer_second source_second error"), Look("Scene", "time_remap_stream", "error")],
    "Q-PPRO-002": [Look("Params", "filter_param", "index param.form param.value")],
    "Q-PPRO-005": [Look(EVERY, "suite", "name version found", name="PF Effect Custom UI Suite")],
    "Q-PPRO-007": [Look(EVERY, "suite", "name version found", name="PF Effect Custom UI Overlay Theme Suite")],
    "Q-PPRO-008": [Look("Calls", "iterate", "function error steps highest_thread"), Look("Calls", "suite", "name version found", name="PF iterateFloat Suite")],
    "Q-PPRO-009": [Look("Calls", "suite", "name version found")],
    "Q-PPRO-010": [Look("Calls", "color_picker", "function error color")],
    "Q-PPRO-012": [Look("Calls", "register_aegp", "error id"), Look("Calls", "no_suite", "suite version")],
    "Q-PPRO-013": [Look("Calls", "add_param", "name type error", placeholder=True), Look("Calls", "plain_button", "main")],
    "Q-PPRO-014": [Look("Pixels Params Clip", "call", "extra.input.premiere_format", name="RENDER")],
    "Q-PPRO-015": [Look("Pixels", "call", "in.width in.height in.source_origin in.output_origin extra.output.width extra.output.height", name="RENDER")],
    "Q-PPRO-016": [Look("Pixels Params", "clip_time", "clip_time media_time"), Look("Pixels Params", "node", "which MediaNode::ContentStart", which="media"),
                   Look("Pixels Params", "node", "which ClipNode::TrackItemStartAsTicks", which="clip")],
    "Q-PPRO-017": [Look("Pixels Params", "clip_time", "clip_time media_time rate")],
    "Q-PPRO-018": [Look("Pixels", "call", "name", name="SMART_RENDER_GPU"), Look("Pixels", "filter_input", "frame.format")],
    "Q-PPRO-019": [Look("Calls", "options_name", "error"), Look("Calls", "no_suite", "suite", suite="PF Effect UI Suite")],
    "Q-PPRO-020": [Look("Pixels", "filter_render", "thread beside node")],
    "Q-ADOBE-ANY-001": [Look(EVERY, "host", "application api_major api_minor")],
    "Q-ADOBE-ANY-007": [Look("Params", "render_values", "popup")],
    "Q-ADOBE-ANY-008": [Look("Params", "change_values", "color color_bytes")],
    "Q-ADOBE-ANY-011": [Look("Calls", "call", "sequence.at sequence.sum")],
    "Q-ADOBE-ANY-012": [Look("Params", "keyframe", "second key error")],
    "Q-ADOBE-ANY-013": [Look("Pixels", "call", "name in.pixel_aspect"), Look("Pixels", "filter_render", "params.pixel_aspect")],
}


def default_logs():
    folder = os.environ.get("AEGRIP_LOG_DIR")
    if folder:
        return pathlib.Path(folder) / "Probes"
    if sys.platform == "win32":
        return pathlib.Path(os.environ["LOCALAPPDATA"]) / "AEGrip/Logs/Probes"
    return pathlib.Path.home() / "Library/Logs/AEGrip/Probes"


def read(folder, last):
    """The lines by probe. A line that a crash cut off is counted and left out."""
    lines = collections.defaultdict(list)
    files = collections.defaultdict(list)
    for path in sorted(folder.glob("*.jsonl"), key=lambda path: path.stat().st_mtime):
        files[path.name.split("-")[0]].append(path)
    broken = 0
    for probe, paths in files.items():
        for path in paths[-1:] if last else paths:
            for text in path.read_text(encoding="utf-8", errors="replace").splitlines():
                try:
                    lines[probe].append(json.loads(text))
                except ValueError:
                    broken += 1
    return lines, broken


def rows(look, lines):
    """The different rows of a look with their counts, in the order of their first line."""
    found = collections.Counter()
    for probe in sorted(lines) if look.probes == [EVERY] else look.probes:
        for line in lines.get(probe, []):
            if line.get("event") == look.event and all(field(line, key) == value for key, value in look.where.items()):
                values = [(name, field(line, name)) for name in look.fields]
                shown = "  ".join(f"{name}={json.dumps(value)}" for name, value in values if value is not None)
                found[f"{probe}: {shown}"] += 1
    return found


def spread(found):
    """At most `MOST_ROWS` rows from the first to the last at even distances, because a value that grows shows at the end."""
    if len(found) <= MOST_ROWS:
        return found
    return [found[index * (len(found) - 1) // (MOST_ROWS - 1)] for index in range(MOST_ROWS)]


def report(identifier, lines):
    """The text for an ID, or nothing when the logs are silent."""
    out = []
    for look in EVIDENCE[identifier]:
        found = rows(look, lines)
        if not found:
            continue
        condition = "".join(f", {key} {value}" for key, value in look.where.items())
        out.append(f"  {look.event}{condition}")
        out += [f"    {count:6} × {row}" for row, count in spread(list(found.items()))]
        if len(found) > MOST_ROWS:
            out.append(f"    and {len(found) - MOST_ROWS} more different rows, evenly between these")
    return "\n".join([identifier, *out]) if out else ""


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("ids", nargs="*", metavar="ID")
    parser.add_argument("--logs", type=pathlib.Path, default=default_logs())
    parser.add_argument("--last", action="store_true")
    options = parser.parse_args()
    unknown = [identifier for identifier in options.ids if identifier not in EVIDENCE]
    if unknown:
        parser.error(f"the logs do not speak to {', '.join(unknown)}. Docs/Live.md says what to look at")
    lines, broken = read(options.logs, options.last)
    if not lines:
        raise SystemExit(f"no log in {options.logs}")
    print("Read " + ", ".join(f"{probe} ({len(found)} lines)" for probe, found in sorted(lines.items())))
    if broken:
        print(f"{broken} lines are cut off")
    silent = []
    for identifier in options.ids or EVIDENCE:
        text = report(identifier, lines)
        if text:
            print("\n" + text)
        else:
            silent.append(identifier)
    if silent:
        print("\nNothing logged yet for " + ", ".join(silent))


if __name__ == "__main__":
    # Windows writes its own code page to a file or a pipe otherwise.
    sys.stdout.reconfigure(encoding="utf-8")
    main()
