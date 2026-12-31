-- SPDX-License-Identifier: GPL-3.0-or-later
-- The Easing window owns the drag lifetime and the commit. This widget only
-- returns a local preview, keeping either Bézier tangent free to cross the other.
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local video=assert(loadfile(directory.."video_stack.lua"))()
local M={}
local function clamp(v) return math.min(1,math.max(0,v)) end
local function cubic(a,b,t)
  local s=1-t
  return 3*s*t*(s*a+t*b)+t*t*t
end

-- Enlarge the value axis to keep overshooting handles inside the panel.
-- Time still runs from 0 to 1. The pointer uses the scale at mouse-down,
-- otherwise an expanding viewport would feed back into a stationary drag.
local function projection(p,y,h)
  local lo,hi=math.min(0,p[2],p[4]),math.max(1,p[2],p[4])
  local scale=h/(hi-lo)
  return y+scale*hi,scale
end
local divisions=10
local grab
local function pointer(g,x,y,w,h,p,active,pressed,down)
  local baseline,scale=projection(p,y,h)
  local mx,my=g.mouse_x-x,g.mouse_y
  local function distance(k)
    return (mx-w*p[k])^2+(my-baseline+scale*p[k+1])^2
  end
  local a,b=distance(1),distance(3)
  local hover
  if math.min(a,b)<=81 then
    hover=(a<b or (a==b and mx<=w*p[1])) and 1 or 2
  end
  if not down or pressed or active~=1 and active~=2 then
    active=down and pressed and hover or nil
    grab=active and {index=active,x=mx,y=my,p=p,scale=scale} or nil
    return nil,active,hover
  end
  if not grab or grab.index~=active then return nil,nil,hover end
  local k=2*active-1
  local u=grab.p[k]+(mx-grab.x)/w
  local v=grab.p[k+1]+(grab.y-my)/grab.scale
  local cap=g.mouse_cap or 0
  local ctrl,shift,alt=cap&4~=0,cap&8~=0,cap&16~=0
  local mirror=ctrl and shift
  if shift and not mirror then
    u,v=math.floor(u*divisions+.5)/divisions,math.floor(v*divisions+.5)/divisions
  elseif not mirror and (ctrl or alt) then
    local origin=active-1
    local ax,ay=grab.p[k]-origin,grab.p[k+1]-origin
    local dx,dy=u-origin,v-origin
    local r=ax*ax+ay*ay
    if alt and r>0 then
      local length=math.max(0,(ax*dx+ay*dy)/r)
      u,v=origin+ax*length,origin+ay*length
    elseif ctrl and dx*dx+dy*dy>0 then
      local ratio=math.sqrt(r/(dx*dx+dy*dy))
      u,v=origin+dx*ratio,origin+dy*ratio
    end
  end
  u,v=clamp(u),math.max(mirror and -15 or -16,math.min(16,v))
  local preview={table.unpack(grab.p)}
  preview[k],preview[k+1]=u,v
  if mirror then preview[4-k],preview[5-k]=1-u,1-v end
  for i=1,4 do if math.abs(preview[i]-p[i])>=1e-9 then return preview,active,hover end end
  return nil,active,hover
end

-- Library thumbnails use the same projection without allocating a full editor.
function M.thumbnail(g,x,y,w,h,p)
  local base,scale=projection(p,y,h)
  local a,b=x,base
  for i=1,16 do
    local t=i/16
    local u,v=x+w*cubic(p[1],p[3],t),base-scale*cubic(p[2],p[4],t)
    g.line(a,b,u,v,1)
    a,b=u,v
  end
end

function M.draw(g,ink,x,y,w,h,points,active,pressed,down,progress)
  if w<=20 or h<=20 then return nil,nil end
  ink("surface_input")
  g.rect(x,y,w,h)
  -- Only the graph data is color coded. Pick the ink according to the
  -- actual field color, including custom Docker themes.
  local dark=.213*(g.r or 0)^2+.715*(g.g or 0)^2+.072*(g.b or 0)^2<.21
  local function curve()
    if dark then g.set(.41,.94,.84,1) else g.set(0,.28,.23,1) end
  end
  local function tangent(alpha)
    if dark then g.set(1,.79,.39,alpha) else g.set(.45,.16,0,alpha) end
  end
  ink("line_divider")
  g.rect(x,y,w,h,0)
  x,y,w,h=x+10,y+10,w-20,h-20
  local preview,held,hover=pointer(g,x,y,w,h,points,active,pressed,down)
  local p=preview or points
  local right,bottom=x+w,y+h
  local base,scale=projection(p,y,h)
  local top=base-scale
  local x1,y1=x+w*p[1],base-scale*p[2]
  local x2,y2=x+w*p[3],base-scale*p[4]

  for i=0,divisions do
    local u,v=x+i*w/divisions,top+i*scale/divisions
    g.line(u,y,u,bottom,1)
    g.line(x,v,right,v,1)
  end
  ink("line_control")
  g.a=.48
  local count=math.ceil(w/10)
  for n=0,count-1 do
    local u,v=n/count,(n+.5)/count
    g.line(x+u*w,base-u*scale,x+v*w,base-v*scale,1)
  end
  local at
  if progress and progress>=0 and progress<=1 then
    at=x+progress*w
    g.a=.8
    g.line(at,y,at,bottom,1)
  end
  tangent(.9)
  g.line(x,base,x1,y1,1)
  g.line(right,top,x2,y2,1)

  -- Sample both axes parametrically, including vertical endpoint tangents.
  -- gfx.line is one physical pixel wide even when the panel is scaled.
  curve()
  local dpi=g.uiScale and g.uiScale() or 1
  local width=math.max(1,math.floor(1.8*dpi+.5))
  local steps=math.ceil(2*math.sqrt(math.max(w,h)*dpi))
  local ax,ay=x,base
  for i=1,steps do
    local t=i/steps
    local bx,by=x+w*cubic(p[1],p[3],t),base-scale*cubic(p[2],p[4],t)
    local dx,dy=bx-ax,by-ay
    local length=dpi*math.sqrt(dx*dx+dy*dy)
    if length>0 then
      for j=1,width do
        local s=(j-(width+1)*.5)/length
        local u,v=dy*s,-dx*s
        g.line(ax+u,ay+v,bx+u,by+v,1)
      end
    end
    ax,ay=bx,by
  end
  ink("surface_input")
  g.circle(x,base,4.5,1,1)
  g.circle(right,top,4.5,1,1)
  curve()
  g.circle(x,base,3.25,1,1)
  g.circle(right,top,3.25,1,1)
  if at then
    local v=base-scale*video.ease(p,progress)
    ink("surface_input")
    g.circle(at,v,5,1,1)
    ink("text_primary")
    g.circle(at,v,3.5,1,1)
  end
  local function handle(u,v,index)
    local radius=(held or hover)==index and 6 or 4.75
    ink("surface_input")
    g.circle(u,v,radius+1.5,1,1)
    tangent(1)
    g.circle(u,v,radius,1,1)
    if held~=index then
      ink("surface_input")
      g.circle(u,v,radius-2,1,1)
    end
  end
  handle(x1,y1,1)
  handle(x2,y2,2)
  return preview,held
end
return M
