-- SPDX-License-Identifier: GPL-3.0-or-later
local v=dofile("tools/video_stack.lua")
local def={plugin="reamier.opacity",values={{key="value",initial=1}}}
local defs={[def.plugin]=def}
local raw="RM1 E a reamier.opacity 1 P value 0 - 3 1 0 3 1 5 0"
local eased=raw.." Z value 1 0.25 0 0.75 0"
local bounce=raw.." Z value 1 0.25 -0.5 0.75 1.5"
assert(v.encode(v.decode(bounce,defs))==bounce)
local stack=v.decode(eased,defs)
local c=stack[1].params.value
assert(math.abs(v.eval(c,2)-.125)<1e-7 and v.eval(c,2,true)==0)
assert(v.eval(c,1)==0 and v.eval(c,3)==1 and v.eval(c,4)==.5)
assert(v.encode(stack)==eased and v.encode(v.decode(raw,defs))==raw)
for _,bad in ipairs({" Z value 2 0 0 1 1"," Z value 5 0 0 1 1"," Z value 1 -1 0 1 1",
  " Z value 1 0 0 0 17"," Z unknown 1 0 0 1 1"," Z value 1 0 0 1 1 Z value 1 0 0 1 1"}) do
  assert(not pcall(v.decode,raw..bad,defs))
end
assert(not pcall(v.decode,eased:gsub(" %- "," GUID "),defs))
local motion=assert(loadfile("tools/motion_layer.lua"))("module")
local seq=0
local function id() seq=seq+1 return tostring(seq) end
for _,d in ipairs(dofile("tools/point_effects.lua")) do defs[d.plugin]=d end
for _,kind in ipairs({"rectangle","ellipse","polygon","stroke","text"}) do
  local m={text="日本語",font="Yu Gothic",w=1,h=1,mask="80"}
  local data=motion.make(kind,id,m)
  local e=v.decode(data,defs)[1]
  assert(e and e.enabled and v.encode({e})==data)
  if kind=="text" then assert(e.caption.text==m.text and e.caption.font==m.font)
  elseif kind=="rectangle" then assert(#e.path==4)
  elseif kind=="ellipse" then assert(e.def.plugin=="reamier.ellipse")
  else assert(e.def.plugin=="reamier.shape_"..(kind=="stroke" and "stroke" or "fill")) end
end
assert(not pcall(motion.make,"text",id))
assert(not pcall(motion.make,"other",id))
print("Motion layers and cubic keyframe round trips passed")
