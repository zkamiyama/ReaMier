# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile one Slang entry for both backends. Reject ABI drift at build time."""
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys


def layout(reflection, host):
    params = {p["name"]: p for p in reflection["parameters"]}
    entry, = reflection["entryPoints"]
    if entry["threadGroupSize"] != [8, 8, 1]:
        raise ValueError("Dispatch geometry differs from the host")
    bindings = {k: (v["binding"]["kind"], v["binding"]["index"]) for k, v in params.items()}
    expected = {"p": ("pushConstantBuffer", 0), "specialized": ("specializationConstant", 0)}
    for i, name in enumerate(("raw", "other", "mask", "outputData")):
        expected[name] = ("descriptorTableSlot", i)
    if bindings != expected:
        raise ValueError(f"Unexpected resource layout {bindings}")
    block = params["p"]["type"]["elementType"]
    fields, checks, cpu_checks = [], [], []
    for field in block["fields"]:
        name = field["name"]
        ty = field["type"]
        scalar = ty.get("elementType", ty)["scalarType"]
        ctype = {"float32": "float", "int32": "int"}[scalar]
        suffix = f'[{ty["elementCount"]}]' if ty["kind"] == "vector" else ""
        fields.append(f"    {ctype} {name}{suffix};")
        offset = field["binding"]["offset"]
        checks.append(f"static_assert(offsetof(PushConstants, {name}) == {offset});")
        # Slang may disambiguate identical field names with different suffixes.
        cpu_name, = re.findall(r"\b(" + name + r"_\d+);", host.split("struct Constants_0", 1)[1].split("};", 1)[0])
        cpu_checks.append(f"static_assert(offsetof(Constants_0, {cpu_name}) == {offset});")
    return "\n".join(["#pragma once", "#include <cstddef>", "#include <vector>", "#include <string>", "namespace reamier::detail {",
                      "struct PushConstants {", *fields, "};", "static_assert(sizeof(PushConstants)==128);",
                      "struct Constants : PushConstants {",
                      "    std::vector<float> values;",
                      "    std::string stage_id;",
                      "    float scalar(std::size_t i) const { return i<values.size()?values[i]:0.f; }",
                      "};",
                      *checks, "}", "#ifdef RM_CHECK_CPU_ABI", "static_assert(sizeof(Constants_0)==128);",
                      *cpu_checks, "#endif", ""])


def build(compiler, source, dest):
    dest.mkdir(exist_ok=True, parents=True)
    def run(*args):
        subprocess.run([compiler, *args], check=True)
    for name, flags in (("host", ["-DRM_CPU"]), ("device", [])):
        run(source, *flags, "-o", dest / f"{name}.slang-module")
    entry = ["-entry", "reamierComposite", "-fp-mode", "precise"]
    run(dest / "host.slang-module", *entry, "-target", "cpp", "-o", dest / "host.cpp")
    run(dest / "device.slang-module", *entry, "-target", "spirv", "-profile", "spirv_1_0",
        "-o", dest / "device.spv", "-reflection-json", dest / "reflection.json")
    reflection = json.loads((dest / "reflection.json").read_text(encoding="utf8"))
    header = layout(reflection, (dest / "host.cpp").read_text(encoding="utf8"))
    (dest / "kernel_layout.hpp").write_text(header, encoding="utf8")
    write_spirv(dest / "device.spv", dest / "compute_spv.h", "reamier_shader", True)
    run(source, "-DRM_YUV_PREVIEW", "-entry", "reamierYuvFit", "-fp-mode", "precise",
        "-target", "spirv", "-profile", "spirv_1_0", "-o", dest / "yuv.spv",
        "-reflection-json", dest / "yuv_reflection.json")
    yuv = json.loads((dest / "yuv_reflection.json").read_text(encoding="utf8"))
    # Same generated UBO and descriptor layout as the build-checked default.
    # Slang reflects all module parameters, including unused B/mask bindings.
    if yuv["parameters"] != reflection["parameters"] or yuv["entryPoints"][0]["threadGroupSize"] != [8, 8, 1]:
        raise ValueError("YUV pipeline layout differs from the compositor")
    write_spirv(dest / "yuv.spv", dest / "yuv_spv.h", "reamier_yuv_shader", False)


def write_spirv(spv, header, symbol, hash_default):
    binary = spv.read_bytes()
    words = struct.unpack(f"<{len(binary)//4}I", binary)
    if words[0] != 0x07230203:
        raise ValueError("Invalid SPIR-V header")
    # The standalone device and the MLT-owned device only guarantee Shader.
    i = 5
    while i < len(words):
        count, op = words[i] >> 16, words[i] & 65535
        if not count or (op == 17 and words[i+1] != 1):
            raise ValueError("Invalid instruction or optional Vulkan capability")
        i += count
    with header.open("w", encoding="ascii") as out:
        print("#pragma once\n#include <cstdint>", file=out)
        if hash_default:
            print(f'constexpr char kernel_hash[] = "{hashlib.sha256(binary).hexdigest()}";', file=out)
        print(f"constexpr std::uint32_t {symbol}[] = {{", file=out)
        for i in range(0, len(words), 8):
            print(",".join(map(str, words[i:i+8])) + ",", file=out)
        print("};", file=out)


if __name__ == "__main__":
    build(sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3]))
