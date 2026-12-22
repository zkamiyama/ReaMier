-- SPDX-License-Identifier: GPL-3.0-or-later
local prefix=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
local scaling=assert(loadfile(prefix.."effect_panel_scale.lua"))()
local calls={}
local raw={w=0,h=0}
for _,name in ipairs({"rect","gradrect","line","circle","triangle","drawstr","setfont","clienttoscreen","showmenu"}) do
  raw[name]=function(...) calls[name]={...} return 7 end
end
raw.measurestr=function() return 150,15 end
local g,refresh=scaling.new(raw)
g.setfont(1,"Arial",14)
local function near(x,y) assert(math.abs(x-y)<1e-9,("%g vs %g"):format(x,y)) end
local count=0
for row in io.lines(assert(arg[1])) do
  local W,w,h,n,d=row:match("^(%d+) (%d+) (%d+) (%d+) (%d+)$")
  W,w,h,n,d=tonumber(W),tonumber(w),tonumber(h),tonumber(n),tonumber(d)
  raw.w,raw.h=W,241
  assert(refresh() and not refresh()) -- same physical viewport never resets a gesture
  local sx=n/d
  assert(g.w==w and g.h==h and sx>=22/27 and sx<=1)
  raw.mouse_x,raw.mouse_y,raw.texth=74,93,9
  near(g.mouse_x*sx,74) near(g.mouse_y*sx,93) near(g.texth*sx,9)
  g.x,g.y=g.mouse_x,g.mouse_y
  assert(g.showmenu("Test")==7)
  near(raw.x,74) near(raw.y,93)
  g.clienttoscreen(g.mouse_x+10,g.mouse_y+18)
  near(calls.clienttoscreen[1],74+10*sx) near(calls.clienttoscreen[2],93+18*sx)
  local txt,txtH=g.measurestr("X")
  near(txt*sx,150) near(txtH*sx,15)
  assert(calls.setfont[3]==math.floor(14*sx+.5))
  g.drawstr("X",2,200,104)
  near(calls.drawstr[3],200*sx) near(calls.drawstr[4],104*sx)
  g.rect(0,0,13,9)
  local a=calls.rect
  g.rect(13,0,2,9)
  local b=calls.rect
  assert(a[1]+a[3]==b[1] and a[4]==math.ceil(9*sx))
  for x=0,math.ceil(15*sx)-1 do
    raw.mouse_x=x
    assert((x<b[1])==(g.mouse_x<13)) -- no missing/double-covered pixel at adjacent targets
  end
  g.line(5,7,11,15,1)
  near(calls.line[3]-calls.line[1],6*sx)
  near(calls.line[4]-calls.line[2],8*sx)
  g.circle(12,18,4,false)
  near(calls.circle[3],4*sx)
  g.triangle(4,8,4,10,7,10)
  near(calls.triangle[5],7*sx)
  g.gradrect(13,14,19,20,.1,.2,.3,1,.01,0,0,0,0,.02,0,0)
  local z=calls.gradrect
  near(z[5]+z[9]*(20*sx-z[1]),.17)
  near(z[6]+z[14]*(18*sx-z[2]),.28)
  raw.mouse_wheel=120
  assert(g.mouse_wheel==120)
  g.mouse_wheel=0
  assert(raw.mouse_wheel==0 and raw.w==W and raw.h==241)
  count=count+1
end
assert(count==361)
print(count.." Lean-to-Lua Effect Controls scale/geometry and physical hit-boundary cases passed")
