-- SPDX-License-Identifier: GPL-3.0-or-later
local prefix=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
reaper={}
local editor=assert(loadfile(prefix.."effect_controls.lua"))("test")
local points=editor.curvePoints(.15,.50,.85)
local n=0
for row in io.lines(assert(arg[1])) do
  local x,w,y,h=row:match("^(%d+) (%d+) (%d+) (%d+)$")
  assert(x,row)
  local actual=editor.toneValue(points,x/w)
  assert(math.abs(actual-y/h)<1e-9, "Curves oracle mismatch at "..x.."/"..w)
  n=n+1
end
assert(n==68)
print(n.." Lean-to-Lua tone curve comparisons, no differences")
