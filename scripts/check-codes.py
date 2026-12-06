#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that the specification of the codes matches the firmware.

    python3 scripts/check-codes.py

Reads the codes and their texts from include/implab/errors.h (the enum and implab_error_text()) and the tables of
doc/codes.md and doc/codes.en.md, and reports every difference: a code or a text of a kind or an area missing on
one side, another text, a weight that does not fit the letter (S always info, E warning or error), or a weight
that differs between the two languages. The copy of texts in scripts/check-card.py (ERROR_TEXT) must have the
texts of errors.h too. Nothing is changed. Exit status 1 when something differs.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HEADER = ROOT / "include" / "implab" / "errors.h"
CHECK_CARD = ROOT / "scripts" / "check-card.py"
DOCS = {"doc/codes.md": {"info": "info", "ostrzeżenie": "warning", "błąd": "error"},
        "doc/codes.en.md": {"info": "info", "warning": "warning", "error": "error"}}

CODE_ROW = re.compile(r"^\| ([SE])(\d{4}) \| ([^|]+?) \| `([^`]*)` \|")
KIND_ROW = re.compile(r"^\| ([SE])(\d{2})xx \| `([^`]*)` \|$")
AREA_ROW = re.compile(r"^\| ([SE])(\d)xxx \| `([^`]*)` \|$")


def letter(code):
    return "S" if code < 1000 else "E"


def firmware():
    """The codes with their texts, and the texts of the kinds and the areas, from errors.h."""
    src = HEADER.read_text()
    numbers = {name: int(value) for name, value in re.findall(r"\b(IMPLAB_(?:SUCCESS|ERROR)\w*) = (\d+),", src)}
    func = src[src.index("implab_error_text(int32_t code)"):]
    by_code, rest = func.split("switch (implab_error_kind(code))")
    kinds, areas = rest.split("switch (implab_error_area(code))")
    codes = {numbers[name]: text for name, text in re.findall(r"case (IMPLAB_\w+):\s*return \"([^\"]*)\";", by_code)}
    unnamed = set(numbers.values()) - set(codes)
    kind_texts = {int(n): t for n, t in re.findall(r"case (\d+):\s*return \"([^\"]*)\";", kinds)}
    area_texts = {int(n): t for n, t in re.findall(r"case (\d+):\s*return \"([^\"]*)\";", areas)}
    return codes, unnamed, kind_texts, area_texts


def doc_tables(path, weights, problems):
    codes, kinds, areas = {}, {}, {}
    for n, line in enumerate((ROOT / path).read_text().splitlines(), 1):
        where = f"{path}:{n}"
        m = CODE_ROW.match(line)
        if m:
            code, weight = int(m[2]), weights.get(m[3])
            if m[1] != letter(code):
                problems.append(f"{where}: {m[1]}{m[2]} has the wrong letter")
            if weight is None:
                problems.append(f"{where}: {m[1]}{m[2]}: unknown weight '{m[3]}'")
            elif (weight == "info") != (code < 1000):
                problems.append(f"{where}: {m[1]}{m[2]}: weight '{m[3]}' does not fit the letter")
            if code in codes:
                problems.append(f"{where}: {m[1]}{m[2]} twice")
            codes[code] = (m[4], weight)
            continue
        for row, table in ((KIND_ROW, kinds), (AREA_ROW, areas)):
            m = row.match(line)
            if m:
                table[int(m[2])] = m[3]
    return codes, kinds, areas


def compare(what, fw, doc, path, show, problems):
    for key in sorted(fw.keys() - doc.keys()):
        problems.append(f"{path}: {what} {show(key)} missing (errors.h: '{fw[key]}')")
    for key in sorted(doc.keys() - fw.keys()):
        problems.append(f"{path}: {what} {show(key)} not in errors.h")
    for key in sorted(fw.keys() & doc.keys()):
        if fw[key] != doc[key]:
            problems.append(f"{path}: {what} {show(key)}: '{doc[key]}', errors.h: '{fw[key]}'")


def main():
    problems = []
    codes, unnamed, kinds, areas = firmware()
    for code in sorted(unnamed):
        problems.append(f"errors.h: {letter(code)}{code:04d} has no text in implab_error_text()")
    weights = {}
    for path, names in DOCS.items():
        doc_codes, doc_kinds, doc_areas = doc_tables(path, names, problems)
        compare("code", codes, {c: t for c, (t, _) in doc_codes.items()}, path,
                lambda c: f"{letter(c)}{c:04d}", problems)
        compare("text of the kind", kinds, doc_kinds, path, lambda k: f"{'S0' if k < 10 else 'E'}{k}xx", problems)
        compare("text of the area", areas, doc_areas, path, lambda a: f"{'S' if a == 0 else 'E'}{a}xxx", problems)
        weights[path] = {c: w for c, (_, w) in doc_codes.items()}
    copy = re.search(r"^ERROR_TEXT = \{(.*?)\}", CHECK_CARD.read_text(), re.M | re.S)
    for name, text in re.findall(r'"([SE]\d{4})": "([^"]*)"', copy[1] if copy else ""):
        if codes.get(int(name[1:])) != text:
            problems.append(f"scripts/check-card.py: ERROR_TEXT {name}: '{text}', errors.h: '{codes.get(int(name[1:]))}'")
    pl, en = weights.values()
    for code in sorted(pl.keys() & en.keys()):
        if pl[code] != en[code]:
            problems.append(f"{letter(code)}{code:04d}: weight {pl[code]} in codes.md, {en[code]} in codes.en.md")

    for p in problems:
        print(p)
    print(f"{len(codes)} codes, {len(kinds)} kinds, {len(areas)} areas: "
          + ("OK" if not problems else f"{len(problems)} problem(s)"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
