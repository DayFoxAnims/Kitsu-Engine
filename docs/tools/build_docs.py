#!/usr/bin/env python3
"""Empaqueta los Markdown de docs/content/ al contenido usado por el visor web.

Genera docs/content.js con:
  - window.KITSU_DOCS: mapa clave -> {title, section, order, markdown}
  - window.KITSU_NAV:  [ {section, items: [{key, title}]} ]
"""

import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CONTENT_DIR = os.path.join(ROOT, "content")
OUT = os.path.join(ROOT, "content.js")


def parse_front_matter(text):
    if not text.startswith("---"):
        return {}, text
    lines = text.split("\n")
    if lines[0].strip() != "---":
        return {}, text
    end = None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            end = i
            break
    if end is None:
        return {}, text
    fm = {}
    for i in range(1, end):
        line = lines[i].strip()
        if not line or line.startswith("#"):
            continue
        if ":" in line:
            k, v = line.split(":", 1)
            fm[k.strip()] = v.strip().strip('"').strip("'")
    body = "\n".join(lines[end + 1:])
    return fm, body


def first_h1(text):
    m = re.search(r"^#\s+(.+)$", text, re.MULTILINE)
    return m.group(1).strip() if m else None


def main():
    docs = {}
    entries = []
    for dirpath, dirnames, filenames in os.walk(CONTENT_DIR):
        dirnames.sort()
        for fn in sorted(filenames):
            if not fn.endswith(".md"):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, CONTENT_DIR)
            key = rel[:-3].replace(os.sep, "/")
            text = open(full, "r", encoding="utf-8").read()
            fm, body = parse_front_matter(text)
            title = fm.get("title") or first_h1(body) or key.split("/")[-1]
            section = fm.get("section") or (key.split("/")[0] if "/" in key else "general")
            order = 0
            try:
                order = int(float(fm.get("order") or 0))
            except (ValueError, TypeError):
                order = 0
            if order <= 0:
                base = os.path.basename(rel)[:-3]
                m = re.match(r"^(\d+)", base)
                if m:
                    order = int(m.group(1))
            docs[key] = {
                "title": title,
                "section": section,
                "order": order,
                "markdown": body.rstrip("\n") + "\n",
            }
            entries.append((key, section, order, title))

    sections = {}
    for key, section, order, title in entries:
        sections.setdefault(section, []).append((order, key, title))
    nav = []
    for section, items in sorted(sections.items(), key=lambda kv: (min((i[0] for i in kv[1]), default=0), kv[0])):
        nav.append({
            "section": section,
            "items": [
                {"key": key, "title": title}
                for _, key, title in sorted(items, key=lambda t: (t[0], t[1]))
            ],
        })

    payload = (
        "window.KITSU_DOCS = "
        + json.dumps(docs, ensure_ascii=False, indent=2)
        + ";\n"
        + "window.KITSU_NAV = "
        + json.dumps(nav, ensure_ascii=False, indent=2)
        + ";\n"
    )
    with open(OUT, "w", encoding="utf-8") as f:
        f.write(payload)
    print("docs: %d pages -> %s" % (len(docs), OUT))


if __name__ == "__main__":
    main()
