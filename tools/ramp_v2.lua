-- SPDX-License-Identifier: GPL-3.0-or-later
local M={maxPoints=64,maxKeys=64,maxTimes=256,maxFrames=4096,unit=1000000,minGap=2}
local function finite(v) return type(v)=="number" and math.abs(v)<math.huge end
local function range(v,l,h) return finite(v) and v>=l and v<=h end
local function tick(v) return range(v,0,M.unit) and v%1==0 end
local function color(c)
  return type(c)=="table" and range(c[1],0,1) and range(c[2],0,1) and range(c[3],0,1)
end
function M.copy(v)
  if type(v)~="table" then return v end
  local out={}
  for k,x in pairs(v) do out[k]=M.copy(x) end
  return out
end
function M.supported(plugin)
  return plugin=="reamier.gradient_ramp" or plugin=="reamier.radial_ramp" or plugin=="reamier.gradient_map"
end
function M.eval(keys,base,t)
  if #keys==0 then return base end
  if t<=keys[1][1] then return keys[1][2] end
  local l,r=1,#keys
  while r-l>1 do
    local m=(l+r)//2
    if keys[m][1]<=t then l=m else r=m end
  end
  if t>=keys[r][1] then return keys[r][2] end
  local a,b=keys[l],keys[r]
  local f=(t-a[1])/(b[1]-a[1])
  if type(a[2])=="table" then
    local c={}
    for j=1,3 do c[j]=a[2][j]+(b[2][j]-a[2][j])*f end
    return c
  end
  return a[2]+(b[2]-a[2])*f
end
function M.same(a,b)
  if type(a)=="table" then return b and a[1]==b[1] and a[2]==b[2] and a[3]==b[3] end
  return a==b
end
function M.key(keys,t)
  for i,k in ipairs(keys) do if k[1]==t then return i end end
end
function M.change(point,kind,t,value,keyAction)
  local keys,base=point[kind.."Keys"],point[kind]
  if keyAction or #keys>0 then
    local k=M.key(keys,t)
    if keyAction and k then
      table.remove(keys,k)
      if #keys==0 then point[kind]=M.copy(value) end
    elseif k then
      keys[k][2]=M.copy(value)
    else
      if #keys>=M.maxKeys then return false end
      local i=1
      while keys[i] and keys[i][1]<t do i=i+1 end
      table.insert(keys,i,{t,M.copy(value)})
    end
  else
    point[kind]=M.copy(value)
  end
  return true
end
function M.at(point,t)
  return M.eval(point.xKeys,point.x,t),M.eval(point.rgbKeys,point.rgb,t)
end
function M.find(ramp,id)
  for i,k in ipairs(ramp.points) do if k.id==id then return k,i end end
end
function M.validate(ramp)
  if ramp.mode~=0 and ramp.mode~=1 then return false,"Unsupported ramp color interpolation" end
  local points=ramp.points
  if #points<2 or #points>M.maxPoints then return false,"Use 2–64 points" end
  local times,n,ids={},0,{}
  for i,k in ipairs(points) do
    if type(k.id)~="string" or not k.id:match("^[^%s~]+$") or ids[k.id] or #k.id>80 then return false,"Invalid ramp point ID" end
    ids[k.id]=true
    if not (tick(k.x) and color(k.rgb)) then return false,"Expected normalized ramp positions and RGB" end
    if i==1 or i==#points then
      if k.x~=(i==1 and 0 or M.unit) or #k.xKeys>0 then return false,"Endpoint positions are fixed" end
    end
    if (k.basis~=0 and k.basis~=1 and k.basis~=2) or not (tick(k.u) and tick(k.v) and k.u<=k.v) then
      return false,"Invalid interpolation or Bézier handles"
    end
    for _,which in ipairs({"x","rgb"}) do
      local keys=k[which.."Keys"]
      if #keys>M.maxKeys then return false,"64 keys per track maximum" end
      local last=-math.huge
      for _,pair in ipairs(keys) do
        local t,value=pair[1],pair[2]
        local validValue=which=="x" and tick(value) or which=="rgb" and color(value)
        if not (range(t,-1e9,1e9) and t>last and validValue) then return false,"Invalid ramp keys" end
        last=t
        if not times[t] then times[t]=true n=n+1 end
      end
    end
    if i>1 then
      local previous=points[i-1]
      local function separated(t)
        return M.eval(k.xKeys,k.x,t)-M.eval(previous.xKeys,previous.x,t)>=M.minGap
      end
      if k.x-previous.x<M.minGap or not separated(0) then return false,"Point positions must not collide or cross" end
      for _,keys in ipairs({previous.xKeys,k.xKeys}) do
        for _,pair in ipairs(keys) do
          if not separated(pair[1]) then return false,"Position tracks would cross or collide" end
        end
      end
    end
  end
  if n>M.maxTimes or n*#points>M.maxFrames then return false,"Ramp animation exceeds its frame budget" end
  return true
end
function M.point(id,x,rgb,basis,u,v)
  return {id=id,x=x,rgb=rgb,basis=basis or 0,u=u or 333333,v=v or 666667,xKeys={},rgbKeys={}}
end
return M

