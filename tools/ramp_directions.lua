-- SPDX-License-Identifier: GPL-3.0-or-later
local M={}
M.buttons={
  {name="Up",opposite="Down",dx=0,dy=-1,angle=-90},
  {name="Up right",opposite="Down left",dx=1,dy=-1},
  {name="Right",opposite="Left",dx=1,dy=0,angle=0},
  {name="Down right",opposite="Up left",dx=1,dy=1},
}
function M.canvas(text)
  if type(text)~="string" or #text>32 then return end
  local w,h=text:match("^([1-9]%d*) ([1-9]%d*)$")
  w,h=tonumber(w),tonumber(h)
  if not w or not h or w>8192 or h>8192 or w*h>8192*4608 then return end
  return w,h
end
function M.reverse(angle)
  return angle%360-180
end
function M.same(a,b)
  -- Half the authored Angle step (0.001°), compared around the circle.
  return math.abs((a-b+180)%360-180)<.0005
end
function M.choice(preset,current,w,h)
  local forward=preset.angle
  if not forward then
    if not w or not h or w<=0 or h<=0 then return end
    forward=math.deg(math.atan(preset.dy*h,preset.dx*w))
  end
  local opposite=M.reverse(forward)
  local isForward=M.same(current,forward)
  local isOpposite=M.same(current,opposite)
  return isForward and opposite or forward,isForward or isOpposite,
    isForward and preset.opposite or preset.name,
    isForward and preset.name or preset.opposite
end
function M.draw(gfx,x,y,dx,dy,enabled,selected)
  local v=not enabled and .36 or selected and 1 or .82
  gfx.set(selected and .58 or v,selected and .77 or v,v,1)
  local m=dx~=0 and dy~=0 and .70710678118655 or 1
  local dx,dy=dx*m,dy*m
  local ax,ay=x+dx*6,y+dy*6
  gfx.line(x-dx*5,y-dy*5,ax,ay,1)
  gfx.line(ax,ay,ax-dx*4-dy*3,ay-dy*4+dx*3,1)
  gfx.line(ax,ay,ax-dx*4+dy*3,ay-dy*4-dx*3,1)
end
return M
