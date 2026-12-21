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
assert '"value_63"' in files["point_effects.lua"] and '"value_256"' in files["point_effects.lua"]

from generate_point_effects import package_metadata
import json
example=dict(key="third_party", id=1024, name="Sample", neutral=False,
             parameters=[["strength","Strength",1,0,2,0.01]])
literal=lambda e:"return [=["+json.dumps(e)+"]=]"
assert package_metadata(literal(example),"third_party")==example
for invalid in ["os.execute('bad')",literal(dict(example,id=183)),
                literal(dict(example,parameters=example["parameters"]*9)),
                literal(dict(example,spatial=True)),literal(dict(example,key="another"))]:
    try:
        package_metadata(invalid,"third_party")
    except ValueError:
        continue
    raise AssertionError("Invalid package accepted")
