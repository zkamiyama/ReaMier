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
for _,rule in ipairs({
  {"shadow","mode",{{"center_x",1},{"center_y",1},{"angle_deg",0}}},
  {"warp","shape",{{"phase",1}}},
  {"surface_projection","shape",{{"perspective",2,3}}},
  {"fractal","type",{{"constant_x",1},{"constant_y",1}}},
  {"image_tiles","mode",{{"progress",1,2},{"seed",1,2},{"angle_deg",1}}},
  {"readout","mode",{{"value",1}}},
  {"audio_display","mode",{{"width_px",0}}}
}) do
  local def=defs["reamier."..rule[1]]
  local entry=stack.new(def,"x")
  local selector=rule[2]
  local high
  for _,v in ipairs(def.values) do if v.key==selector then high=v.high end end
  for mode=0,high do
    entry.params[selector].base=mode
    for _,control in ipairs(rule[3]) do
      local key=control[1]
      assert(entry.params[key] and ui.active(entry,key,0,stack.eval)==(mode==control[2] or mode==control[3]),rule[1].."."..key)
    end
  end
end
