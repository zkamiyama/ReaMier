-- SPDX-License-Identifier: GPL-3.0-or-later
local panel=dofile("tools/easing_panel.lua")
local fx={id="a",def={name="Move",values={{key="x",label="X"},{key="y",label="Y"},{key="v",hold=true}}}}
local x={bridge="-",keys={{0,10},{1,15},{2,8}}}
fx.params={x=x,y={bridge="-",keys={}},v={bridge="-",keys={{0,1},{1,2}}}}
local input,draws,library={},0,""
local g={w=320,h=400,mouse_x=0,mouse_y=0,set=function() end,line=function() end,
  circle=function() end,rect=function() end,
  showmenu=function(menu)
    local n=0
    for option in menu:gmatch("[^|]+") do
      n=n+1
      if option:find(input.menu,1,true) then return n end
    end
    error(menu)
  end}
local host={

  ShowMessageBox=function() input.error=true end,
  GetExtState=function() return library end,
  SetExtState=function(section,key,data,persist)
    assert(section=="ReaMier.Easing" and persist)
    library=data
  end
}
local form={
  text=function(_,_,apply) apply(input.values) end,
  numbers=function(_,_,_,apply)
    local values={}
    for word in input.values:gmatch("[^,]+") do values[#values+1]=tonumber(word) end
    input.error=apply(values)
  end
}
local ctx={gfx=g,host=host,form=form,ink=function() end,row=function(_,_,_,name) return name==input.pressed end,
  stack={fx},target="t",epoch=1,raw="a",pos=.5,revision=0,
  commit=function(fn) draws=draws+1 fn() return true end}
local function update(key,values)
  input.pressed,input.values=key,values
  panel.draw(ctx)
end
local function check(n,a,b,c,d)
  local p=x.keys[n].ease
  for i,v in ipairs({a,b,c,d}) do assert(math.abs(p[i]-v)<1e-8) end
end
update()
update("Ease In")
assert(not x.keys[1].ease and draws==0)
update("Apply")
check(1,.42,0,1,1)
update("Read")
ctx.pos=1.5
update("Out")
update("Apply")
check(2,.42,0,.75,.75)
update("Reverse")
update("In")
update("Apply")
check(2,.42,0,.58,1)
update("Both")
update("Linear")
update("All")
update("Apply")
assert(draws==4 and not x.keys[1].ease and not x.keys[2].ease)
update("Apply")
assert(draws==4)
update("All")
ctx.pos=.5
update("0.25, 0.25, 0.75, 0.75",".23,-.2,.8,1.45")
update("Save","Motion")
update("Apply")
assert(draws==5)
check(1,.23,-.2,.8,1.45)
update("0.23, -0.2, 0.8, 1.45","-.3,0,.5,1.21")
assert(input.error)
update("Apply")
assert(draws==5)
panel=dofile("tools/easing_panel.lua")
ctx.pos=1.5
input.menu="Motion"
update("Library")
update("Apply")
check(2,.23,-.2,.8,1.45)
assert(draws==6)
update("Auto")
update("Ease In")
local e=x.keys[2].ease
check(2,.42,0,1,1)
local function press()
  local u,b,w,h=panel.bounds(g.w,g.h)
  g.mouse_x,g.mouse_y=u+10+(w-20)*e[1],b+10+(h-20)*(1-e[2])
  ctx.click,ctx.down=true,true
  update()
  g.mouse_x,g.mouse_y=g.mouse_x+14,g.mouse_y-18
  ctx.click=false
  update()
  assert(x.keys[2].ease==e and draws==7)
end
press()
ctx.raw="external"
ctx.down=false
update()
assert(draws==7 and x.keys[2].ease==e)
press()
ctx.down=false
update()
assert(draws==8 and x.keys[2].ease[1]>e[1])
ctx.recording=true
update("Linear")
update("Apply")
assert(draws==8 and x.keys[2].ease)
print("Easing draft, Read, Reverse, directions, presets, Auto, recording and stale edits passed")
