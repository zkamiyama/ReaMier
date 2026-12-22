reaper={}
local controls=assert(loadfile("../tools/effect_controls.lua"))("test")
local count=0
for line in io.lines(assert(arg[1])) do
  local header,base,color,expected=line:match("^(%d+) (%d+) (%d+) (%d+)$")
  assert(controls.tintChannel(header=="1",tonumber(base),tonumber(color))==tonumber(expected))
  count=count+1
end
assert(count==70)
print("Effect Controls: 70 Lean/Lua cases for bounded visual-only label tint")
