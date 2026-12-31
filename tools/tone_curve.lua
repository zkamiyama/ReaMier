-- SPDX-License-Identifier: GPL-3.0-or-later
-- Curves canvas. Point IDs remain stable while a drag is only a local preview.
local M={}
local scale=1000000
local function clamp(v,a,b) return math.max(a,math.min(v,b)) end
local function tangent(a,b)
  if a*b<=0 then return 0 end
  local h,k=math.min(math.abs(a),math.abs(b)),math.max(math.abs(a),math.abs(b))
  return (a<0 and -1 or 1)*math.min(2*h/(1+h/k),1.5*h)
end
local function cubic(a,b,l,r,t)
  local f=1-t
  return a+(b-a)*(t*t*(3-2*t))+t*f*(f*l-t*r)
end
M.tangent,M.cubic=tangent,cubic
function M.prepare(knots)
  local slopes={}
  for i=1,#knots-1 do
    slopes[i]=(knots[i+1].y-knots[i].y)/(knots[i+1].x-knots[i].x)
  end
  local t={slopes[1]}
  for i=2,#knots-1 do t[i]=tangent(slopes[i-1],slopes[i]) end
  t[#knots]=slopes[#knots-1]
  return t
end
function M.value(knots,x,prepared)
  x=clamp(x,0,1)*scale
  local lo,hi=1,#knots
  while hi-lo>1 do
    local mid=(lo+hi)//2
    if knots[mid].x<=x then lo=mid else hi=mid end
  end
  local a,b=knots[lo],knots[hi]
  local dx=b.x-a.x
  local t=prepared or M.prepare(knots)
  return cubic(a.y,b.y,t[lo]*dx,t[hi]*dx,(x-a.x)/dx)
end
function M.identity(id)
  return {{id=id(""),x=0,y=0},{id=id(""),x=scale,y=1}}
end
function M.neutral(id)
  return {M.identity(id),M.identity(id),M.identity(id),M.identity(id)}
end
function M.box(width,y)
  local size=math.min(width-42,360)
  if size<100 then return end
  return {x=math.floor((width-size)/2),y=y,size=size}
end
function M.visible(box,top,bottom,x,y)
  return x>=box.x and x<=box.x+box.size and y>=math.max(top,box.y) and
         y<=math.min(bottom-1,box.y+box.size)
end
local function pixel(box,k)
  return box.x+box.size*k.x/scale,box.y+box.size*(1-k.y)
end
local function copy(a)
  local b={}
  for i,k in ipairs(a) do b[i]={id=k.id,x=k.x,y=k.y} end
  return b
end
function M.index(knots,id)
  for i,k in ipairs(knots) do if k.id==id then return i end end
end
function M.remove(knots,id)
  local i=M.index(knots,id)
  if not i or i==1 or i==#knots then return end
  local updated=copy(knots)
  table.remove(updated,i)
  return updated
end
function M.reset(knots)
  if #knots==2 and knots[1].y==0 and knots[2].y==1 then return end
  return {{id=knots[1].id,x=0,y=0},{id=knots[#knots].id,x=scale,y=1}}
end
local function tick(box,x) return math.floor((x-box.x)*scale/box.size+.5) end
local function output(box,y) return clamp(1-(y-box.y)/box.size,0,1) end
local function place(a,n,box,x,y)
  if n>1 and n<#a then a[n].x=clamp(tick(box,x),a[n-1].x+1,a[n+1].x-1) end
  a[n].y=output(box,y)
end
function M.press(knots,box,top,bottom,x,y,id)
  if not M.visible(box,top,bottom,x,y) then return end
  local i,nearest
  for n,k in ipairs(knots) do
    local px,py=pixel(box,k)
    if py>=top and py<bottom then
      local distance=(x-px)^2+(y-py)^2
      if distance<=49 and (not nearest or distance<nearest) then i,nearest=n,distance end
    end
  end
  local preview=copy(knots)
  if not i then
    local at=tick(box,x)
    if at<=0 or at>=scale or #knots>=64 then return end
    i=2
    while knots[i].x<at do i=i+1 end
    if at==knots[i].x then return end
    table.insert(preview,i,{id=id(""),x=at,y=output(box,y)})
    return {knots=preview,index=i,changed=true,added=true,x=x,y=y}
  end
  local px,py=pixel(box,knots[i])
  return {knots=preview,index=i,changed=false,x=x,y=y,baseX=knots[i].x,baseY=knots[i].y,grabX=x-px,grabY=y-py}
end
function M.move(drag,box,x,y)
  if not drag.added and not drag.moved and (x-drag.x)^2+(y-drag.y)^2<9 then return end
  drag.moved=true
  local n=drag.index
  place(drag.knots,n,box,x-(drag.grabX or 0),y-(drag.grabY or 0))
  drag.changed=drag.added or drag.knots[n].x~=drag.baseX or drag.knots[n].y~=drag.baseY
end
local palette={{.73,.87,1},{1,.46,.47},{.53,.84,.57},{.49,.68,1},{.88,.9,.92}}
function M.draw(g,box,knots,channel,selected,top,bottom,ink)
  local x,y,s=box.x,box.y,box.size
  if y>=bottom or y+s<top then return end
  local y0,y1=math.max(top,y),math.min(bottom-1,y+s)
  local function line(ax,ay,bx,by)
    if ay>by then ax,ay,bx,by=bx,by,ax,ay end
    if by<y0 or ay>y1 then return end
    if ay<y0 then ax=ax+(bx-ax)*(y0-ay)/(by-ay) ay=y0 end
    if by>y1 then bx=ax+(bx-ax)*(y1-ay)/(by-ay) by=y1 end
    g.line(ax,ay,bx,by,1)
  end
  if ink then ink("surface_input") else g.set(.078,.09,.11,1) end
  g.rect(x,y0,s+1,y1-y0+1)
  if ink then ink("line_divider") else g.set(.22,.25,.30,1) end
  for i=0,4 do
    local d=i*s/4
    line(x+d,y,x+d,y+s)
    line(x,y+d,x+s,y+d)
  end
  if ink then ink("line_control") g.a=.5 else g.set(.29,.34,.40,1) end
  line(x,y+s,x+s,y)
  local c=palette[channel]
  g.set(c[1],c[2],c[3],1)
  local t=M.prepare(knots)
  -- Include every knot as a sampled endpoint so sharp/narrow edits are visible.
  for i=2,#knots do
    local a,b=knots[i-1],knots[i]
    local steps=math.max(1,math.ceil((b.x-a.x)*s/(2*scale)))
    local px,py=pixel(box,a)
    for n=1,steps do
      local dx=(b.x-a.x)*n/steps
      local nx=x+(a.x+dx)*s/scale
      local ny=y+(1-cubic(a.y,b.y,t[i-1]*(b.x-a.x),t[i]*(b.x-a.x),n/steps))*s
      line(px,py,nx,ny)
      px,py=nx,ny
    end
  end
  for _,k in ipairs(knots) do
    local px,py=pixel(box,k)
    if py-5>=top and py+5<bottom then
      if ink then ink("surface_input") else g.set(.07,.08,.1,1) end
      g.circle(px,py,5,true,1)
      g.set(c[1],c[2],c[3],1) g.circle(px,py,4,k.id==selected,1)
    end
  end
end
return M
