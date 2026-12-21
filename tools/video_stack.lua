-- SPDX-License-Identifier: GPL-3.0-or-later
-- Owner-local storage. Only stable IDs and numbers enter the RPP.
local M={}
function M.new(def,id)
  local e={id=id,def=def,enabled=true,params={}}
  for _,p in ipairs(def.values) do e.params[p.key]={base=p.initial,keys={},bridge="-"} end
  return e
end
function M.audio(e,guid,count)
  assert(e.def.name=="Audio Display" and guid and (count==8 or count==16 or count==32 or count==64 or count==128))
  local def={}
  for key,v in pairs(e.def) do def[key]=v end
  def.values={}
  for i=1,14 do def.values[i]=e.def.values[i] end
  for n=8,count-1 do
    local key="band_"..n
    def.values[n+7]={key=key,label="Band "..n,initial=0,low=-1,high=1,choices={},kind="float"}
    if not e.params[key] then e.params[key]={base=0,keys={},bridge="-"} end
  end
  e.def,e.audio,e.bands=def,guid,count
end
local function num(v)
  assert(v and math.abs(v)<math.huge,"Invalid video curve number")
  return ("%.17g"):format(v)
end
function M.encode(stack)
  local a,prior={"RM1"},{}
  for _,e in ipairs(stack) do
    a[#a+1]=table.concat({"E",e.id,e.def.plugin,e.enabled and 1 or 0}," ")
    for _,g in ipairs(e.ghosts or {}) do
      a[#a+1]=table.concat({"F",g.id,num(g.axis),num(g.radius),num(g.gain),num(g.r),num(g.g),num(g.b)}," ")
    end
    if e.audio then a[#a+1]="A "..e.audio.." "..e.bands end
    if e.upstream then
      assert(e.def.group=="Time" and (e.upstream=="@input" or prior[e.upstream]),
             "Choose another temporal input before moving or removing this effect.")
      a[#a+1]="U "..e.upstream
    end
    prior[e.id]=true
    if e.weights then
      a[#a+1]="W "..#e.weights
      for _,v in ipairs(e.weights) do a[#a+1]=num(v) end
    end
    if e.grid then
      local g=e.grid
      a[#a+1]=table.concat({"M",g.w,g.h,g.channels}," ")
      for _,value in ipairs(g) do a[#a+1]=num(value) end
    end
    for _,k in ipairs(e.stops or {}) do
      local record=table.concat({k.size and "L" or "K",k.id,k.x,num(k.r),num(k.g),num(k.b)}," ")
      if k.size then record=record.." "..num(k.size).." "..num(k.opacity) end
      a[#a+1]=record
    end
    for _,p in ipairs(e.def.values) do
      local c=e.params[p.key]
      a[#a+1]=table.concat({"P",p.key,num(c.base),c.bridge,#c.keys}," ")
      if c.target then
        assert((p.key=="map_track" or p.key=="gradient_track") and #c.keys==0 and c.bridge=="-" and c.target:match("^%S+$"))
        a[#a+1]=(p.key=="map_track" and "R " or "G ")..c.target
      end
      for _,k in ipairs(c.keys) do a[#a+1]=num(k[1]).." "..num(k[2]) end
    end
  end
  return table.concat(a," ")
end
function M.decode(text,defs)
  if text=="" then return {} end
  local nextWord=text:gmatch("%S+")
  local function number()
    local n=tonumber(nextWord())
    num(n)
    return n
  end
  assert(nextWord()=="RM1","Unsupported video stack version")
  local stack,ids,links={},{},{}
  local e,seen,points
  for token in nextWord do
    if token=="E" then
      local id,plugin,on=nextWord(),nextWord(),nextWord()
      assert(not ids[id] and (on=="1" or on=="0"))
      ids[id]=true
      e=M.new(assert(defs[plugin],"Unknown video effect"),id)
      e.enabled=on=="1"
      seen,points={},{}
      stack[#stack+1]=e
    elseif token=="F" then
      assert(e and e.def.name=="Lens Flare")
      e.ghosts=e.ghosts or {}
      local g={id=nextWord(),axis=number(),radius=number(),gain=number(),r=number(),g=number(),b=number()}
      assert(#e.ghosts<64 and not points[g.id] and math.abs(g.axis)<=8 and g.radius>=0 and g.radius<=4 and g.gain>=0 and g.gain<=8)
      for _,v in ipairs({g.r,g.g,g.b}) do assert(v>=0 and v<=1) end
      points[g.id]=true
      e.ghosts[#e.ghosts+1]=g
    elseif token=="A" then
      assert(e and not e.audio and not next(seen))
      M.audio(e,nextWord(),number())
    elseif token=="U" then
      local source=nextWord()
      assert(e and e.def.group=="Time" and not e.upstream and source~=e.id and (source=="@input" or ids[source]))
      e.upstream=source
    elseif token=="W" then
      assert(e and not e.weights and (e.def.name=="Motion Trail" or e.def.name=="Echo" or e.def.name=="Accumulation"))
      local count=assert(math.tointeger(number()))
      assert(count>=1 and count<=256)
      e.weights={}
      for j=1,count do
        local v=number()
        assert(v>=0 and v<=1)
        e.weights[j]=v
      end
    elseif token=="M" then
      assert(e and not e.grid)
      local g={w=math.tointeger(number()),h=math.tointeger(number()),channels=math.tointeger(number())}
      assert(g.w>=2 and g.w<=64 and g.h>=2 and g.h<=64)
      assert(e.def.name=="Mesh Warp" and g.channels==2 or e.def.name=="Gradient Mesh" and g.channels==3)
      for n=1,g.w*g.h*g.channels do
        g[n]=number()
        assert(g[n]>=(g.channels==2 and -1 or 0) and g[n]<=1)
      end
      e.grid=g
    elseif token=="K" or token=="L" then
      if token=="L" then
        assert(e and (e.def.name=="Particles" or e.def.name=="Beam"))
      else
      assert(e and (e.def.name=="Curves" or e.def.name=="Gradient Map" or
             e.def.name=="Gradient Ramp" or e.def.name=="Radial Ramp" or e.def.name=="False Color"))
      end
      e.stops=e.stops or {}
      local a=e.stops
      local k={id=nextWord(),x=assert(math.tointeger(number())),r=number(),g=number(),b=number()}
      assert(not points[k.id] and k.x<=1000000 and (#a==0 and k.x==0 or #a>0 and k.x>a[#a].x))
      for _,v in ipairs({k.r,k.g,k.b}) do assert(v>=0 and v<=1) end
      if token=="L" then
        k.size,k.opacity=number(),number()
        assert(k.size>=0 and k.size<=1 and k.opacity>=0 and k.opacity<=1)
      end
      points[k.id]=true
      a[#a+1]=k
    elseif token=="R" or token=="G" then
      local field=token=="R" and "map_track" or "gradient_track"
      assert(e and seen[field])
      local c=e.params[field]
      assert(not c.target and c.bridge=="-" and #c.keys==0)
      c.target=assert(nextWord())
    else
      local name=nextWord()
      assert(token=="P" and e and not seen[name])
      seen[name]=true
      local c=assert(e.params[name])
      c.base,c.bridge=number(),nextWord()
      assert(not links[c.bridge])
      if c.bridge~="-" then links[c.bridge]=true end
      local n=assert(math.tointeger(number()))
      assert(n>=0)
      for i=1,n do
        local t,v=number(),number()
        assert(i==1 or c.keys[i-1][1]<t)
        c.keys[i]={t,v}
      end
    end
  end
  for _,entry in ipairs(stack) do
    assert(not entry.stops or entry.stops[#entry.stops].x==1000000)
  end
  return stack
end
function M.find(c,t,exact)
  local a=c.keys
  local l,h=0,#a+1
  while h-l>1 do
    local m=(l+h)//2
    if a[m][1]<=t+(exact and 0 or 1e-8) then l=m else h=m end
  end
  return l,l>0 and math.abs(a[l][1]-t)<1e-7
end
function M.put(c,t,v)
  local i,here=M.find(c,t)
  if here then c.keys[i][2]=v else table.insert(c.keys,i+1,{t,v}) end
end
function M.eval(c,t,hold)
  local i=M.find(c,t,true)
  local a,b=c.keys[i],c.keys[i+1]
  if not a then return b and b[2] or c.base end
  if hold or not b then return a[2] end
  return a[2]+(b[2]-a[2])*(t-a[1])/(b[1]-a[1])
end
return M
