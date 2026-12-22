local appearance=assert(loadfile("../tools/ui_theme_tokens.lua"))()
assert(appearance.section=="ReaMier.Appearance" and appearance.key=="theme")
local count=0
for row in io.lines(assert(arg[1])) do
  local raw,expected,desired,write=row:match("^([^\t]*)\t([^\t]+)\t([^\t]+)\t([^\t]+)$")
  assert(appearance.wire(appearance.parse(raw))==expected)
  assert(appearance.shouldWrite(raw,appearance.parse(desired))==(write=="1"))
  local host={GetExtState=function(section,key)
    assert(section=="ReaMier.Appearance" and key=="theme")
    return raw
  end}
  assert(appearance.read(host)==appearance.palette[appearance.parse(raw)])
  count=count+1
end
assert(count==22)
assert(appearance.read({})==appearance.palette.dark)
print("Appearance: 22 Lean/profile cases in Lua, using only GetExtState")
