#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Validate one catalog and emit its stable C++, Slang, Lua and JSFX adapters."""
import argparse
import json
import math
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IDENT = re.compile(r"[a-z][a-z0-9_]*")
LABEL = re.compile(r"[A-Za-z0-9 ()-]+")
JSFX_SLIDERS = 64  # Host adapter budget only. Render schemas are independent.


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


# Keys reserve the original persisted IDs, not a separate execution path.
BUILTIN_IDS = {'echo': 169, 'temporal_median': 170, 'motion_trail': 171, 'accumulation': 172, 'frame_hold': 173, 'temporal_denoise': 174, 'time_displacement': 175, 'adaptive_motion_blur': 176, 'flow_interpolation': 177, 'frame_difference': 178, 'temporal_luma_key': 179, 'stabilization': 180, 'motion_smear': 181, 'optical_distortion': 182, 'rolling_shutter': 183, 'invert': 8, 'mosaic': 19}
TIME_MODES = ("past","pair","absolute","sequence","average","trail","decay",
              "motion","flow","stabilize")


def validate_time(entry):
    mode = entry["temporal"]
    params = entry["parameters"]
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


def package_metadata(source, key):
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
    if (entry["key"] != key or (spatial and "temporal" in entry) or len(entry["parameters"]) > (64 if spatial else 8)
            or (spatial and (type(halo) is not int or not 0 <= halo <= 4096))
            or (not spatial and "halo" in entry)
            or not (entry["id"] >= 1024 or BUILTIN_IDS.get(key) == entry["id"])
            or not LABEL.fullmatch(entry.get("group", "Color"))):
        raise ValueError(f"Invalid package {key}")
    return entry


def packages(root):
    for path in sorted((root / "tools/effects").glob("*/effect.lua")):
        directory = path.parent
        entry = package_metadata(path.read_text(encoding="utf8"), directory.name)
        if not (directory / "effect.slang").is_file():
            raise ValueError(f"Missing kernel for {path}")
        yield directory, entry


def catalog_records(root):
    records = json.loads((root / "tools/point_effects.json").read_text(encoding="utf8"))
    for directory, entry in packages(root):
        if entry["id"] >= 1024:
            entry.setdefault("group", "Stylize" if entry.get("spatial") else "Color")
        if "temporal" in entry:
            entry["spatial"] = True
        records.append(entry)
    records.sort(key=lambda e:e["id"])
    return validate(records)


def package_outputs(root):
    time_body, time_calls = [], []
    spatial_body, spatial_calls = [], []
    kernels, overlays, cases = [], [], []
    body = ["// Generated from tools/effects by generate_point_effects.py"]
    for directory, entry in packages(root):
        key = entry["key"]
        source = (directory / "effect.slang").read_text(encoding="utf8").rstrip()
        spatial = entry.get("spatial", False)
        if "temporal" in entry:
            spatial = True
            time_body.append(source)
            time_calls.append(f"    if(id=={entry['id']}) return effect_{key}(xy,x,y,z,a);")
        elif spatial:
            spatial_body.append(source)
            spatial_calls.append(f"    if(id=={entry['id']}) return effect_{key}(xy,center);")
        else:
            body.append(source)
            kernels.append(f"    if(id=={entry['id']}) return effect_{key}(x,a,b);")
        overlay = directory / "overlay.slang"
        if overlay.exists():
            body.append(overlay.read_text(encoding="utf8").rstrip())
            overlays.append(f"    if(id=={entry['id']}) return overlay_{key}(shown,stage,xy);")
        tests = json.loads((directory / "tests/defaults.json").read_text(encoding="utf8"))
        for color, rgb in (("black",0),("white",16777215)):
            v=tests[color]
            if len(v)!=(4 if spatial else 3) or any(type(x) not in (int,float) or not math.isfinite(x) for x in v):
                raise ValueError(f"Invalid {key} fixture")
            if not spatial:
                v=[0.5*x for x in v]+[0.5]
            expected=",".join(str(x) for x in v)
            cases.append(f'    checkPackage("reamier.{key}",{rgb},{{{expected}}});')
    body += ["float3 packagePoint(int id,float3 x,float4 a,float4 b) {", *kernels, "    return x;", "}",
             "float4 packageOverlay(int id,float4 shown,float4 stage,int2 xy) {", *overlays, "    return shown;", "}"]
    time_body += ["float4 packageTime(int id,int2 xy,float4 x,float4 y,float4 z,float4 a) {",
                  *time_calls, "    return x;", "}"]
    yield root / "src/render/slang/time_packages.slang", "\n".join(time_body+[""])
    spatial_body += ["float4 packageSpatial(int id,int2 xy,float4 center) {", *spatial_calls,
                     "    return center;", "}"]
    yield root / "src/render/slang/spatial_packages.slang", "\n".join(spatial_body+[""])
    yield root / "src/render/slang/packages.slang", "\n".join(body+[""])
    yield root / "tests/render/package_cases.inc", "\n".join(cases+[""])


def outputs(records):
    note = "// Generated by tools/generate_point_effects.py; edit tools/point_effects.json.\n"
    cpp = ["// SPDX-License-Identifier: GPL-3.0-or-later", note.rstrip(), "#pragma once",
           "#include <string_view>", "", "namespace reamier {",
           "inline constexpr int point_dispatch = 15;",
           "inline constexpr int spatial_dispatch = (1 << 21) | point_dispatch;",
           "enum class PointId : int {"]
    cpp += [f"    {e['key']} = {e['id']}," for e in records]
    cpp += ["};",
            "struct PointParameter { const char* key; double initial, low, high; bool discrete; bool hold; };",
            "struct PointEffect {",
            "    PointId id;",
            "    const char* service;",
            "    const char* plugin;",
            "    bool neutral;",
            "    bool spatial;",
            "    int count;",
            "    int jsfx_count;",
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
        plugin = f"ReaMier/{key}_v1.jsfx"
        kind = str(e.get("spatial", False)).lower()
        exposed = min(len(params), JSFX_SLIDERS)
        entries.append(f'    {{PointId::{key}, "reamier.{key}", "{plugin}", {str(e["neutral"]).lower()}, {kind}, {len(params)}, {exposed}, point_fields+{offset}}},')
        offset += len(params)
        slang += [f"#define RM_POINT_{key.upper()} {ident}"]
        group = ("Color" if ident <= 11 or 20 <= ident <= 31 else
                 "Blur and detail" if 12 <= ident <= 19 or 44 <= ident <= 47 else
                 "Transform" if 40 <= ident <= 43 or 63 <= ident <= 81 else
                 "Generate" if 35 <= ident <= 38 or ident >= 82 else "Stylize")
        group = e.get("group", group)
        lua += [f'  {{ group={quote(group)}, name={quote(name)}, plugin={quote(plugin)}, values={{']
        marker = [f"desc:ReaMier {name}", "// SPDX-License-Identifier: GPL-3.0-or-later",
                  note.rstrip(), "// Video parameter marker only. Does not alter audio samples."]
        for idx, (pkey, label, initial, low, high, step, *choices) in enumerate(params, 1):
            discrete = str(step == 1).lower()
            kind = ("enum" if choices else "toggle" if step == 1 and (low,high)==(0,1)
                    else "track" if pkey.endswith("_track") else "integer" if step == 1
                    else "angle" if pkey.endswith("_deg") else "float")
            hold = str(kind in ("enum","toggle","track")).lower()
            cpp += [f"        {{\"{pkey}\", {initial}, {low}, {high}, {discrete}, {hold}}},"]
            lua += ["    { key=" + quote(pkey) + ", label=" + quote(label) + ", low=" + str(low) + ", high=" + str(high) + ", initial=" + str(initial) + ", discrete=" + discrete + ", kind=" + quote(kind) + ", hold=" + hold + ", choices={" +
                    ",".join(quote(c) for c in (choices[0] if choices else [])) + "} },"]
            if idx > exposed:
                continue
            enum = "{" + ",".join(choices[0]) + "}" if choices else ""
            marker += [f"slider{idx}:{initial}<{low},{high},{step}{enum}>{label}"]
        lua += ["  } },"]
        marker += ["options:no_meter", "", "@init", "ext_nodenorm = 1;", "ext_tail_size = -2;", ""]
        yield ROOT / f"tools/jsfx/{key}_v1.jsfx", "\n".join(marker)
    cpp += ["};", "inline constexpr PointEffect point_effects[] = {", *entries, "};",
            "inline constexpr const PointEffect* point_effect(std::string_view service) {",
            "    for (const auto& e : point_effects) if (service == e.service) return &e;",
            "    return nullptr;",
            "}",
            "inline constexpr const PointEffect* point_plugin(std::string_view plugin) {",
            "    for (const auto& e : point_effects) if (plugin == e.plugin) return &e;",
            "    return nullptr;",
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
            "inline constexpr int package_halo(int id) {",
            *[f"    if(id=={e['id']}) return {e['halo']};" for e in records if "halo" in e],
            "    return -1;",
            "}",
            "inline constexpr int point_operation(int id, int count) {",
            "    if (id>=1024 && (package_halo(id)<0 ? !package_point(id,count) : !spatial_package(id,count,package_halo(id)))) return 0;",
            "    if (count <= 0) return 0;",
            "    for (const auto& e : point_effects) if (id == int(e.id) && (count == e.count || (e.id == PointId::audio_display && count > e.count))) return e.spatial ? spatial_dispatch : point_dispatch;",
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
