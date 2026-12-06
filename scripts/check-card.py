#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the Imp Lab files on an SD card (or a copy of them) on a computer.

    python3 scripts/check-card.py <card>        e.g. /media/$USER/SDCARD
    python3 scripts/check-card.py <card> --node-history

<card> is the folder that holds IMPLAB/. Read only: nothing on the card is changed.

--node-history: instead of the checks, lists from IMPLAB/EVENTS.CSV
what happened to every node, in time order, with begin, end and duration: sensor errors (node_error),
warnings above the max or below the min (warning), no data (node_silent, node_back) and offline
(node_offline, node_online), with the node's name, node type code and node_uuid from IMPLAB/NODES.CSV. What was going on
when Imp Nexus restarted ends with "Imp Nexus restarted".

Checks the card format (IMPLAB/FORMAT.TXT), every line of the data files (IMPLAB/DATA/YYYY/YYYYMMDD.CSV),
of their 15 minute summaries (YYYYMMDD.SUM), of IMPLAB/EVENTS.CSV and of IMPLAB/NODES.CSV (history of the nodes) against its
CRC-32 (and in NODES.CSV the node type codes), and the record numbers (seq) across all data files: no gaps, no seq used for two measurements. Lines may end with CR LF (the nexus's files) or LF.
Lists the log files and counts readings with uncertain time (flag U). Formats: doc/devices.md and
include/implab/record.h, include/implab/events.h.

Exit code 0 if everything is consistent, 1 otherwise.
"""

import re
import sys
import zlib
from datetime import datetime
from pathlib import Path

DATA_HEADER = "seq,time,flags,node,node_name,sensor,quantity,value,crc"
EVENT_HEADER = "time,flags,event,code,detail,crc"
NODES_HEADER = "time,flags,event,node,node_uuid,node_type,node_name,quantities,crc"
# The node type code (doc/devices.md, "Typy węzłów i ich nazwy"; the same rule as lib/node/CMakeLists.txt and
# implab_imptalk_node_type_valid()): the author, 2-6 capital letters, then - and capital letters, digits, - or _,
# at most 16 characters. Empty in NODES.CSV when the nexus knows none.
NODE_TYPE = re.compile(r"[A-Z]{2,6}-[A-Z0-9_-]+")
NODE_TYPE_MAX = 16
SUMMARY_HEADER = "time,node,sensor,quantity,count,min,max,avg,crc"
# include/implab/storage.h, IMPLAB_STORAGE_FORMAT: the layout these checks know.
CARD_FORMAT = 1


def crc_ok(line):
    """The last field is the CRC-32 of everything before the comma that precedes it."""
    head, sep, crc = line.rpartition(",")
    if not sep or not re.fullmatch(r"[0-9a-f]{8}", crc):
        return False
    return zlib.crc32(head.encode("ascii", "replace")) == int(crc, 16)


def read_lines(path):
    with open(path, "rb") as f:
        data = f.read()
    return data.decode("ascii", "replace").splitlines()


def check_csv(path, header, fields, problems):
    """Yield the valid records of one CSV file as lists of fields; note every invalid line."""
    lines = read_lines(path)
    if not lines or lines[0] != header:
        problems.append(f"{path}: missing or wrong header")
        lines = lines[1:] if lines and not crc_ok(lines[0]) else lines
    else:
        lines = lines[1:]
    for number, line in enumerate(lines, start=2):
        if not line:
            continue
        cols = line.split(",")
        if len(cols) != fields or not crc_ok(line):
            problems.append(f"{path}:{number}: damaged line: {line[:60]}")
            continue
        yield cols


def node_rows(path, problems):
    """Yield the valid lines of NODES.CSV as lists of fields; note every invalid line or node type code."""
    for cols in check_csv(path, NODES_HEADER, 9, problems):
        node_type = cols[5]
        if node_type and (len(node_type) > NODE_TYPE_MAX or not NODE_TYPE.fullmatch(node_type)):
            problems.append(f"{path}: node {cols[3]}: not a node type code: {node_type[:20]}")
        yield cols


# include/implab/errors.h, implab_error_text(): the codes a node reports (others are shown without a text);
# scripts/check-codes.py checks that these texts are the ones of errors.h.
ERROR_TEXT = {"E1101": "no sensor", "E1201": "read error", "E1202": "out of range", "E2101": "battery low"}


def read_events(root, problems):
    """Yield (time, event, code, words of the detail) of EVENTS.CSV."""
    if (root / "EVENTS.CSV").exists():
        for cols in check_csv(root / "EVENTS.CSV", EVENT_HEADER, 6, problems):
            yield cols[0], cols[2], cols[3], cols[4].split()


def duration(begin, end):
    """ "6 min 15 s" between two times of the files, or "" (no offset: the time was not set, flag U)."""
    try:
        seconds = int((datetime.fromisoformat(end) - datetime.fromisoformat(begin)).total_seconds())
    except (TypeError, ValueError):
        return ""
    if seconds < 0:
        return ""
    h, rest = divmod(seconds, 3600)
    m, s = divmod(rest, 60)
    return (f"{h} h " if h else "") + (f"{m} min " if h or m else "") + f"{s} s"


def node_history(root):
    """Print what happened to every node (option --node-history): sensor errors, warnings, no data, offline."""
    problems = []
    nodes = {}  # node_id -> (name, node type code, node_uuid), the latest line of NODES.CSV
    if (root / "NODES.CSV").exists():
        for cols in node_rows(root / "NODES.CSV", problems):
            nodes[cols[3]] = (cols[6], cols[5] or "?", cols[4])
    history = {}  # node_id -> list of [begin, end, what, how it ended]
    going_on = {}  # (node_id, kind of entry) -> that entry, still going on

    def begin(node, key, time, what):
        entry = [time, None, what, "still on"]
        history.setdefault(node, []).append(entry)
        going_on[(node, key)] = entry

    def end(node, key, time, how=""):
        entry = going_on.pop((node, key), None)
        if entry is not None:
            entry[1], entry[3] = time, how

    for time, event, code, words in read_events(root, problems):
        detail = dict(w.split("=", 1) for w in words if "=" in w)
        node = detail.get("node")
        if event == "boot":
            # The nexus restarted: what was going on is not known after that.
            for entry in going_on.values():
                entry[1], entry[3] = time, "Imp Nexus restarted"
            going_on.clear()
        elif not node:
            continue
        elif event == "node_error":
            end(node, "error", time, "another error")
            text = ERROR_TEXT.get(code)
            begin(node, "error", time, f"{code}{' ' + text if text else ''} ({detail.get('sensor', '?')})")
        elif event == "node_error_cleared":
            end(node, "error", time)
        elif event in ("warning", "warning_cleared"):
            kind = detail.get("limit", "?")
            key = f"warning {detail.get('q', '?')} {kind}"
            if event == "warning":
                sign = ">" if kind == "max" else "<"
                begin(node, key, time, f"{detail.get('q', '?')} {sign} {kind} (value {detail.get('value', '?')})")
            else:
                end(node, key, time)
        elif event == "node_silent":
            begin(node, "silent", time, f"no data (quiet {detail.get('quiet_s', '?')} s)")
        elif event == "node_back":
            end(node, "silent", time)
        elif event == "node_offline":
            begin(node, "offline", time, "offline (set by the user)")
        elif event == "node_online":
            end(node, "offline", time,
                "set online by the user" if detail.get("by") == "user" else "sent again: online by itself")
    if not history:
        print("nothing about the nodes in EVENTS.CSV")
    for node in sorted(history, key=int):
        name, node_type, uuid = nodes.get(node, (f"node-{node}", "?", "?"))
        print(f"node {node} ({name}, {node_type}, {uuid})")
        for begin_time, end_time, what, how in sorted(history[node], key=lambda e: e[0]):
            span = f"{begin_time} - {end_time}" if end_time else f"{begin_time} -"
            took = duration(begin_time, end_time) if end_time else ""
            notes = ", ".join(x for x in (took, how) if x)
            print(f"  {what:<42} {span}" + (f"  ({notes})" if notes else ""))
    for p in problems:
        print("PROBLEM: " + p)
    return 0 if not problems else 1


def main():
    args = sys.argv[1:]
    history_only = "--node-history" in args
    args = [a for a in args if a != "--node-history"]
    if len(args) != 1:
        print(__doc__.strip())
        return 2
    root = Path(args[0]) / "IMPLAB"
    if not root.is_dir():
        print(f"no IMPLAB folder in {args[0]}")
        return 2
    if history_only:
        return node_history(root)

    problems = []
    format_file = root / "FORMAT.TXT"
    if format_file.exists():
        text = format_file.read_text("ascii", "replace").strip()
        match = re.fullmatch(r"implab card format (\d+)", text)
        if not match:
            problems.append(f"{format_file}: cannot be read: {text[:40]}")
        else:
            print(f"card format: {match.group(1)}")
            if int(match.group(1)) > CARD_FORMAT:
                problems.append(f"card format {match.group(1)} is newer than this script knows ({CARD_FORMAT})")
    else:
        problems.append("no FORMAT.TXT: Imp Nexus writes it on a new card (a card without it but with "
                        "EVENTS.CSV is not written)")
    measurements = {}  # seq -> (time, file) of the first value
    values = uncertain = 0
    files = sorted((root / "DATA").glob("[0-9][0-9][0-9][0-9]/[0-9]*.[Cc][Ss][Vv]"))
    for path in files:
        for cols in check_csv(path, DATA_HEADER, 9, problems):
            seq, time = int(cols[0]), cols[1]
            values += 1
            if "U" in cols[2]:
                uncertain += 1
            first = measurements.setdefault(seq, (time, path.name))
            if first[0] != time:
                problems.append(f"{path.name}: seq {seq} used again (first at {first[0]} in {first[1]})")

    print(f"data files: {len(files)}, values: {values}, measurements: {len(measurements)}, "
          f"with uncertain time (U): {uncertain}")
    if measurements:
        low, high = min(measurements), max(measurements)
        missing = [s for s in range(low, high + 1) if s not in measurements]
        print(f"seq {low}..{high}, missing: {len(missing)}")
        if missing:
            shown = ", ".join(str(s) for s in missing[:20])
            problems.append(f"seq gaps (data deleted at the limit, or lost): {shown}"
                            f"{' ...' if len(missing) > 20 else ''}")

    summaries = sorted((root / "DATA").glob("[0-9][0-9][0-9][0-9]/[0-9]*.[Ss][Uu][Mm]"))
    summary_lines = sum(1 for path in summaries for _ in check_csv(path, SUMMARY_HEADER, 9, problems))
    print(f"summary files (15 min, for the charts): {len(summaries)}, lines: {summary_lines}")

    if (root / "EVENTS.CSV").exists():
        count = sum(1 for _ in check_csv(root / "EVENTS.CSV", EVENT_HEADER, 6, problems))
        print(f"events in EVENTS.CSV: {count}")
    nodes = root / "NODES.CSV"
    if nodes.exists():
        rows = list(node_rows(nodes, problems))
        names = {}
        for cols in rows:
            names[cols[3]] = (cols[6], cols[4], cols[2], cols[5] or "?")
        known = {n: v for n, v in names.items() if v[2] != "forgotten"}
        print(f"node history lines: {len(rows)}, nodes now: "
              + (", ".join(f"{n} {v[0]} {v[3]} ({v[1][:8]})"
                           for n, v in sorted(known.items(), key=lambda x: int(x[0]))) or "none"))
    logs = sorted((root / "LOG").glob("LOG*.*"))
    print("log files: " + (", ".join(f"{p.name} {p.stat().st_size} B" for p in logs) or "none"))

    for p in problems:
        print("PROBLEM: " + p)
    print("OK" if not problems else f"{len(problems)} problem(s)")
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
