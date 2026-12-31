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
