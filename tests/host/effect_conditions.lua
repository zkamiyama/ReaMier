local ui=dofile("tools/effect_ui.lua")
local stack=dofile("tools/video_stack.lua")
local defs={}
for _,d in ipairs(dofile("tools/point_effects.lua")) do defs[d.plugin]=d end
local old=stack.decode("RM1 E a reamier.frame_hold 1 P step 3 - 1 0 4 P mix .75 - 0 P frame 6 - 0",defs,0)
assert(not old[1].params.step and old[1].params.frame.base==6 and old[1].params.mix.base==.75)
assert(not stack.encode(old):find("P step"))
for _,test in ipairs({
  {"shadow","center_x","mode",1},{"warp","phase","shape",1},
  {"surface_projection","perspective","shape",2},{"fractal","constant_y","type",1},
  {"image_tiles","angle_deg","mode",1},{"readout","value","mode",1}
}) do
  local effect,key,selector,mode=table.unpack(test)
  local def=defs["reamier."..effect]
  local entry=stack.new(def,"x")
  assert(entry.params[key] and not ui.active(entry,key,0,stack.eval),effect)
  entry.params[selector].keys={{0,0},{1,mode}}
  assert(not ui.active(entry,key,.99,stack.eval) and ui.active(entry,key,1,stack.eval),effect)
  entry.params[selector].bridge="external"
  assert(ui.active(entry,key,0,stack.eval))
end
