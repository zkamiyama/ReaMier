local appearance=assert(loadfile("../tools/ui_theme_tokens.lua"))()
assert(appearance.section=="ReaMier.Appearance" and appearance.key=="theme")
local count=0
for row in io.lines(assert(arg[1])) do
  local raw,expected,desired,write=row:match("^([^\t]*)\t([^\t]+)\t([^\t]+)\t([^\t]+)$")
  assert(appearance.wire(appearance.parse(raw))==expected)
  assert(appearance.shouldWrite(raw,appearance.parse(desired))==(write=="1"))
  local host={GetExtState=function(section,key)
    assert(section=="ReaMier.Appearance")
    if key=="sessionPalette" then return "" end
    assert(key=="theme")
    return raw
  end}
  assert(appearance.read(host)==(appearance.palette[appearance.parse(raw)] or appearance.palette.dark))
  count=count+1
end
assert(count==36)
assert(appearance.read({})==appearance.palette.dark)

-- The host publishes the current RGB snapshot only in nonpersistent ExtState.
-- Each panel gets the same values, including on platforms using BGR internally.
local pref,session="", "1:102030405060708090a0b0c0"..string.rep("000000",12)
local host={GetExtState=function(section,key)
  assert(section==appearance.section)
  return key=="theme" and pref or session
end}
local p=appearance.read(host)
assert(p.surface_app==0x102030 and p.surface_panel==0x405060 and p.surface_raised==0x708090)
assert(p.surface_input==0xa0b0c0 and p.status_success==0 and appearance.read(host)==p)
pref="1:dark" assert(appearance.read(host)==appearance.palette.dark)
pref="1:light" assert(appearance.read(host)==appearance.palette.light)
pref="1:follow"
session="1:"..string.rep("d0e0f0",16)
assert(appearance.read(host).text_secondary==0xd0e0f0 and p.surface_app==0x102030)
for _,invalid in ipairs({"",session:sub(1,-2),session.."1","2:"..session:sub(3),"1:"..string.rep("xyz",32)}) do
  session=invalid
  assert(appearance.read(host)==appearance.palette.dark)
end
print("Appearance: 36 Lean/profile cases plus live session colors, overrides and missing snapshots")

-- Native faces can switch text polarity without changing the background.
session="2:3c3c3c3c3c3c757575"..string.rep("101010",13)..
    "ffffff000000cccccc"..string.rep("a0a0a0",6).."000000000005"
local live=appearance.read(host)
assert(live.surface_panel==0x3c3c3c and live.surface_raised==0x757575)
assert(live.raised.text_primary==0xffffff and live.selected.text_primary==0 and live.hover.line_control==0xcccccc)
assert(live.tint_header==0 and live.tint_body==5 and live==appearance.read(host))
session=session:sub(1,-2).."6" -- an invalid tint cannot escape the modelled bound
assert(appearance.read(host)==appearance.palette.dark)
