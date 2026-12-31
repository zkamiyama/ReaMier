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
assert "257, point_fields+0" in header and '"value_256"' in header
assert '"value_63"' in files["point_effects.lua"] and '"value_256"' in files["point_effects.lua"]

from generate_point_effects import package_metadata
import json
example=dict(key="third_party", id=1024, name="Sample", neutral=False,
             parameters=[["strength","Strength",1,0,2,0.01]])
literal=lambda e:"return [=["+json.dumps(e)+"]=]"
assert package_metadata(literal(example),"third_party")==example
for invalid in ["os.execute('bad')",literal(dict(example,id=183)),literal(dict(example,id=184)),
                literal(dict(example,parameters=example["parameters"]*9)),
                literal(dict(example,spatial=True)),literal(dict(example,key="another"))]:
    try:
        package_metadata(invalid,"third_party")
    except ValueError:
        continue
    raise AssertionError("Invalid package accepted")

wide=dict(example,spatial=True,halo=4096,parameters=records[0]["parameters"][:64])
assert package_metadata(literal(wide),"third_party")==wide
for change in [dict(halo=-1),dict(halo=True),dict(halo=4097),
               dict(parameters=records[0]["parameters"][:65]),dict(spatial=False)]:
    try:
        package_metadata(literal(dict(wide,**change)),"third_party")
    except ValueError:
        continue
    raise AssertionError(change)

time=dict(example,group="Time",temporal="past",parameters=[
    ["step","Step",1,1,16,1],["mix","Mix",1,0,1,0.001]])
assert package_metadata(literal(time),"third_party")==time
for change in [dict(temporal="unknown"),dict(temporal="motion"),dict(halo=0),
               dict(parameters=time["parameters"][::-1]),dict(group="Color")]:
    try:
        package_metadata(literal(dict(time,**change)),"third_party")
    except ValueError:
        continue
    raise AssertionError(change)

from generate_point_effects import catalog_records, ROOT
catalog=catalog_records(ROOT)
cloner=catalog[183]
assert cloner["key"]=="cloner" and cloner["id"]==184 and cloner["halo"]==4096
assert cloner["parameters"][0][-1]==["Linear","Radial","Grid"]
assert cloner["parameters"][1]==["count","Count",6,1,2147483647,1]
assert cloner["parameters"][4]==["columns","Columns",3,1,2147483647,1]
assert not any(p.suffix==".jsfx" for p,_ in outputs(catalog))
assert [p.name for p in (ROOT/"tools/jsfx").glob("*.jsfx")]==["video_control_v1.jsfx"]
assert ".jsfx" not in header and ".jsfx" not in files["point_effects.lua"]

# All catalog parameters have one editable descriptor.
assert {p.parent.name for p in (ROOT/"tools/effects").glob("*/effect.lua")}=={e["key"] for e in catalog}
for effect in catalog:
    key=effect["key"]
    source=ROOT/"tools/effects"/key/"effect.slang"
    assert source.is_file(),key
    assert f"effect_{key}(" in source.read_text(encoding="utf8"),key
    assert "kernel" not in effect

# The same stock constraints are serialized in both adapters. An independent
# integer is eligible, but neither widgets nor pair-only axes owe native FX.
fields = {e["key"]: e["canonical_coupled"] for e in catalog}
assert {"top_left_x", "top_left_y"} <= fields["corner_pin"]
vectors = {e["key"]: e.get("fixed_vectors", ()) for e in catalog}
assert sum(kind=="xy" for vs in vectors.values() for _,kind,_,_ in vs)==36
assert sum(kind=="rgb" for vs in vectors.values() for _,kind,_,_ in vs)==34
assert not any(vectors[k] for k in ("fill","gradient_map","gradient_ramp","radial_ramp","curves"))
assert not any(kind=="rgba" for vs in vectors.values() for _,kind,_,_ in vs)
assert {"slope_r", "slope_g", "slope_b"} <= fields["cdl"]
assert {"input_black", "input_white"} <= fields["levels"]
cpp, lua = (dict((p.name,data) for p,data in outputs(catalog))[k]
            for k in ("point_registry.hpp","point_effects.lua"))
def policy(effect, key, expected):
    section = lua.split(f'plugin="reamier.{effect}", values={{\n',1)[1].split("  } },",1)[0]
    row = next(line for line in section.splitlines() if f'key="{key}"' in line)
    assert f"native_curve={str(expected).lower()}" in row
policy("posterize","levels",True)
policy("rgb_gain","red",False)
policy("corner_pin","top_left_x",True)
policy("checkerboard","dark_g",True)
policy("fill","red",False)
policy("gradient_map","low_g",False)
policy("levels","input_black",False)
policy("levels","gamma",True)
policy("gradient_wipe","map_track",False)
policy("echo","mix",False)
