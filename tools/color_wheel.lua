-- SPDX-License-Identifier: GPL-3.0-or-later
local M={}
local root=math.sqrt(3)
function M.position(r,g,b)
  local mean=(r+g+b)/3
  return r-mean,(b-g)/root,mean
end
function M.rgb(x,y,mean)
  return mean+x,mean-x/2-y*root/2,mean-x/2+y*root/2
end
function M.angle(old,x,y)
  local a=math.deg(math.atan(y,x))
  return a+360*math.floor((old-a)/360+.5)
end
local function marker(g,x,y)
  g.set(0,0,0,1)
  g.circle(x,y,4,true)
  g.set(1,1,1,1)
  g.circle(x,y,3,false)
end
function M.draw(g,x,y,radius,red,green,blue,click,commit,ink)
  local u,v,mean=M.position(red,green,blue)
  local circle=math.pi*2
  for k=0,71 do
    local a,b=circle*k/72,circle*(k+1)/72
    local dx,dy=math.cos(a),math.sin(a)
    local r,bg,bb=M.rgb(dx*.5,dy*.5,.5)
    g.set(r,bg,bb,1)
    g.triangle(x,y,x+dx*radius,y+dy*radius,x+math.cos(b)*radius,y+math.sin(b)*radius)
  end
  if ink then ink("surface_input") g.a=.86 else g.set(.13,.15,.18,.86) end
  g.circle(x,y,radius-5,true)
  if ink then ink("line_control") else g.set(.45,.47,.5,1) end
  g.line(x-3,y,x+3,y)
  g.line(x,y-3,x,y+3)
  local scale=radius/math.max(1,math.sqrt(u*u+v*v))
  marker(g,x+scale*u,y+scale*v)
  local dx,dy=(g.mouse_x-x)/radius,(g.mouse_y-y)/radius
  if click and dx*dx+dy*dy<=1 then commit(M.rgb(dx,dy,mean)) end
end
function M.dial(g,x,y,value,click,commit,ink)
  local a=math.rad(value)
  if ink then ink("accent_action") else g.set(.7,.85,1,1) end
  g.circle(x,y,10,false)
  g.line(x,y,x+9*math.cos(a),y+9*math.sin(a))
  local dx,dy=g.mouse_x-x,g.mouse_y-y
  if click and dx*dx+dy*dy<=100 and dx*dx+dy*dy>=1 then commit(M.angle(value,dx,dy)) end
end
return M
