-- SPDX-License-Identifier: GPL-3.0-or-later
local scale=assert(loadfile("tools/effect_panel_scale.lua"))()
local count=0
for row in io.lines(assert(arg[1])) do
  local d,n,_,expected=row:match("^uiScale (%d+) (%d+) (%d+) (%d+)$")
  if d then
    assert(scale.percent(tonumber(d)/100,"1:"..n)==tonumber(expected),row)
    count=count+1
  end
end
assert(count==117)
for _,bad in ipairs({"","100","1:125%","1:125.0","1:0125","1:+125","2:125","1:125\n","1:10000000000"}) do
  assert(scale.percent(1.5,bad)==150)
end
local pref="1:125"
local host={GetExtState=function(s,k) assert(s=="ReaMier.Appearance" and k=="uiScale") return pref end}
local raw={w=720,h=450,mouse_x=225,mouse_y=90}
local w,h=scale.prepare(raw,host,800,400)
assert(raw.ext_retina==1 and w==1000 and h==500)
local sizes,active,blit,box={}
raw.setfont=function(slot,name,size) active=slot if name then sizes[slot]=size end end
raw.blit=function(...) blit={...} end
raw.rect=function(...) box={...} end
local g,refresh=scale.new(raw,host,false)
g.setfont(1,"Arial",14)
g.setfont(2,"Arial",10)
g.setfont(1)
raw.ext_retina=1.2
assert(refresh() and not refresh() and g.w==480 and g.h==300 and g.mouse_x==150 and g.mouse_y==60)
assert(active==1 and sizes[1]==21 and sizes[2]==15)
g.blit(0,1,0,0,0,1920,1080,4,12,92,52)
assert(table.concat(blit,",",1,7)=="0,1,0,0,0,1920,1080")
assert(blit[8]==6 and blit[9]==18 and blit[10]==138 and blit[11]==78)
pref="1:150"
assert(refresh() and g.uiScale()==1.8 and sizes[1]==25 and sizes[2]==18 and active==1)
raw.ext_retina=2
assert(refresh() and g.w==240 and g.h==150 and g.mouse_x==75)
g.rect(75,30,1,2,1)
assert(box[1]==225 and box[2]==90 and box[3]==3)
local slim,fit=scale.new(raw,host,true)
fit()
assert(slim.w==270 and slim.h==168 and math.abs(slim.mouse_x-84.375)<1e-8)
raw.ext_retina=0
assert(refresh() and g.w==480)
print(count.." shared UI scale cases, device changes, fonts, blits and slim dock passed")
