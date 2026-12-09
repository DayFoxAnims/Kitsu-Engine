#!/usr/bin/env python3
"""Extrae la API del motor (Lua bindings y componentes C++) a Markdown para la docs."""

import json
import os
import re

DOCS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINE = os.path.dirname(DOCS)
SRC = os.path.join(ENGINE, "src")
CONTENT = os.path.join(DOCS, "content", "referencia")
OUT = os.path.join(DOCS, "generated", "api_reference.json")


def extract_lua():
    path = os.path.join(SRC, "scripting", "script_system.cpp")
    lines = open(path, "r", encoding="utf-8").read().split("\n")
    impl_re = re.compile(r"^int (l_[A-Za-z0-9_]+)\(lua_State\* L(?:, int ([A-Za-z0-9_]+))?\)")
    funcs = []
    setglobals = []
    for idx, line in enumerate(lines, start=1):
        m = re.search(r'lua_setglobal\(L, "([A-Za-z0-9_]+)"\);', line)
        if m:
            setglobals.append((idx, m.group(1)))
            continue
        m = re.match(r"\s*lua_pushcfunction\(L, (l_[A-Za-z0-9_]+)\); lua_setfield\(L, -2, \"([A-Za-z0-9_]+)\"\);", line)
        if not m:
            continue
        impl = None
        im = impl_re.match(line.strip())
        if im:
            impl = {"fn": im.group(1), "param": im.group(2)}
        funcs.append({
            "line": idx,
            "namespace": None,
            "name": m.group(2),
            "impl": m.group(1),
            "param": impl["param"] if impl else None,
        })
    setglobal_lines = [s[0] for s in setglobals]
    for f in funcs:
        ns = None
        for sl, sv in setglobals:
            if sl > f["line"]:
                ns = sv
                break
        f["namespace"] = ns
    by_ns = {}
    for f in funcs:
        by_ns.setdefault(f["namespace"] or "?", []).append(f)
    return by_ns, funcs


def extract_components():
    path = os.path.join(SRC, "scene", "components.h")
    text = open(path, "r", encoding="utf-8").read()
    out = {}
    for m in re.finditer(r"^struct ([A-Za-z0-9_]+)\s*\{(.*?)\n\};", text, re.MULTILINE | re.DOTALL):
        name = m.group(1)
        body = m.group(2)
        fields = []
        for line in body.split("\n"):
            fm = re.match(r"^\s*([A-Za-z_][A-Za-z0-9_<>, ]*?)\s+([A-Za-z_][A-Za-z0-9_]*)\s*(\{[^}]*\})?;", line)
            if not fm:
                continue
            typ = fm.group(1).strip()
            fname = fm.group(2)
            default = fm.group(3) or ""
            fields.append({"name": fname, "type": typ, "default": default.strip()})
        out[name] = fields
    return out


def write_markdown_lua(by_ns):
    lines = ["# Referencia Lua", "", "## Namespaces", ""]
    for ns in sorted(by_ns):
        lines.append("### `" + ns + "`")
        lines.append("")
        lines.append("| Función | Implementación |")
        lines.append("|---|---|")
        for f in sorted(by_ns[ns], key=lambda x: x["name"]):
            lines.append("| `%s` | `%s` |" % (f["name"], f["impl"]))
        lines.append("")
    return "\n".join(lines) + "\n"


def write_markdown_components(comps):
    lines = ["# Componentes", ""]
    for name in sorted(comps):
        fields = comps[name]
        lines.append("## `" + name + "`")
        lines.append("")
        lines.append("| Campo | Tipo |")
        lines.append("|---|---|")
        for f in fields:
            lines.append("| `%s` | %s |" % (f["name"], f["type"]))
        lines.append("")
    return "\n".join(lines) + "\n"


def main():
    by_ns, funcs = extract_lua()
    comps = extract_components()
    os.makedirs(CONTENT, exist_ok=True)
    open(os.path.join(CONTENT, "api_lua.md"), "w", encoding="utf-8").write(write_markdown_lua(by_ns))
    open(os.path.join(CONTENT, "componentes.md"), "w", encoding="utf-8").write(write_markdown_components(comps))
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(
            {
                "lua": {k: [{"name": f["name"], "impl": f["impl"], "param": f["param"]} for f in v] for k, v in by_ns.items()},
                "components": comps,
            },
            f,
            ensure_ascii=False,
            indent=2,
        )
    print("lua namespaces:", len(by_ns))
    print("lua functions:", len(funcs))
    print("components:", len(comps))


if __name__ == "__main__":
    main()
