-- SPDX-License-Identifier: GPL-3.0-or-later
-- The inspector owns selection, native bridge identity and Undo. This panel
-- keeps only ephemeral selection and handle state between deferred UI frames.
local dir=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local graph=assert(loadfile(dir.."easing_graph.lua"))()
local video=assert(loadfile(dir.."video_stack.lua"))()
local M={}
local owner,field,manual,drag
local presets={{"Linear",{.25,.25,.75,.75},0},{"In",{.42,0,1,1},4},
  {"Out",{0,0,.58,1},3},{"In Out",{.42,0,.58,1},2}}
local function same(a,b)
  for i=1,4 do if math.abs(a[i]-b[i])>1e-8 then return false end end
  return true
end
local function match(points)
  for n,p in ipairs(presets) do if same(points,p[2]) then return n end end
end
function M.cancel() drag,manual=nil,nil end
function M.bounds(w,h)
  return 10,131,w-20,math.min(300,h-197)
end
local function choices(c)
  local keyed,other={},{}
  for index,entry in ipairs(c.stack) do
    for _,param in ipairs(entry.def.values) do
      local curve=entry.params[param.key]
      if curve and not curve.target and not param.hold and not param.discrete and not curve.vector_blocked then
        local env,count
        if curve.bridge~="-" then env,count=c.native(curve) end
        if curve.bridge=="-" or env then
          local item={id=entry.id.."/"..param.key,curve=curve,param=param,
            title=index.."  "..entry.def.name.."  /  "..(param.label or param.key),
            env=env,count=count or #curve.keys}
          local list=item.count>=2 and keyed or other
          list[#list+1]=item
        end
      end
    end
  end
  for _,e in ipairs(other) do keyed[#keyed+1]=e end
  return keyed
end
local function initialize(c,s)
  local r=c.host
  local d=s.param
  local t=math.max(0,c.pos)
  local ok,res=r.GetUserInputs("Create keyframes",4,"Start (s),Start value,End (s),End value",
    table.concat({t,s.curve.base,math.min(t+1,c.duration),s.curve.base},","))
  if not ok then return end
  local a,b,f,g=res:match("^([^,]+),([^,]+),([^,]+),([^,]+)$")
  a,b,f,g=tonumber(a),tonumber(b),tonumber(f),tonumber(g)
  if not (a and b and f and g and a>=0 and f>a+1e-7 and f<=c.duration and f<math.huge
      and b>=d.low and b<=d.high and g>=d.low and g<=d.high) then
    r.ShowMessageBox("Enter increasing local times and values within the parameter range.","Easing",0)
    return
  end
  c.commit(function() s.curve.keys={{a,b,ease=presets[4][2]},{f,g}} end)
end
local function nativeGraph(c,s,index,x,y,w,h)
  local r,g=c.host,c.gfx
  local _,t,a,shape,tension=r.GetEnvelopePoint(s.env,index-1)
  local _,last,b=r.GetEnvelopePoint(s.env,index)
  if not t or not last or t>=last then return end
  c.ink("surface_input") g.rect(x,y,w,h)
  x,y,w,h=x+10,y+10,w-20,h-20
  c.ink("line_divider")
  for i=0,4 do
    g.line(x+i*w/4,y,x+i*w/4,y+h,1)
    g.line(x,y+i*h/4,x+w,y+i*h/4,1)
  end
  c.ink("accent_action")
  local py=y+h
  for j=1,64 do
    local _,value=r.Envelope_Evaluate(s.env,t+(last-t)*j/64,48000,1)
    local ny=y+h*(1-math.min(1,math.max(0,a==b and .5 or (value-a)/(b-a))))
    g.line(x+w*(j-1)/64,py,x+w*j/64,ny,1)
    py=ny
  end
  return shape,tension
end
function M.draw(c)
  local g,row=c.gfx,c.row
  local x,y,w,h=M.bounds(g.w,g.h)
  if owner~=c.target then M.cancel() owner,field=c.target,nil end
  if c.escape or c.recording or c.cancel then M.cancel() end
  local list=choices(c)
  local selected=list[1]
  for _,e in ipairs(list) do if e.id==field then selected=e end end
  if not selected then
    row(8,84,g.w-16,"Add an effect to animate.",false,"context")
    M.cancel() return
  end
  local s=selected
  field=s.id
  if row(6,77,g.w-12,s.title,false,"choice",25,nil,"Choose an animated parameter") then
    local items={}
    for i,e in ipairs(list) do
      items[i]=(s==e and "!" or "")..e.title:gsub("[|%c]"," ")..(e.env and "  [REAPER]" or e.count<2 and "  [Setup]" or "")
    end
    g.x,g.y=g.mouse_x,g.mouse_y
    local result=list[g.showmenu(table.concat(items,"|"))]
    if result then field=result.id end
    M.cancel() return
  end
  if s.count<2 then
    M.cancel()
    if s.count==0 and not s.env and not c.recording then
      if row(8,110,g.w-16,"Create two keyframes...",true,"tone-tab") then initialize(c,s) end
    else row(8,110,g.w-16,"Add two keys in Controls.",false,"context") end
    return
  end
  if h<64 then M.cancel() row(8,104,g.w-16,"Increase panel height",false,"context") return end
  local function time(i)
    if s.env then return select(2,c.host.GetEnvelopePoint(s.env,i-1)) end
    return s.curve.keys[i][1]
  end
  if manual and (manual.at~=c.pos or manual.field~=field or manual.raw~=c.raw) then manual=nil end
  local auto=s.env and c.host.GetEnvelopePointByTime(s.env,c.pos)+1 or video.find(s.curve,c.pos,true)
  local i=math.min(s.count-1,math.max(1,manual and manual.i or auto))
  local left,right=time(i),time(i+1)
  if not left or not right or left>=right then M.cancel() return end
  if row(6,103,25,"",false,i==1 and "disabled" or nil,24,"left","Previous interval") then
    manual={field=field,at=c.pos,i=i-1,raw=c.raw}
  end
  if row(g.w-31,103,25,"",false,i+1==s.count and "disabled" or nil,24,"right","Next interval") then
    manual={field=field,at=c.pos,i=i+1,raw=c.raw}
  end
  row(32,103,g.w-64,("%.3f s   -   %.3f s"):format(left,right),false,"context")
  local bottom=y+h+4
  local function presetsRow(active,apply)
    for n,p in ipairs(presets) do
      if row(6+(n-1)*(g.w-12)/4,bottom,(g.w-12)/4,p[1],active==n,"tone-tab",25) and active~=n and not c.recording then
        apply(n,p)
      end
    end
  end
  if s.env then
    drag=nil
    local shape,tension=nativeGraph(c,s,i,x,y,w,h)
    if not shape then return end
    local active
    for n,p in ipairs(presets) do if shape==p[3] then active=n end end
    presetsRow(active,function(_,p) c.setNative(s,i-1,p[3],0) end)
    if row(6,bottom+27,g.w-12,("REAPER   /   Bezier tension   %.2f"):format(tension),shape==5,"tone-tab")
      and not c.recording then
      local ok,v=c.host.GetUserInputs("REAPER Bezier",1,"Tension (-1 to 1)",tostring(tension))
      v=tonumber(v)
      if ok and v and v>=-1 and v<=1 and (shape~=5 or v~=tension) then c.setNative(s,i-1,5,v) end
    end
    return
  end
  if drag and (drag.owner~=owner or drag.field~=field or drag.epoch~=c.epoch or drag.raw~=c.raw or
      drag.index~=i or drag.at~=c.pos or drag.w~=w or drag.h~=h or drag.revision~=c.revision) then drag=nil end
  local key=s.curve.keys[i]
  local stored=key.ease or presets[1][2]
  local points=drag and drag.p or stored
  local progress=((c.playhead or c.pos)-left)/(right-left)
  if progress<0 or progress>1 then progress=nil end
  local preview,handle=graph.draw(g,c.ink,x,y,w,h,points,drag and drag.handle,
    c.click and not c.recording and not c.cancel and not c.escape,c.down,progress)
  local function apply(p)
    if same(p,stored) or c.recording then return end
    c.commit(function()
      if same(p,presets[1][2]) then key.ease=nil else key.ease=p end
    end)
  end
  if handle then
    points=preview or points
    drag={handle=handle,owner=owner,field=field,epoch=c.epoch,raw=c.raw,revision=c.revision,
      index=i,at=c.pos,w=w,h=h,p=points}
  elseif drag then
    drag=nil
    if not c.down then apply(points) end
  end
  presetsRow(match(points),function(_,p) apply(p[2]) end)
  local numbers=("%.3f, %.3f, %.3f, %.3f"):format(table.unpack(points))
  if row(6,bottom+27,g.w-12,numbers,false,"tone-tab",24,nil,"Edit cubic Bezier coordinates") and not c.recording then
    local ok,values=c.host.GetUserInputs("Cubic Bezier",4,"X1,Y1,X2,Y2",numbers)
    if ok then
      local p={}
      for part in (values..","):gmatch("(.-),") do
        local v=tonumber(part)
        if not v or v<0 or v>1 then return end
        p[#p+1]=v
      end
      if #p==4 then apply(p) end
    end
  end
end
return M
