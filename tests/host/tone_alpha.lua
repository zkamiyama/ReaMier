-- SPDX-License-Identifier: GPL-3.0-or-later
local tools=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
local curve=assert(loadfile(tools.."tone_curve.lua"))()
local store=assert(loadfile(tools.."video_stack.lua"))()
local n=0
local function id() n=n+1 return "synthetic"..n end
local key="reamier.curves"
local defs={[key]={plugin=key,values={}}}
local e=store.new(defs[key],"curves")
e.tones=curve.neutral(id)
local before=store.encode({e})
assert(#store.decode(before,defs)[1].tones==4)
e.tones[5]=curve.identity(id)
e.tones[5][1].y,e.tones[5][2].y=.2,.8
local encoded=store.encode({e})
local restored=store.decode(encoded,defs)[1].tones
assert(#restored==5 and #restored[1]==2 and #restored[5]==2 and store.encode(store.decode(encoded,defs))==encoded)
assert(not pcall(store.decode,encoded:gsub(" C 4 [^ ]+ 1000000 [^ ]+",""),defs))
local compared=0
for line in io.lines(arg[1]) do
  local x,dx,y,dy=line:match("^(%d+) (%d+) (%d+) (%d+)$")
  assert(x and math.abs(curve.value(restored[5],x/dx)-y/dy)<1e-9, line)
  for c=1,4 do assert(math.abs(curve.value(restored[c],x/dx)-x/dx)<1e-9) end
  compared=compared+1
end
assert(compared==65)
print(compared.." Lean-to-Lua Alpha Curves samples; old RGB data and new Alpha round-trips passed")
