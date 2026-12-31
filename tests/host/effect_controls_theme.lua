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
local style=assert(loadfile("../tools/ui_theme_tokens.lua"))().palette.dark
local inks={}
gfx={mouse_x=-1,mouse_y=-1,set=function(r,g,b)
  inks[#inks+1]=math.floor(255*r+.5)*65536+math.floor(255*g+.5)*256+math.floor(255*b+.5)
end,rect=function() end,circle=function() end,line=function() end}
controls.graph("Curves",0,0,128,function(n) return ({.2,.5,.8})[n+1] end,nil,false)
assert(inks[1]==style.surface_input and inks[2]==style.line_divider and inks[#inks]==style.accent_action,
       "Curve editing chrome must use the active palette")

-- The container of each widget is chrome. User RGB values and the actual
-- contents of a color ramp must bypass the chrome color conversion.
local function nop() end
local roles={}
local function paired(role) roles[#roles+1]=role end
local g={mouse_x=-1,mouse_y=-1,circle=nop,rect=nop,triangle=nop,line=nop,set=nop}
local wheels=assert(loadfile("../tools/color_wheel.lua"))()
wheels.draw(g,12,12,10,.5,.5,.5,false,nop,paired)
wheels.dial(g,12,12,45,false,nop,paired)
assert(table.concat(roles,",")=="surface_input,line_control,accent_action")
roles={}
local grid=assert(loadfile("../tools/grid_editor.lua"))()
grid.draw(g,{w=1,h=1,channels=2,0,0},0,0,20,20,false,nop,paired)
assert(table.concat(roles,",")=="surface_input,accent_action")
local sampled
g.set=function(r,g,b) sampled={r,g,b} end
grid.draw(g,{w=1,h=1,channels=3,.2,.7,.45},0,0,20,20,false,nop,paired)
assert(sampled[1]==.2 and sampled[2]==.7 and sampled[3]==.45 and #roles==2)
roles={}
local ramp=assert(loadfile("../tools/ramp_editor.lua"))()
ramp.paint(g,0,0,20,10,0,30,"112233",{points={}},0,nil,nil,paired)
assert(roles[1]=="surface_input" and sampled[1]==0x11/255 and sampled[3]==0x33/255)
roles={}
local tone=assert(loadfile("../tools/tone_curve.lua"))()
tone.draw(g,{x=6,y=6,size=50},{{id="a",x=0,y=0},{id="b",x=1000000,y=1}},1,"b",0,62,paired)
assert(roles[1]=="surface_input" and roles[2]=="line_divider")
