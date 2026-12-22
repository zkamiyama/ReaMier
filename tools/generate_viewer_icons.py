#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rasterize the bundled Viewer SVG subset; never used at runtime.

The input is fixed repo artwork on a 24x24 viewBox with round strokes.
Unsupported XML/SVG constructs are build errors, not silently ignored.
"""
import argparse
from itertools import groupby
from math import atan2, ceil, cos, pi, sin, sqrt
from pathlib import Path
import re
import xml.etree.ElementTree as ET

NAMES = ("fit", "store", "wipe", "difference", "roi", "picker", "display",
         "lock", "overscan", "more")
MIN, MAX, SS = 16, 48, 8
NS = "{http://www.w3.org/2000/svg}"
TOKEN = re.compile(r"[A-Za-z]|[+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?")


def arc(start, stop, radius, large, sweep):
    """Circular subset of SVG 2 implementation notes B.2.4/B.2.5."""
    if start == stop:
        return []
    if radius == 0:
        return [stop]
    x1, y1 = start
    x2, y2 = stop
    dx, dy = (x1-x2)/2, (y1-y2)/2
    r = max(radius, sqrt(dx*dx+dy*dy))
    ratio = sqrt(max(0, (r*r-dx*dx-dy*dy)/(dx*dx+dy*dy)))
    sign = -1 if large == sweep else 1
    cx = (x1+x2)/2 + sign*dy*ratio
    cy = (y1+y2)/2 - sign*dx*ratio
    a = atan2(y1-cy, x1-cx)
    b = atan2(y2-cy, x2-cx)
    angle = (b-a) % (2*pi) if sweep else -((a-b) % (2*pi))
    n = max(1, ceil(abs(angle)*24/pi))  # <= 7.5 degrees per chord
    return [(cx+r*cos(a+angle*i/n), cy+r*sin(a+angle*i/n))
            for i in range(1, n)] + [stop]


def paths(data):
    points = TOKEN.findall(data)
    if TOKEN.sub("", data).replace(",", "").strip():
        raise ValueError("Unsupported SVG path syntax")
    x = y = 0.
    path = []
    out = []
    command = None
    index = 0
    while index < len(points):
        if points[index].isalpha():
            command = points[index]
            index += 1
        if command is None or command.upper() not in "MLHVAZ":
            raise ValueError("Unsupported SVG command")
        rel = command.islower()
        key = command.upper()
        if key == "Z":
            if not path:
                raise ValueError("Empty SVG subpath")
            path.append(path[0])
            x, y = path[-1]
            command = None
            continue
        n = {"M": 2, "L": 2, "H": 1, "V": 1, "A": 7}[key]
        vals = list(map(float, points[index:index+n]))
        if len(vals) != n:
            raise ValueError("Truncated SVG path")
        index += n
        if key in "ML":
            tx, ty = vals[0]+(x if rel else 0), vals[1]+(y if rel else 0)
        elif key == "H":
            tx, ty = vals[0]+(x if rel else 0), y
        elif key == "V":
            tx, ty = x, vals[0]+(y if rel else 0)
        else:
            rx, ry, rotate, large, sweep, ax, ay = vals
            if rx != ry or rx < 0 or rotate != 0 or large not in (0, 1) or sweep not in (0, 1):
                raise ValueError("Only unrotated circular SVG arcs are supported")
            tx, ty = ax+(x if rel else 0), ay+(y if rel else 0)
            if not path:
                raise ValueError("SVG path must start with move")
            path.extend(arc((x, y), (tx, ty), rx, large, sweep))
        if key == "M":
            path = [(tx, ty)]
            out.append(path)
            command = "l" if rel else "L"
        elif key != "A":
            if not path:
                raise ValueError("SVG path must start with move")
            path.append((tx, ty))
        x, y = tx, ty
    return out


def geometry(svg):
    source = svg.read_text(encoding="utf-8")
    if "<!" in re.sub(r"<!--.*?-->", "", source, flags=re.S):
        raise ValueError(f"Unexpected declaration: {svg}")
    root = ET.fromstring(source)
    expected = {"viewBox": "0 0 24 24", "fill": "none", "stroke": "currentColor",
                "stroke-width": "2", "stroke-linecap": "round", "stroke-linejoin": "round"}
    if root.tag != NS+"svg" or any(root.get(k) != v for k, v in expected.items()) or \
            set(root.attrib) - set(expected) - {"width", "height"}:
        raise ValueError(f"Unsupported SVG root: {svg}")
    shapes = []
    for child in root:
        if child.tag == NS+"path" and set(child.attrib) == {"d"} and not len(child):
            shapes.extend(paths(child.attrib["d"]))
        elif child.tag == NS+"rect" and not len(child) and \
                set(child.attrib) <= {"x", "y", "width", "height", "rx", "ry"}:
            x, y, w, h, rx, ry = (float(child.get(k, "0"))
                                 for k in ("x", "y", "width", "height", "rx", "ry"))
            if rx != ry or min(x,y,w,h,rx,ry) < 0 or 2*rx > min(w,h):
                raise ValueError(f"Unsupported SVG rect: {svg}")
            shapes.extend(paths(f"M{x+rx} {y} H{x+w-rx} a{rx} {rx} 0 0 1 {rx} {rx}"
                                f"V{y+h-rx} a{rx} {rx} 0 0 1 {-rx} {rx}"
                                f"H{x+rx} a{rx} {rx} 0 0 1 {-rx} {-rx}"
                                f"V{y+rx} a{rx} {rx} 0 0 1 {rx} {-rx} Z"))
        else:
            raise ValueError(f"Unsupported SVG child: {svg}")
    epsilon = 1e-8
    if not shapes or any(not (1-epsilon <= v <= 23+epsilon) for p in shapes for pt in p for v in pt):
        raise ValueError(f"Artwork outside safe stroke/viewBox bounds: {svg}")
    return [(a,b) for p in shapes for a,b in zip(p,p[1:]) if a != b]


def mask(segments, size):
    extent = size*SS
    factor = extent/24
    cover = bytearray(extent*extent)
    r = factor  # authored 2-unit stroke => one unit radius, circular caps/joins
    rr = r*r
    for (ax,ay),(bx,by) in segments:
        ax, ay, bx, by = (v*factor for v in (ax,ay,bx,by))
        dx, dy = bx-ax, by-ay
        inv = 1/(dx*dx+dy*dy)
        for py in range(max(0,int(min(ay,by)-r)), min(extent,ceil(max(ay,by)+r))):
            sy = py+.5-ay
            row = py*extent
            for px in range(max(0,int(min(ax,bx)-r)), min(extent,ceil(max(ax,bx)+r))):
                if cover[row+px]:
                    continue
                sx = px+.5-ax
                t = max(0.,min(1.,(sx*dx+sy*dy)*inv))
                u, v = sx-t*dx, sy-t*dy
                if u*u+v*v <= rr:
                    cover[row+px] = 1
    return bytes((255*sum(sum(cover[y*extent+x:y*extent+x+SS]) for y in range(py,py+SS))
                  +SS*SS//2)//(SS*SS)
                 for py in range(0,extent,SS) for x in range(0,extent,SS))


def serialize(directory):
    rle, offsets = [], [0]
    for name in NAMES:
        segments = geometry(directory/(name+".svg"))
        for size in range(MIN,MAX+1):
            for value, occurrence in groupby(mask(segments,size)):
                count = sum(1 for _ in occurrence)
                while count:
                    take = min(255,count)
                    rle.extend((take,value))
                    count -= take
            offsets.append(len(rle))
    def rows(values):
        return "\n".join("    "+",".join(str(v) for v in values[i:i+24])+","
                         for i in range(0,len(values),24))
    return ("// Generated by tools/generate_viewer_icons.py from bundled SVGs.\n"
            "#pragma once\n#include <cstdint>\nnamespace rv::icons::data {\n"
            f"inline constexpr int low={MIN}, high={MAX}, count={len(NAMES)};\n"
            "inline constexpr std::uint32_t offsets[]={\n"+rows(offsets)+"\n};\n"
            "inline constexpr std::uint8_t bytes[]={\n"+rows(rle)+"\n};\n}\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    result = serialize(args.assets)
    args.output.write_text(result, encoding="utf-8", newline="\n")
