-- SPDX-License-Identifier: GPL-3.0-or-later
-- The host owns selection, native bridge identity and Undo. Keep the draft
-- independent from the current target so Read can transfer it to another pair.
local dir=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local graph=assert(loadfile(dir.."easing_graph.lua"))()
local video=assert(loadfile(dir.."video_stack.lua"))()
local M={}
local owner,field,manual,drag
local draft,automatic,all,direction=nil,false,false,"Both"
local linear={.25,.25,.75,.75}
local nativePresets={{"Linear",linear,0},{"In",{.42,0,1,1},4},
  {"Out",{0,0,.58,1},3},{"In Out",{.42,0,.58,1},2}}
local presets={{"Linear",linear},{"Ease In",nativePresets[2][2]},
  {"Ease Out",nativePresets[3][2]},{"Ease I/O",nativePresets[4][2]}}
-- Original families, with an incoming, outgoing and symmetric version each.
for _,family in ipairs({{"Soft",.32,.07},{"Round",.55,.13},{"Steep",.71,.2},
    {"Sharp",.88,.25},{"Back",.44,-.35},{"Spring",.61,-.72},{"Elastic",.79,-1.1}}) do
  local name,x,y=table.unpack(family)
  presets[#presets+1]={name.." In",{x,y,.95,.57}}
  presets[#presets+1]={name.." Out",{.05,.43,1-x,1-y}}
  presets[#presets+1]={name.." In Out",{x,y,1-x,1-y}}
end
local function same(a,b)
  for i=1,4 do if math.abs(a[i]-b[i])>1e-8 then return false end end
  return true
end
local function valid(p)
  return #p==4 and p[1]>=0 and p[1]<=1 and p[3]>=0 and p[3]<=1
    and math.abs(p[2])<=16 and math.abs(p[4])<=16
end
local function parse(text)
  local p={}
  for part in (text..","):gmatch("(.-),") do
    local value=tonumber(part)
    if not value then return end
    p[#p+1]=value
  end
  if valid(p) then return p end
end
local function coordinates(p,format)
  return (format or "%.5g, %.5g, %.5g, %.5g"):format(table.unpack(p))
end
local function nameOK(name)
  return name~="" and #name<=96 and utf8.len(name) and not name:find("[|;%c]") and not name:match("^[!#<>]")
end
local saved
local function library(host)
  if saved then return saved end
  saved={}
  local text=host.GetExtState("ReaMier.Easing","presets")
  for name,wire in text:gmatch("([^;|]+)|([^;|]+);") do
    local p=parse(wire)
    if p and nameOK(name) then saved[#saved+1]={name,p} end
  end
  return saved
end
local function store(host)
  local data={}
  for i,preset in ipairs(saved) do
    data[i]=preset[1].."|"..coordinates(preset[2],"%.17g,%.17g,%.17g,%.17g")..";"
  end
  host.SetExtState("ReaMier.Easing","presets",table.concat(data),true)
end
local function savePreset(host,p)
  local ok,name=host.GetUserInputs("Save easing preset",1,"Name","")
  if not ok then return end
  name=name:match("^%s*(.-)%s*$")
  if not nameOK(name) then
    host.ShowMessageBox("Use a short name without menu separators or modifiers.","Easing",0)
    return
  end
  local list=library(host)
  for _,preset in ipairs(list) do
    if preset[1]==name then
      if host.ShowMessageBox("Replace "..name.."?","Easing",4)==6 then
        preset[2]=p
        store(host)
      end
      return
    end
  end
  list[#list+1]={name,p}
  store(host)
end
local function choosePreset(c,points)
  local user=library(c.host)
  local labels,values={},{}
  local function append(item)
    labels[#labels+1]=(same(item[2],points) and "!" or "")..item[1]:gsub("&","&&")
    values[#values+1]=item[2]
  end
  for _,item in ipairs(user) do append(item) end
  for _,item in ipairs(presets) do append(item) end
  if #user>0 then labels[#labels+1]="Delete saved preset..." end
  local g=c.gfx
  g.x,g.y=g.mouse_x,g.mouse_y
  local choice=g.showmenu(table.concat(labels,"|"))
  if #user>0 and choice==#labels then
    local names={}
    for i,item in ipairs(user) do names[i]=item[1]:gsub("&","&&") end
    local index=g.showmenu(table.concat(names,"|"))
    if user[index] and c.host.ShowMessageBox("Delete "..user[index][1].."?","Easing",4)==6 then
      table.remove(user,index)
      store(c.host)
    end
  end
  return values[choice]
end

function M.cancelDrag() drag=nil end
function M.cancel() drag,manual,all=nil,nil,false end
local function grid(w,h)
  return math.max(5,math.floor((w-12)/43)),math.max(0,math.min(5,math.floor((h-287)/72)))
end
function M.bounds(w,h)
  local _,rows=grid(w,h)
  return 10,79,w-20,h-188-rows*30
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
  c.commit(function() s.curve.keys={{a,b,ease=nativePresets[4][2]},{f,g}} end)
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
  if c.escape or c.recording or c.cancel then drag=nil end
  if c.escape then draft=nil end
  local list=choices(c)
  local selected=list[1]
  for _,e in ipairs(list) do if e.id==field then selected=e end end
  if not selected then
    row(8,28,g.w-16,"Add an effect to animate.",false,"context")
    M.cancel() return
  end
  local s=selected
  field=s.id
  if row(6,25,g.w-12,s.title,false,"choice",25,nil,"Choose an animated parameter") then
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
      if row(8,54,g.w-16,"Create two keyframes...",true,"tone-tab") then initialize(c,s) end
    else row(8,54,g.w-16,"Add two keys in Controls.",false,"context") end
    return
  end
  if h<64 then M.cancel() row(8,54,g.w-16,"Increase panel height",false,"context") return end
  local function time(i)
    if s.env then return select(2,c.host.GetEnvelopePoint(s.env,i-1)) end
    return s.curve.keys[i][1]
  end
  if manual and (manual.at~=c.pos or manual.field~=field or manual.i>=s.count
      or manual.left~=time(manual.i) or manual.right~=time(manual.i+1)) then manual=nil end
  local auto=s.env and c.host.GetEnvelopePointByTime(s.env,c.pos)+1 or video.find(s.curve,c.pos,true)
  local i=math.min(s.count-1,math.max(1,manual and manual.i or auto))
  local left,right=time(i),time(i+1)
  if not left or not right or left>=right then M.cancel() return end
  local function selectPair(index)
    if index>=1 and index<s.count then
      manual={field=field,at=c.pos,i=index,left=time(index),right=time(index+1)}
    end
  end
  if row(6,51,25,"",false,i==1 and "disabled" or nil,24,"left","Previous interval") then
    selectPair(i-1)
  end
  if row(g.w-31,51,25,"",false,i+1==s.count and "disabled" or nil,24,"right","Next interval") then
    selectPair(i+1)
  end
  if not s.env and row(g.w-75,51,42,"All",all,"tone-tab",24,nil,"Apply to all pairs of this parameter") then all=not all end
  row(32,51,g.w-(s.env and 64 or 108),("%.3f s   -   %.3f s"):format(left,right),false,"context")
  local bottom=y+h+4
  local function presetsRow(active,apply)
    for n,p in ipairs(nativePresets) do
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
    for n,p in ipairs(nativePresets) do if shape==p[3] then active=n end end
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
      drag.index~=i or drag.at~=c.pos or drag.w~=w or drag.h~=h or drag.revision~=c.revision
      or drag.transport~=c.transport) then drag=nil end
  local stored=s.curve.keys[i].ease or linear
  local points=drag and drag.p or draft or stored
  local progress=((c.playhead or c.pos)-left)/(right-left)
  if progress<0 or progress>1 then progress=nil end
  local enabled=not (c.recording or c.cancel or c.escape)
  local preview,handle=graph.draw(g,c.ink,x,y,w,h,points,drag and drag.handle,
    c.click and enabled,c.down,progress)

  local function apply(p)
    if not enabled then return end
    local changed={}
    for index=all and 1 or i,all and s.count-1 or i do
      local key=s.curve.keys[index]
      local old=key.ease or linear
      local q=p
      if direction=="Out" then q={p[1],p[2],old[3],old[4]}
      elseif direction=="In" then q={old[1],old[2],p[3],p[4]} end
      if not same(q,old) then changed[index]=q end
    end
    if not next(changed) then return end
    c.commit(function()
      for index,q in pairs(changed) do
        local key=s.curve.keys[index]
        if same(q,linear) then key.ease=nil else key.ease=q end
      end
    end)
  end
  local function stage(p)
    if not p or not enabled then return end
    draft=p
    if automatic then apply(p) end
  end
  if handle then
    points=preview or points
    drag={handle=handle,owner=owner,field=field,epoch=c.epoch,raw=c.raw,revision=c.revision,
      index=i,at=c.pos,w=w,h=h,p=points,transport=c.transport}
  elseif drag then
    drag=nil
    if not c.down then stage(points) end
  end
  local numbers=coordinates(points)
  if row(6,bottom,g.w-12,numbers,false,"tone-tab",24,nil,"Edit X1, Y1, X2, Y2. Escape resets the draft.") and enabled then
    local ok,values=c.host.GetUserInputs("Cubic Bezier",4,"X1,Y1,X2,Y2",coordinates(points,"%.15g,%.15g,%.15g,%.15g"))
    if ok then
      local p=parse(values)
      if p then stage(p)
      else c.host.ShowMessageBox("X must be 0 to 1 and Y must be -16 to 16.","Easing",0) end
    end
  end
  local function button(index,count,dy,label,active,tip)
    local width=(g.w-12)/count
    return row(6+(index-1)*width,bottom+dy,width,label,active,"tone-tab",25,nil,tip) and enabled
  end
  if button(1,4,25,"Read",false,"Copy this pair into the editor") then draft=stored end
  if button(2,4,25,"Reverse",false,"Reverse the curve in time") then
    local p={1-points[3],1-points[4],1-points[1],1-points[2]}
    if valid(p) then stage(p)
    else c.host.ShowMessageBox("Reversing would exceed the supported Y range.","Easing",0) end
  end
  if button(3,4,25,"Save",false,"Save a named curve") then savePreset(c.host,points) end
  if button(4,4,25,"Library",false,"Choose a built-in or saved curve") then stage(choosePreset(c,points)) end
  for n,label in ipairs({"Out","Both","In"}) do
    if button(n,5,50,label,direction==label,({"First key only","Both handles","Last key only"})[n]) then direction=label end
  end
  if button(4,5,50,"Auto",automatic,"Apply edits on release or preset selection") then automatic=not automatic end
  if button(5,5,50,"Apply",not automatic,"Apply the draft to the selected interval(s)") then apply(points) end
  for n=1,4 do
    local item=presets[n]
    if button(n,4,75,item[1],same(points,item[2]),"Load "..item[1]) then stage(item[2]) end
  end
  local cols,rows=grid(g.w,g.h)
  if rows>0 then
    local user=library(c.host)
    local width=(g.w-12)/cols
    for n=1,cols*rows do
      local item=user[n] or presets[n-#user+4]
      if not item then break end
      local left=6+(n-1)%cols*width
      local y=bottom+101+((n-1)//cols)*30
      local active=same(points,item[2])
      if row(left,y,width,"",active,"tone-tab",30,nil,item[1]) and enabled then stage(item[2]) end
      c.ink("text_primary")
      graph.thumbnail(g,left+7,y+6,width-14,18,item[2])
    end
  end
end
return M
