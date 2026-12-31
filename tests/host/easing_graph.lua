-- SPDX-License-Identifier: GPL-3.0-or-later
local prefix=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
local graph=assert(loadfile(prefix.."easing_graph.lua"))()
local scale=assert(loadfile(prefix.."effect_panel_scale.lua"))()
local theme=assert(loadfile(prefix.."ui_theme_tokens.lua"))()
local function near(x,y) return math.abs(x-y)<.0001 end
local function run(w,h,dpi,palette)
  local x,y=7,30
  local raw={w=(w+20)*dpi,h=(h+48)*dpi,ext_retina=dpi}
  local handles,roles,draws,curve,grid
  function raw.set(r,g,b,a)
    raw.r,raw.g,raw.b,raw.a=r,g,b,a
  end
  local function ink(role)
    roles[role]=true
    local color=assert(palette[role],role)
    raw.set((color>>16)/255,((color>>8)&255)/255,(color&255)/255,1)
  end
  local function inside(u,v)
    draws=draws+1
    -- effect_panel_scale maps a logical rectangle to half-open physical
    -- bounds with ceil, including when its right edge is a half pixel.
    assert(u>=x*dpi and v>=y*dpi and u<=math.ceil((x+w)*dpi) and v<=math.ceil((y+h)*dpi))
  end
  function raw.rect(u,v,width,height)
    inside(u,v) inside(u+width,v+height)
  end
  function raw.line(u,v,a,b)
    inside(u,v) inside(a,b)
    if near(u,a) and near(u/dpi,x+10+.1*(w-20)) and near((b-v)/dpi,h-20) then grid=true end
    if math.abs(raw.b-raw.r)>.1 and raw.g>raw.r then curve=raw.g end
  end
  function raw.circle(u,v,r)
    inside(u-r,v-r) inside(u+r,v+r)
    handles[#handles+1]={u/dpi,v/dpi}
  end
  local g,refresh=scale.new(raw,nil,false)
  refresh()
  local function test(points,active,press,down,a,b,progress)
    raw.mouse_x,raw.mouse_y=a*dpi,b*dpi
    handles,roles,draws,curve,grid={},{},0
    local update,drag=graph.draw(g,ink,x,y,w,h,points,active,press,down,progress)
    assert(roles.surface_input and roles.line_divider and roles.line_control)
    assert(curve and ((curve>.5)==(palette==theme.palette.dark)))
    assert(draws<1800,"unbounded redraw")
    return update,drag
  end
  local function loc(u,v) return x+10+u*(w-20),y+10+(1-v)*(h-20) end
  local function seen(u,v)
    local a,b=loc(u,v)
    for _,pt in ipairs(handles) do
      if near(pt[1],a) and near(pt[2],b) then return true end
    end
    return false
  end
  local p={.25,.75,.64,.15}
  local q,i=test(p,nil,true,true,x-1,y+10)
  assert(not q and not i and seen(.25,.75) and seen(.64,.15))
  local a,b=loc(.25,.75)
  q,i=test(p,nil,true,true,a+4,b)
  assert(not q and i==1)
  q,i=test(p,i,false,true,a+4,b)
  assert(not q and i==1,"an off-center grip must not change the curve")
  q,i=test(p,i,false,true,x+w+30,y-80)
  assert(i==1 and q~=p and q[1]==1 and q[2]>1 and q[3]==p[3] and q[4]==p[4])
  assert(p[1]==.25 and p[2]==.75 and seen(1,1))
  q,i=test(q,i,false,false,a,b)
  assert(not q and not i)
  q,i=test(p,nil,true,true,loc(.64,.15))
  assert(not q and i==2)
  q,i=test(p,i,false,true,loc(.02,.83))
  assert(i==2 and near(q[3],.02) and near(q[4],.83) and p[3]==.64)
  -- Freeze the grab projection as the graph expands for overshoot.
  q,i=test(p,nil,true,true,loc(.25,.75))
  q,i=test(p,i,false,true,loc(.7,-.25))
  assert(near(q[2],-.25))
  local stable=test(q,i,false,true,loc(.7,-.25))
  assert(not stable,"rescaling the graph must not cause drag drift")
  test({.1,-16,.4,16},nil,false,false,x,y,.4)
  raw.mouse_cap=4
  q,i=test(p,nil,true,true,loc(.25,.75))
  q,i=test(p,i,false,true,loc(.75,.4))
  assert(near(q[1]^2+q[2]^2,p[1]^2+p[2]^2),"Ctrl locks handle length")
  raw.mouse_cap=16
  q,i=test(p,nil,true,true,loc(.25,.75))
  q,i=test(p,i,false,true,loc(.75,.4))
  assert(near(q[1]*p[2],q[2]*p[1]),"Alt locks handle angle")
  raw.mouse_cap=8
  q,i=test(p,nil,true,true,loc(.25,.75))
  q,i=test(p,i,false,true,loc(.68,.23))
  assert(near(q[1],.7) and near(q[2],.2) and grid,"Shift snaps to visible grid cells")
  raw.mouse_cap=12
  q,i=test(p,i,false,true,loc(.67,1.3))
  assert(near(q[1]+q[3],1) and near(q[2]+q[4],1))
  raw.mouse_cap=0
  -- Either handle remains accessible if the two points coincide.
  a,b=loc(.5,.5)
  p={.5,.5,.5,.5}
  for _,sign in ipairs({-1,1}) do
    q,i=test(p,nil,true,true,a+sign,b)
    assert(not q and i==(sign<0 and 1 or 2))
  end
  -- x(t)=t^3, y(t)=1-(1-t)^3. At x=1/8 the dot must be at 7/8.
  test({0,1,0,1},nil,false,false,x,y,.125)
  assert(seen(.125,.875),"the cursor denotes time, not the cubic parameter")
end
for _,palette in ipairs({theme.palette.dark,theme.palette.light}) do
  run(185,76,1,palette)
  run(280,145,1.5,palette)
  run(500,240,4,palette)
end
print("Easing graph handles, cubic time marker, themes and HiDPI passed")
