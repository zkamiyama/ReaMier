# SPDX-License-Identifier: GPL-3.0-or-later
"""A wide schema must survive the JSFX adapter's slider budget."""
from pathlib import Path
import sys

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from generate_point_effects import outputs, validate

records = [dict(key="wide", id=1, name="Wide", neutral=False,
                parameters=[[f"value_{i}", f"Value {i}", 0, 0, 1, 1] for i in range(257)])]
files = {path.name: content for path, content in outputs(validate(records))}
header = files["point_registry.hpp"]
assert "257, 64, point_fields+0" in header and '"value_256"' in header
assert "slider64:" in files["wide_v1.jsfx"] and "slider65:" not in files["wide_v1.jsfx"]
assert '"value_63"' in files["point_effects.lua"] and '"value_64"' not in files["point_effects.lua"]
