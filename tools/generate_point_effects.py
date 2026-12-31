#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate one catalog and emit its stable C++, Slang, and Lua adapters."""
import argparse
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IDENT = re.compile(r"[a-z][a-z0-9_]*")
LABEL = re.compile(r"[A-Za-z0-9 ()-]+")
def quote(s):
    return json.dumps(s, ensure_ascii=True)


def validate(records):
    keys, ids, names = set(), set(), set()
    for e in records:
        key, ident, name, neutral, params = (e[k] for k in
            ("key", "id", "name", "neutral", "parameters"))
        if (not IDENT.fullmatch(key) or not LABEL.fullmatch(name) or type(neutral) is not bool
                or type(e.get("spatial", False)) is not bool or type(ident) is not int or not 0 < ident <= 65535 or key in keys or
                ident in ids or name in names or not params):
            raise ValueError(f"Invalid or duplicate point effect {key}")
        keys.add(key)
        ids.add(ident)
        names.add(name)
        param_keys = set()
        for p in params:
            pkey, label, default, low, high, step, *choices = p
            if (not IDENT.fullmatch(pkey) or pkey in param_keys or not LABEL.fullmatch(label) or
                    any(type(n) not in (int, float) or not math.isfinite(n) for n in (default, low, high, step)) or
                    not low <= default <= high or not low < high or not 0 < step <= high-low):
                raise ValueError(f"Invalid parameter {key}.{pkey}")
            param_keys.add(pkey)
            if step == 1 and any(n != int(n) for n in (default, low, high)):
                raise ValueError(f"Invalid discrete parameter {key}.{pkey}")
            if choices and (len(choices) != 1 or not isinstance(choices[0], list) or step != 1 or
                            low != 0 or len(choices[0]) != high+1 or
                            any(not LABEL.fullmatch(c) for c in choices[0])):
                raise ValueError(f"Invalid choices for {key}.{pkey}")
    return records


HALO = {"first":"first", "second":"second", "half":"second/2",
        "twice":"2*first", "directional":"first ? first+1 : 0"}
EDITORS = {"path": 8, "warp": 19, "colors": 28, "profile": 8, "palette": 3,
           "curve": 4, "map": 9, "ramp": 10, "caption": 8, "weights": 3,
           "ghosts": 7, "matrix": 9, "audio": 14}
TIME_MODES = ("past","pair","absolute","sequence","average","trail","decay",
              "motion","flow","stabilize")


def validate_time(entry):
    mode = entry["temporal"]
    params = entry["parameters"]
    if entry["key"] == "frame_hold":
        if (mode != "absolute" or entry.get("group") != "Time" or len(params) != 2
                or params[0][0] != "frame" or params[0][3:6] != [0,1000000,1]
                or params[1][0] != "mix" or params[1][3:5] != [0,1]):
            raise ValueError("Frame Hold requires an absolute frame and mix")
        return
    if (entry.get("group") != "Time" or mode not in TIME_MODES
            or len(params) < 2 or params[0][0] != "step" or params[1][0] != "mix"
            or params[0][3:6] != [1,16,1] or params[1][3:5] != [0,1]):
        raise ValueError("Expected a time mode, integer step and mix")
    bounds = {"absolute": [(0,1000000)], "decay": [(0,1),(1,16)],
              "sequence": [(1,16)], "average": [(1,16)], "trail": [(1,16)],
              "motion": [(1,8),(0,1)], "flow": [(1,8),(0,1)],
              "stabilize": [(1,8),(0,1),(0,1)]}
    fields = bounds.get(mode)
    if fields is None:
        if len(params)>4:
            raise ValueError("Too many temporal controls")
        return
    if len(params)!=len(fields)+2:
        raise ValueError("Missing time pass controls")
    for param, (lo,hi) in zip(params[2:],fields):
        if param[3]<lo or param[4]>hi or (hi>1 and param[5]!=1):
            raise ValueError("Invalid time pass bounds")


def package_metadata(source, key, *, catalog=False):
    # Read a single literal. Never execute code from a package descriptor.
    source = source.removeprefix("-- SPDX-License-Identifier: GPL-3.0-or-later").strip()
    if not source.startswith("return [=[") or not source.endswith("]=]"):
        raise ValueError("Expected a literal package descriptor")
    entry = json.loads(source[10:-3])
    validate([entry])
    spatial = entry.get("spatial", False)
    if "temporal" in entry:
        validate_time(entry)
    elif entry.get("group") == "Time":
        raise ValueError("Time effects require a sampling mode")
    halo = entry.get("halo")
    if "passes" in entry:
        if not spatial or entry["passes"] not in ("box","gaussian") or len(entry["parameters"])!=3:
            raise ValueError("Invalid separable pass")
        x,y,_=entry["parameters"]
        if (x[3]<0 or x[4]>256 or x[5]!=1 or
                (entry["passes"]=="box" and (y[3]<0 or y[4]>256 or y[5]!=1)) or
                (entry["passes"]=="gaussian" and y[3]<=0)):
            raise ValueError("Invalid blur bounds")
    if "editor" in entry:
        editor=entry["editor"]
        if editor not in EDITORS or len(entry["parameters"])<EDITORS[editor]:
            raise ValueError(f"Invalid editor for {key}")
    if entry.get("ordered_pair") and len(entry["parameters"])<2:
        raise ValueError("Missing parameter pair")
    if "gradient" in entry and (entry.get("input")!=2 or entry["gradient"]!=6):
        raise ValueError("Use the seven-field gradient layout")
    for slot in ("input","gradient"):
        if slot in entry:
            n=entry[slot]
            if (not spatial or type(n) is not int or not 0<=n<len(entry["parameters"])
                    or not entry["parameters"][n][0].endswith("_track")):
                raise ValueError(f"Invalid {slot} selector")
    if (entry["key"] != key or (spatial and "temporal" in entry) or len(entry["parameters"]) > (64 if spatial else 8)
            or (spatial and not ((type(halo) is int and 0 <= halo <= 4096) or (isinstance(halo,str) and halo in HALO)))
            or (not spatial and "halo" in entry)
            or not (entry["id"] >= 1024 or (catalog and entry["id"]<=184))
            or entry.get("group","Color") not in ("Color","Blur and detail","Transform","Generate","Stylize","Matte and transition","Time")):
        raise ValueError(f"Invalid package {key}")
    return entry


def packages(root):
    for path in sorted((root / "tools/effects").glob("*/effect.lua")):
        directory = path.parent
        entry = package_metadata(path.read_text(encoding="utf8"), directory.name, catalog=True)
        if not (directory / "effect.slang").is_file():
            raise ValueError(f"Missing kernel for {path}")
        yield directory, entry


def canonical_controls(directory, parameters):
    """Exclude controls belonging to stock coupled editors, never a user profile."""
    fields = [p[0] for p in parameters]
    paired = set()
    for file, calls in {"ui.lua": {"pad", "wheel"}, "viewer.lua": {"point"}}.items():
        path = directory / file
        if not path.is_file():
            continue
        for line in path.read_text(encoding="utf8").splitlines():
            match = re.fullmatch(r"\s*([a-z]+)\('\s*([^'\r\n]+)'\s*,\s*'([a-z0-9_]+)'\)\s*", line)
            if not match or match[1] not in calls:
                continue
            op, first, second = match.groups()
            if op == "wheel":
                at = fields.index(second)
                paired.update(fields[at:at+3])
            else:
                paired.update((first, second))
    return paired


def supports_native_curve(entry, pkey, kind):
    rgb = pkey in ("red", "green", "blue") or pkey.endswith(("_r", "_g", "_b", "_red", "_green", "_blue"))
    return (kind not in ("enum", "toggle", "track") and "editor" not in entry
            and not rgb and pkey not in entry.get("canonical_coupled", ()))


def fixed_vectors(root, records):
    # This is shipping metadata, not a user's optional UI profile. Pin the
    # normalization bounds: native envelope values are persisted in [0, 1].
    entries = {entry["key"]: entry for entry in records}
    file = root / "tools/fixed_vectors.json"
    if not file.exists():
        return
    used = set()
    for service, kind, label, components in json.loads(file.read_text(encoding="utf8")):
        entry = entries.get(service)
        arity = {"xy": 2, "rgb": 3, "rgba": 4}.get(kind)
        if (not entry or "editor" in entry or entry["id"] >= 1024 or not arity or
                len(components) != arity or not LABEL.fullmatch(label)):
            raise ValueError(f"Invalid fixed vector declaration: {service}.{label}")
        keys = [p[0] for p in entry["parameters"]]
        fields = [x[0] for x in components]
        if any(x not in keys or (service, x) in used for x in fields):
            raise ValueError(f"Missing or overlapping vector member: {service}.{label}")
        first = keys.index(fields[0])
        if fields != keys[first:first+arity]:
            raise ValueError(f"Non-contiguous vector members: {service}.{label}")
        for key, low, high in components:
            p = entry["parameters"][keys.index(key)]
            if p[3:5] != [low, high] or p[5] == 1 or key.endswith("_track"):
                raise ValueError(f"Fixed vector normalization/shape changed: {service}.{key}")
            used.add((service, key))
        entry.setdefault("fixed_vectors", []).append((first+1, kind, label, arity))
        entry.setdefault("vector_fields", set()).update(fields)


def catalog_records(root):
    records = []
    for directory, entry in packages(root):
        if entry["id"] >= 1024:
            entry.setdefault("group", "Stylize" if entry.get("spatial") else "Color")
        if "temporal" in entry:
            entry["spatial"] = True
        entry["canonical_coupled"] = canonical_controls(directory, entry["parameters"])
        if entry.get("ordered_pair"):
            entry["canonical_coupled"].update(p[0] for p in entry["parameters"][:2])
        records.append(entry)
    fixed_vectors(root, records)
    records.sort(key=lambda e:e["id"])
    return validate(records)


def package_outputs(root):
    time_body, time_calls = [], []
    spatial_body, spatial_calls = [], []
    kernels, overlays, cases, gradients = [], [], [], []
    body = ["// Generated from tools/effects by generate_point_effects.py"]
    for directory, entry in packages(root):
        key = entry["key"]
        source = f'#include "../../../tools/effects/{key}/effect.slang"'
        spatial = entry.get("spatial", False)
        if "temporal" in entry:
            spatial = True
            time_body.append(source)
            time_calls.append(f"    if(id=={entry['id']}) return effect_{key}(xy,x,y,z,a);")
        elif spatial:
            spatial_body.append(source)
            if "gradient" in entry:
                gradients.append(f"    if(id=={entry['id']}) return gradient_{key}(x,y,z,a,extra);")
            spatial_calls.append(f"    if(id=={entry['id']}) return effect_{key}(xy,center);")
        else:
            body.append(source)
            kernels.append(f"    if(id=={entry['id']}) return effect_{key}(x,a,b,alpha,w);")
        overlay = directory / "overlay.slang"
        if overlay.exists():
            body.append(overlay.read_text(encoding="utf8").rstrip())
            overlays.append(f"    if(id=={entry['id']}) return overlay_{key}(shown,stage,xy);")
        # Nonuniform generators and filters use the catalog image oracle.
        if entry["id"]<=184 and "temporal" not in entry and entry["id"] not in (8,19):
            continue
        tests = json.loads((directory / "tests/defaults.json").read_text(encoding="utf8"))
        for color, rgb in (("black",0),("white",16777215)):
            v=tests[color]
            if len(v)!=(4 if spatial else 3) or any(type(x) not in (int,float) or not math.isfinite(x) for x in v):
                raise ValueError(f"Invalid {key} fixture")
            if not spatial:
                v=[0.5*x for x in v]+[0.5]
            expected=",".join(str(x) for x in v)
            cases.append(f'    checkPackage("reamier.{key}",{rgb},{{{expected}}});')
    body += ["float3 packagePoint(int id,float3 x,float4 a,float4 b,float alpha,float3 w) {", *kernels, "    return x;", "}",
             "float4 packageOverlay(int id,float4 shown,float4 stage,int2 xy) {", *overlays, "    return shown;", "}"]
    time_body += ["float4 packageTime(int id,int2 xy,float4 x,float4 y,float4 z,float4 a) {",
                  *time_calls, "    return x;", "}"]
    yield root / "src/render/slang/time_packages.slang", "\n".join(time_body+[""])
    spatial_body += ["float4 packageGradient(int id,float4 x,float4 y,float4 z,float4 a,float2 extra) {",
                     *gradients, "    return x;", "}"]
    spatial_body += ["float4 packageSpatial(int id,int2 xy,float4 center) {", *spatial_calls,
                     "    return center;", "}"]
    yield root / "src/render/slang/spatial_packages.slang", "\n".join(spatial_body+[""])
    yield root / "src/render/slang/packages.slang", "\n".join(body+[""])
    yield root / "tests/render/package_cases.inc", "\n".join(cases+[""])


def outputs(records):
    note = "// Generated by tools/generate_point_effects.py; edit tools/effects/<key>/effect.lua.\n"
    cpp = ["// SPDX-License-Identifier: GPL-3.0-or-later", note.rstrip(), "#pragma once",
           "#include <string_view>", "", "namespace reamier {",
           "inline constexpr int point_dispatch = 15;",
           "inline constexpr int spatial_dispatch = (1 << 21) | point_dispatch;",
           "enum class PointId : int {"]
    cpp += [f"    {e['key']} = {e['id']}," for e in records]
    cpp += ["};",
            "struct PointParameter { const char* key; double initial, low, high; bool discrete; bool hold; bool native_curve; bool vector_curve=false; };",
            "struct PointEffect {",
            "    PointId id;",
            "    const char* service;",
            "    bool neutral;",
            "    bool spatial;",
            "    int count;",
            "    const PointParameter* parameters;",
            "};",
            "inline constexpr PointParameter point_fields[] = {"]
    entries = []
    offset = 0
    slang = ["// SPDX-License-Identifier: GPL-3.0-or-later", note.rstrip(), "#define RM_POINT_DISPATCH 15",
             "#define RM_SPATIAL_DISPATCH ((1 << 21) | RM_POINT_DISPATCH)"]
    lua = ["-- SPDX-License-Identifier: GPL-3.0-or-later", "-- " + note[3:].rstrip(), "return {"]
    for e in records:
        key, ident, name, params = (e[k] for k in ("key", "id", "name", "parameters"))
        plugin = f"reamier.{key}"
        kind = str(e.get("spatial", False)).lower()
        entries.append(f'    {{PointId::{key}, "reamier.{key}", {str(e["neutral"]).lower()}, {kind}, {len(params)}, point_fields+{offset}}},')
        offset += len(params)
        slang += [f"#define RM_POINT_{key.upper()} {ident}"]
        group = ("Color" if ident <= 11 or 20 <= ident <= 31 else
                 "Blur and detail" if 12 <= ident <= 19 or 44 <= ident <= 47 else
                 "Transform" if 40 <= ident <= 43 or 63 <= ident <= 81 else
                 "Generate" if 35 <= ident <= 38 or ident >= 82 else "Stylize")
        group = e.get("group", group)
        editor = f'editor={quote(e["editor"])}, ' if "editor" in e else ""
        if "gradient" in e:
            editor += "gradient=true, "
        vectors = ", ".join(f"[{i}]={{kind={quote(k)},label={quote(l)},arity={a}}}"
                            for i,k,l,a in e.get("fixed_vectors", ()))
        if vectors:
            editor += f"fixed_vectors={{{vectors}}}, "
        lua += [f'  {{ {editor}group={quote(group)}, name={quote(name)}, plugin={quote(plugin)}, values={{']
        for idx, (pkey, label, initial, low, high, step, *choices) in enumerate(params, 1):
            discrete = str(step == 1).lower()
            kind = ("enum" if choices else "toggle" if step == 1 and (low,high)==(0,1)
                    else "track" if pkey.endswith("_track") else "integer" if step == 1
                    else "angle" if pkey.endswith("_deg") else "float")
            hold = str(kind in ("enum","toggle","track")).lower()
            member = pkey in e.get("vector_fields", ())
            native = str(member or supports_native_curve(e, pkey, kind)).lower()
            vector = ", vector_curve=true, vector_range_required=true" if member else ""
            cpp_vector = ", true" if member else ""
            cpp += [f"        {{\"{pkey}\", {initial}, {low}, {high}, {discrete}, {hold}, {native}{cpp_vector}}},"]
            lua += ["    { key=" + quote(pkey) + ", label=" + quote(label) + ", low=" + str(low) + ", high=" + str(high) + ", initial=" + str(initial) + ", discrete=" + discrete + ", kind=" + quote(kind) + ", hold=" + hold + ", native_curve=" + native + vector + ", choices={" +
                    ",".join(quote(c) for c in (choices[0] if choices else [])) + "} },"]
        lua += ["  } },"]
    cpp += ["};", "inline constexpr PointEffect point_effects[] = {", *entries, "};",
            "inline constexpr const char* point_name(PointId id) {",
            "    switch (id) {",
            *[f"    case PointId::{e['key']}: return {quote(e['name'])};" for e in records],
            '    default: return "effect";',
            "    }",
            "}",
            "inline constexpr const PointEffect* point_effect(std::string_view service) {",
            "    for (const auto& e : point_effects) if (service == e.service) return &e;",
            "    return nullptr;",
            "}",
            "enum class Payload { none, "+", ".join(EDITORS)+" };",
            "inline constexpr Payload payload(PointId id) {",
            "    switch(id) {",
            *[f"    case PointId::{e['key']}: return Payload::{e['editor']};" for e in records if "editor" in e],
            "    default: return Payload::none;",
            "    }",
            "}",
            "enum class TimeMode { none, "+", ".join(TIME_MODES)+" };",
            "inline constexpr TimeMode time_mode(PointId id) {",
            "    switch(id) {",
            *[f"    case PointId::{e['key']}: return TimeMode::{e['temporal']};" for e in records if "temporal" in e],
            "    default: return TimeMode::none;",
            "    }",
            "}",
            "inline constexpr bool package_point(int id,int fields) {",
            "    return id>=1024 && id<=65535 && fields>=1 && fields<=8;",
            "}",
            "inline constexpr bool spatial_package(int id,int fields,int halo) {",
            "    return id>=1024 && id<=65535 && fields>=1 && fields<=64 && halo>=0 && halo<=4096;",
            "}",
            "inline constexpr int package_halo(int id,int first=0,int second=0) {",
            "    switch(id) {",
            *[f"    case {e['id']}: return {HALO.get(e['halo'],e['halo'])};" for e in records if "halo" in e],
            "    default: return -1;",
            "    }",
            "}",
            *[line for role in ("input","gradient","passes","ordered_pair") for line in [
                f"inline constexpr int package_{role}(int id) {{",
                *[f"    if(id=={e['id']}) return {int(dict(box=1,gaussian=2).get(e[role],e[role]))};"
                  for e in records if role in e],
                "    return -1;", "}"]],
            "inline constexpr int point_operation(int id, int count) {",
            "    if (id>=1024 && (package_halo(id)<0 ? !package_point(id,count) : !spatial_package(id,count,package_halo(id)))) return 0;",
            "    if (count <= 0) return 0;",
            "    for (const auto& e : point_effects) if (id == int(e.id) && (count == e.count || (payload(e.id) == Payload::audio && count > e.count))) return e.spatial ? spatial_dispatch : point_dispatch;",
            "    return 0;",
            "}",
            "}", ""]
    inventory = ["# エフェクトの設定値", "",
                 "[操作と制約](effect-references.md) · [計算方法](slang-effects.md)", "",
                 "各行に初期値と範囲を示します。選択肢の番号は左から 0、1、2 の順です。", "",
                 "| ID | エフェクト | 初期値と範囲 |", "|---:|---|---|"]
    for e in records:
        fields = []
        for _, label, initial, low, high, _, *choices in e["parameters"]:
            options = " / ".join(choices[0]) if choices else f"{low} … {high}"
            fields.append(f"{label} {initial} ({options})")
        inventory.append(f"| {e['id']} | {e['name']} | " + "<br>".join(fields) + " |")
    yield ROOT / "docs/effect-parameters.md", "\n".join(inventory + [""])
    yield ROOT / "include/reamier/point_registry.hpp", "\n".join(cpp)
    yield ROOT / "src/render/slang/point_ids.slang", "\n".join(slang+[""])
    yield ROOT / "tools/point_effects.lua", "\n".join(lua+["}", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    catalog = catalog_records(ROOT)
    stale = []
    for path, content in [*outputs(catalog), *package_outputs(ROOT)]:
        if args.check:
            if not path.exists() or path.read_text(encoding="utf8") != content:
                stale.append(str(path.relative_to(ROOT)))
        else:
            path.write_bytes(content.encode("utf8"))
    if stale:
        sys.exit("Regenerate point effect adapters: " + ", ".join(stale))


if __name__ == "__main__":
    main()
