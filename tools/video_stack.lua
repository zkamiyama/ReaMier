-- SPDX-License-Identifier: GPL-3.0-or-later
-- Owner-local storage. Only stable IDs and numbers enter the RPP.
local M={}
local directory=debug.getinfo(1,"S").source:match("^@(.+[/\\])") or ""
local ramp=assert(loadfile(directory.."ramp_v2.lua"))()
function M.new(def,id)
  local e={id=id,def=def,enabled=true,params={}}
  for _,p in ipairs(def.values) do e.params[p.key]={base=p.initial,keys={},bridge="-"} end
  return e
end
function M.audio(e,guid,count)
  assert(e.def.editor=="audio" and guid and (count==8 or count==16 or count==32 or count==64 or count==128))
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
function M.splitSegment(path,index,id)
  assert(#path<64)
  local a,b=path[index],path[index%#path+1]
  local mid={id=id}
  for c=1,2 do
    local p,q=a[c],b[c]
    local u,v=p+a[c+4],q+b[c+2]
    local left,right=(p+2*u+v)/4,(u+2*v+q)/4
    mid[c]=(left+right)/2
    mid[c+2],mid[c+4]=left-mid[c],right-mid[c]
  end
  for _,value in ipairs(mid) do assert(math.abs(value)<=16,"Path exceeds coordinate range") end
  for c=1,2 do a[c+4],b[c+2]=a[c+4]/2,b[c+2]/2 end
  table.insert(path,index+1,mid)
end
local function shape(e)
  local a={}
  for _,v in ipairs(e.path or {}) do
    a[#a+1]="D "..v.id
    for j=1,6 do a[#a+1]=num(v[j]) end
  end
  for _,g in ipairs(e.ghosts or {}) do
    a[#a+1]=table.concat({"F",g.id,num(g.axis),num(g.radius),num(g.gain),num(g.r),num(g.g),num(g.b)}," ")
  end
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
    if k.auto then record=record.." J"
    elseif k.outgoing then record=record.." Q "..k.outgoing.." "..k.incoming end
    a[#a+1]=record
  end
  for c,knots in ipairs(e.tones or {}) do
    for _,k in ipairs(knots) do
      a[#a+1]=table.concat({"C",c-1,k.id,k.x,num(k.y)}," ")
    end
  end
  return table.concat(a," ")
end

local function copy(value)
  if type(value)~="table" then return value end
  local result={}
  for k,v in pairs(value) do result[k]=copy(v) end
  return result
end
local function snapshot(e)
  return copy({path=e.path,grid=e.grid,weights=e.weights,ghosts=e.ghosts,stops=e.stops,tones=e.tones})
end
local function compatible(a,b)
  if type(a)~=type(b) then return false end
  if type(a)~="table" then return type(a)=="number" or a==b end
  if a.w~=b.w or a.h~=b.h or a.channels~=b.channels then return false end
  for k,v in pairs(a) do if not compatible(v,b[k]) then return false end end
  for k in pairs(b) do if a[k]==nil then return false end end
  return true
end
local function blend(a,b,f)
  for k,v in pairs(a) do
    if type(v)=="table" then blend(v,b[k],f)
    elseif type(v)=="number" then
      a[k]=v+(b[k]-v)*f
      if k=="x" or k=="outgoing" or k=="incoming" then a[k]=math.floor(a[k]+.5) end
    end
  end
end
local function sample(e,t)
  local left=e.frames[1]
  local data
  for _,right in ipairs(e.frames) do
    if right[1]>t then
      if left~=right and compatible(left[2],right[2]) then
        data=copy(left[2])
        blend(data,right[2],(t-left[1])/(right[1]-left[1]))
      end
      break
    end
    left=right
  end
  data=data or copy(left[2])
  e.path,e.grid,e.weights,e.ghosts,e.stops,e.tones=data.path,data.grid,data.weights,data.ghosts,data.stops,data.tones
  e._shape=shape(e)
end
function M.shapeKey(e,t)
  for n,key in ipairs(e.frames or {}) do
    if math.abs(key[1]-t)<1e-8 then return n end
  end
end
function M.toggleShape(e,t)
  local n=M.shapeKey(e,t)
  if n then
    table.remove(e.frames,n)
    if #e.frames==0 then e.frames=nil else sample(e,t) end
  else
    assert(shape(e)~="")
    e.frames=e.frames or {}
    table.insert(e.frames,{t,snapshot(e)})
    table.sort(e.frames,function(a,b) return a[1]<b[1] end)
  end
  e._shape=shape(e)
end
function M.updateShape(e,t)
  if not e.frames then return end
  local raw=shape(e)
  if raw==e._shape then return end
  local n=M.shapeKey(e,t)
  if raw=="" then e.frames=nil
  elseif n then e.frames[n][2]=snapshot(e)
  else M.toggleShape(e,t) end
  e._shape=raw
end

local function external(source)
  return source and source:match("^@node:[^|%s]+|[^|%s]+$")
end
local function hex(s)
  return (s:gsub(".",function(c) return ("%02x"):format(c:byte()) end))
end
local function unhex(s,limit)
  assert(#s>0 and #s<=limit and #s%2==0 and s:match("^%x+$"))
  local raw=s:gsub("..",function(pair) return string.char(tonumber(pair,16)) end)
  assert(utf8.len(raw) and not raw:find("%z"))
  return raw
end
local function validEase(e)
  return #e==4 and e[1]>=0 and e[1]<=1 and e[2]>=-16 and e[2]<=16 and
    e[3]>=0 and e[3]<=1 and e[4]>=-16 and e[4]<=16
end
function M.hasEase(c)
  for i=1,#c.keys-1 do if c.keys[i].ease then return true end end
  return false
end
function M.encode(stack)
  local a,prior={"RM1"},{}
  for _,e in ipairs(stack) do
    a[#a+1]=table.concat({"E",e.id,e.def.plugin,e.enabled and 1 or 0}," ")
    if e.caption then
      local m=e.caption
      a[#a+1]=table.concat({"H",m.w,m.h,hex(m.font),hex(m.text),m.mask}," ")
    end
    if e.audio then a[#a+1]="A "..e.audio.." "..e.bands end
    if e.upstream then
      assert(e.def.group=="Time" and (e.upstream=="@input" or external(e.upstream) or prior[e.upstream]),
             "Choose another temporal input before moving or removing this effect.")
      a[#a+1]="U "..e.upstream
    end
    prior[e.id]=true
    if e.ramp then
      assert(not e.frames and shape(e)=="" and ramp.supported(e.def.plugin))
      assert(ramp.validate(e.ramp))
      a[#a+1]="I "..e.ramp.mode
      for _,point in ipairs(e.ramp.points) do
        a[#a+1]=table.concat({"B",point.id,point.x,num(point.rgb[1]),num(point.rgb[2]),num(point.rgb[3]),
          point.basis,point.u,point.v,#point.xKeys}," ")
        for _,k in ipairs(point.xKeys) do a[#a+1]=num(k[1]).." "..k[2] end
        a[#a+1]=tostring(#point.rgbKeys)
        for _,k in ipairs(point.rgbKeys) do
          a[#a+1]=table.concat({num(k[1]),num(k[2][1]),num(k[2][2]),num(k[2][3])}," ")
        end
      end
    elseif e.frames then
      for _,key in ipairs(e.frames) do
        a[#a+1]="T "..num(key[1]).." "..shape(key[2]):gsub(" ","~")
      end
    else
      local raw=shape(e)
      if raw~="" then a[#a+1]=raw end
    end
    for _,p in ipairs(e.def.values) do
      local c=e.params[p.key]
      a[#a+1]=table.concat({"P",p.key,num(c.base),c.bridge,#c.keys}," ")
      if c.target then
        assert((p.key=="map_track" or p.key=="gradient_track") and #c.keys==0 and c.bridge=="-" and c.target:match("^%S+$"))
        a[#a+1]=(p.key=="map_track" and "R " or "G ")..c.target
      end
      for _,k in ipairs(c.keys) do a[#a+1]=num(k[1]).." "..num(k[2]) end
      for index=1,#c.keys-1 do
        local k=c.keys[index]
        if k.ease then
          local h=k.ease
          assert(validEase(h) and c.bridge=="-")
          a[#a+1]=table.concat({"Z",p.key,num(k[1]),num(h[1]),num(h[2]),num(h[3]),num(h[4])}," ")
        end
      end
      if c.vector_range then
        assert(c.bridge~="-" and not c.target and #c.keys==0)
        a[#a+1]="V "..p.key.." "..num(c.vector_range[1]).." "..num(c.vector_range[2])
      end
    end
  end
  return table.concat(a," ")
end
function M.decode(text,defs,pos,nested)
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
    if nested and e then
      assert(token=="D" or token=="C" or token=="Q" or token=="J" or token=="F" or token=="K" or token=="L" or token=="W" or token=="M")
    end
    if token=="E" then
      local id,plugin,on=nextWord(),nextWord(),nextWord()
      assert(not ids[id] and (on=="1" or on=="0"))
      ids[id]=true
      e=M.new(assert(defs[plugin],"Unknown video effect"),id)
      e.enabled=on=="1"
      seen,points={},{}
      stack[#stack+1]=e
    elseif token=="H" then
      assert(e and e.def.editor=="caption" and not e.caption)
      local w,h=math.tointeger(number()),math.tointeger(number())
      assert(w>=1 and w<=1024 and h>=1 and h<=128)
      local font,text=unhex(nextWord(),512),unhex(nextWord(),8192)
      local mask=nextWord()
      assert(#mask==w*h*2 and mask:match("^%x+$"))
      e.caption={w=w,h=h,font=font,text=text,mask=mask}
    elseif token=="T" then
      assert(e and not nested)
      local t,payload=number(),assert(nextWord())
      local frame=M.decode("RM1 E frame "..e.def.plugin.." 1 "..payload:gsub("~"," "),defs,0,true)[1]
      assert(shape(frame)~="")
      e.frames=e.frames or {}
      assert(#e.frames==0 or t>e.frames[#e.frames][1])
      table.insert(e.frames,{t,snapshot(frame)})
    elseif token=="D" then
      assert(e and e.def.editor=="path")
      e.path=e.path or {}
      local v={id=assert(nextWord())}
      assert(not points[v.id] and #e.path<64)
      points[v.id]=true
      for j=1,6 do v[j]=number() assert(math.abs(v[j])<=16) end
      table.insert(e.path,v)
    elseif token=="F" then
      assert(e and e.def.editor=="ghosts")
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
      assert(e and e.def.group=="Time" and not e.upstream and source~=e.id and (source=="@input" or external(source) or ids[source]))
      e.upstream=source
    elseif token=="W" then
      assert(e and not e.weights and e.def.editor=="weights")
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
      assert(e.def.editor=="warp" and g.channels==2 or e.def.editor=="colors" and g.channels==3)
      for n=1,g.w*g.h*g.channels do
        g[n]=number()
        assert(g[n]>=(g.channels==2 and -1 or 0) and g[n]<=1)
      end
      e.grid=g
    elseif token=="I" then
      assert(e and ramp.supported(e.def.plugin) and not e.ramp)
      e.ramp={mode=assert(math.tointeger(number())),points={}}
    elseif token=="B" then
      assert(e and e.ramp and #e.ramp.points<ramp.maxPoints)
      local id=assert(nextWord())
      assert(not points[id])
      local x=assert(math.tointeger(number()))
      local rgb={number(),number(),number()}
      local basis,u,v=math.tointeger(number()),math.tointeger(number()),math.tointeger(number())
      assert(basis and u and v)
      local point=ramp.point(id,x,rgb,basis,u,v)
      local px=assert(math.tointeger(number()))
      assert(px>=0 and px<=ramp.maxKeys)
      for _=1,px do point.xKeys[#point.xKeys+1]={number(),assert(math.tointeger(number()))} end
      local cc=assert(math.tointeger(number()))
      assert(cc>=0 and cc<=ramp.maxKeys)
      for _=1,cc do point.rgbKeys[#point.rgbKeys+1]={number(),{number(),number(),number()}} end
      points[id]=true
      e.ramp.points[#e.ramp.points+1]=point
    elseif token=="K" or token=="L" then
      if token=="L" then
        assert(e and e.def.editor=="profile")
      else
        assert(e and (e.def.editor=="curve" or e.def.editor=="map" or
             e.def.editor=="ramp" or e.def.editor=="palette"))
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
    elseif token=="C" then
      assert(e and e.def.plugin=="reamier.curves")
      local channel=assert(math.tointeger(number()))+1
      assert(channel>=1 and channel<=5)
      e.tones=e.tones or {{},{},{},{}}
      local a=e.tones[channel] or {}
      e.tones[channel]=a
      local k={id=assert(nextWord()),x=assert(math.tointeger(number())),y=number()}
      assert(not points[k.id] and #a<64 and k.y>=0 and k.y<=1 and k.x<=1000000 and
        (#a==0 and k.x==0 or #a>0 and k.x>a[#a].x))
      points[k.id]=true
      a[#a+1]=k
    elseif token=="J" then
      assert(e and e.def.editor=="curve" and e.stops)
      local k=assert(e.stops[#e.stops])
      assert(k.x<1000000 and not k.auto and not k.outgoing)
      k.auto=true
    elseif token=="Q" then
      local k=assert(e.stops[#e.stops])
      assert(not k.auto and not k.outgoing)
      k.outgoing,k.incoming=assert(math.tointeger(number())),assert(math.tointeger(number()))
      assert(k.outgoing>=0 and k.outgoing<=k.incoming and k.incoming<=1000000)
    elseif token=="Z" then
      local field=nextWord()
      assert(e and seen[field])
      local c=e.params[field]
      local t=number()
      local i=M.find(c,t,true)
      local k=c.keys[i]
      local h={number(),number(),number(),number()}
      assert(c.bridge=="-" and k and k[1]==t and c.keys[i+1] and not k.ease and validEase(h))
      k.ease=h
    elseif token=="V" then
      local field=nextWord()
      assert(e and seen[field])
      local c=e.params[field]
      local low,high=number(),number()
      assert(c.bridge~="-" and not c.target and #c.keys==0 and not c.vector_range and low<high)
      c.vector_range={low,high}
    elseif token=="R" or token=="G" then
      local field=token=="R" and "map_track" or "gradient_track"
      assert(e and seen[field])
      local c=e.params[field]
      assert(not c.target and not c.vector_range and c.bridge=="-" and #c.keys==0)
      c.target=assert(nextWord())
    else
      local name=nextWord()
      assert(token=="P" and e and not seen[name])
      seen[name]=true
      local c=e.params[name]
      -- Consume the retired Step record without exporting it on the next save.
      if name=="step" and e.def.plugin=="reamier.frame_hold" then c={keys={}} end
      assert(c)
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
    if entry.ramp then
      assert(not entry.frames and shape(entry)=="")
      assert(ramp.validate(entry.ramp))
    end
    if entry.frames then
      assert(shape(entry)=="")
      sample(entry,pos or 0)
    end
    assert(not entry.path or #entry.path>=3)
    assert(not entry.stops or entry.stops[#entry.stops].x==1000000)
    if entry.tones then
      assert(not (entry.stops or entry.path or entry.grid or entry.ghosts or entry.weights))
      for _,a in ipairs(entry.tones) do assert(#a>=2 and a[#a].x==1000000) end
    end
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
local function cubic(u,a,b)
  local v=1-u
  return u*(3*v*(v*a+u*b)+u*u)
end
function M.ease(e,t)
  if t<=0 then return 0 elseif t>=1 then return 1 end
  local lo,hi=0,1
  for _=1,32 do
    local u=(lo+hi)*.5
    local x=cubic(u,e[1],e[3])
    if x==t then return cubic(u,e[2],e[4]) end
    if x<t then lo=u else hi=u end
  end
  return cubic((lo+hi)*.5,e[2],e[4])
end
function M.eval(c,t,hold)
  local i=M.find(c,t,true)
  local a,b=c.keys[i],c.keys[i+1]
  if not a then return b and b[2] or c.base end
  if hold or not b or t==a[1] then return a[2] end
  if a.ease then return a[2]+(b[2]-a[2])*M.ease(a.ease,(t-a[1])/(b[1]-a[1])) end
  return a[2]+(b[2]-a[2])*(t-a[1])/(b[1]-a[1])
end
return M
