-- SPDX-License-Identifier: GPL-3.0-or-later
-- Effect Controls owns the drag lifetime and the commit. This widget only
-- returns a local preview, keeping either Bézier tangent free to cross the other.
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local video=assert(loadfile(directory.."video_stack.lua"))()
local M={}
local function clamp(v) return math.min(1,math.max(0,v)) end
local function cubic(a,b,t)
  local s=1-t
  return 3*s*t*(s*a+t*b)+t*t*t
end

-- Keep the grab offset in logical pixels. A press just inside the handle
-- must not move the point and produce an Undo step on the next frame.
local grab
local function pointer(g,x,y,w,h,p,active,pressed,down)
  local mx,my=g.mouse_x-x,g.mouse_y-y
  local function distance(k)
    return (mx-w*p[k])^2+(my-h*(1-p[k+1]))^2
  end
  local a,b=distance(1),distance(3)
  local hover
  if math.min(a,b)<=81 then
    -- Choose by side at coincident handles so both can be separated.
    hover=(a<b or (a==b and mx<=w*p[1])) and 1 or 2
  end
  if not down or pressed or active~=1 and active~=2 then
    active=down and pressed and hover or nil
    grab=nil
    if active then
      local k=2*active-1
      grab={g=g,index=active,x=mx-w*p[k],y=my-h*(1-p[k+1])}
    end
    return nil,active,hover
  end
  local k=2*active-1
  local held=grab and grab.g==g and grab.index==active
  local u=clamp((mx-(held and grab.x or 0))/w)
  local v=clamp(1-(my-(held and grab.y or 0))/h)
  if math.abs(u-p[k])<1e-9 and math.abs(v-p[k+1])<1e-9 then
    return nil,active,hover
  end
  local preview={p[1],p[2],p[3],p[4]}
  preview[k],preview[k+1]=u,v
  return preview,active,hover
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
  local x1,y1=x+w*p[1],bottom-h*p[2]
  local x2,y2=x+w*p[3],bottom-h*p[4]

  for i=0,4 do
    local u,v=x+i*w/4,y+i*h/4
    g.line(u,y,u,bottom,1)
    g.line(x,v,right,v,1)
  end
  ink("line_control")
  g.a=.48
  local count=math.ceil(w/10)
  for n=0,count-1 do
    local u,v=n/count,(n+.5)/count
    g.line(x+u*w,bottom-u*h,x+v*w,bottom-v*h,1)
  end
  local at
  if progress and progress>=0 and progress<=1 then
    at=x+progress*w
    g.a=.8
    g.line(at,y,at,bottom,1)
  end
  tangent(.9)
  g.line(x,bottom,x1,y1,1)
  g.line(right,y,x2,y2,1)

  -- Sample both axes parametrically, including vertical endpoint tangents.
  -- gfx.line is one physical pixel wide even when the panel is scaled.
  curve()
  local dpi=g.uiScale and g.uiScale() or 1
  local width=math.max(1,math.floor(1.8*dpi+.5))
  local steps=math.ceil(2*math.sqrt(math.max(w,h)*dpi))
  local ax,ay=x,bottom
  for i=1,steps do
    local t=i/steps
    local bx,by=x+w*cubic(p[1],p[3],t),bottom-h*cubic(p[2],p[4],t)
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
  g.circle(x,bottom,4.5,1,1)
  g.circle(right,y,4.5,1,1)
  curve()
  g.circle(x,bottom,3.25,1,1)
  g.circle(right,y,3.25,1,1)
  if at then
    local v=bottom-h*video.ease(p,progress)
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
