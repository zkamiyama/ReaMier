-- SPDX-License-Identifier: GPL-3.0-or-later
local panel=dofile("tools/easing_panel.lua")
local v=dofile("tools/video_stack.lua")
local fx={id="a",def={name="Move",values={{key="x",label="X"},{key="y",label="Y"},{key="v",hold=true}}}}
local x={bridge="-",keys={{0,10},{1,15},{2,8}}}
local y={bridge="-",keys={}}
fx.params={x=x,y=y,v={bridge="-",keys={{0,1},{1,2}}}}
local input,draws={},0
local g={w=320,h=400,mouse_x=0,mouse_y=0,set=function() end,line=function() end,
  circle=function() end,rect=function() end}
local flags={}
local ctx={gfx=g,ink=function() end,row=function(_,_,_,name) return name==input.pressed end,
  stack={fx},target="t",epoch=1,raw="a",pos=.5,revision=0,
  commit=function(fn) draws=draws+1 fn() end}
local function update(key)
  input.pressed=key
  panel.draw(ctx)
end
update()
assert(not x.keys[1].ease and draws==0)
update("Out")
assert(v.eval(x,.5)>12.5 and draws==1)
update("Linear")
assert(not x.keys[1].ease and draws==2)
update("In")
assert(v.eval(x,.5)<12.5 and draws==3)
local e=x.keys[1].ease
-- Grabbing a handle can only change the model on release, never mid-drag.
local function press()
  local u,b,w,h=panel.bounds(g.w,g.h)
  g.mouse_x,g.mouse_y=u+10+(w-20)*e[1],b+10+(h-20)*(1-e[2])
  ctx.click,ctx.down=true,true
  update()
  g.mouse_x,g.mouse_y=g.mouse_x+14,g.mouse_y-18
  ctx.click=false
  update()
  assert(x.keys[1].ease==e and draws==3)
end
press()
ctx.raw="external"
ctx.down=false
update()
assert(draws==3 and x.keys[1].ease==e)
press()
ctx.down=false
update()
assert(draws==4 and x.keys[1].ease[1]>e[1])
ctx.recording=true
update("Linear")
assert(draws==4 and x.keys[1].ease)
ctx.recording=false
ctx.pos=1.5
update("In Out")
assert(x.keys[2].ease and draws==5)
print("Easing segment choice, drag, cancellation, history and recording guard passed")
