-- SPDX-License-Identifier: Unlicense
-- @description ReaMier Effect Controls
local r=reaper
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local pointCatalog=assert(loadfile(directory.."point_effects.lua"))()
local pointByPlugin={}
for _,e in ipairs(pointCatalog) do pointByPlugin[e.plugin]=e end
local function enumValue(param,v)
  if param and param.discrete then return math.floor(v+.5) end
  return v
end
local function clamp(v,a,b) return math.max(a,math.min(v,b)) end
local function localTime(cursor,start,rate) return (cursor-start)*rate end
local function projectTime(t,start,rate) return start+t/rate end
local function defaults(kind,p)
  if kind=="Time Remap" then return 0 end
  return (kind=="Transform" and p~=2 and p~=3) and 0 or 1
end
local function catalogMenu(entries,query)
  local labels,index={},{}
  for _,group in ipairs({"Color","Blur and detail","Transform","Generate","Stylize"}) do
    local first=true
    for _,entry in ipairs(entries) do
      if entry.group==group and (group.." "..entry.name):lower():find(query,1,true) then
        if first then labels[#labels+1]=">"..group first=false end
        labels[#labels+1]=entry.name
        index[#index+1]=entry
      end
    end
    if not first then labels[#labels]="<"..labels[#labels] end
  end
  return table.concat(labels,"|"),index
end

-- Eight signed time-domain peaks or logarithmically spaced DFT measurements.
local function analyze(samples,spectrum)
  local values={}
  for band,bin in ipairs({1,2,4,8,16,32,64,100}) do
    if spectrum then
      local re,im=0,0
      for j=0,255 do
        local angle=2*math.pi*j*bin/256
        local v=samples[j+1]*(1-math.cos(2*math.pi*j/256))
        re=re+v*math.cos(angle)
        im=im+v*math.sin(angle)
      end
      values[band]=math.min(1,math.sqrt(re*re+im*im)/128)
    else
      local peak=0
      for i=(band-1)*32+1,band*32 do
        if math.abs(samples[i])>math.abs(peak) then peak=samples[i] end
      end
      values[band]=clamp(peak,-1,1)
    end
  end
  return values
end
if ...=="test" then return {catalogMenu=catalogMenu,analyze=analyze,defaults=defaults,clamp=clamp,localTime=localTime,projectTime=projectTime,
  pointByPlugin=pointByPlugin,enumValue=enumValue} end
local clipboard,drag
local folded,scroll,filter,wasDown,last={},0,"",false
local section="ReaMier.Controls"
local lastMode=r.GetExtState("ReaMier.UI","mode")
  local function defaultDock(mode)
    local stored=tonumber(r.GetExtState(section,"dock."..mode))
    if stored then return stored end
    local legacy=tonumber(r.GetExtState(section,"dock"))
    if legacy and mode~="Compositing" then return legacy end
    if not r.DockGetPosition then return 0 end
    local side=mode=="Compositing" and 1 or 3
    for i=0,15 do if r.DockGetPosition(i)==side then return i*256+1 end end
    return 0
  end
  local function panelVisible()
    local mode=r.GetExtState("ReaMier.UI","mode")
    if mode=="Audio" then return false end
    if mode~=lastMode then
      r.SetExtState(section,"dock."..lastMode,tostring(gfx.dock(-1)),true)
      lastMode=mode
      gfx.dock(defaultDock(mode))
    end
    return true
  end
  gfx.init("ReaMier Effect Controls",490,520,defaultDock(lastMode))
gfx.setfont(1,"Arial",15)
r.SetExtState("ReaMier.UI","controls","1",false)
  r.atexit(function() r.SetExtState("ReaMier.UI","controls","",false) r.SetExtState(section,"dock."..lastMode,tostring(gfx.dock(-1)),true) gfx.quit() end)
local function action(name)
  local cmd=r.NamedCommandLookup("_REAMIER_"..name)
  if cmd>0 then r.Main_OnCommand(cmd,0) end
end
local function edit(name,f)
  local proj=r.EnumProjects(-1,"")
  r.Undo_BeginBlock2(proj)
  local ok,msg=pcall(f)
  r.Undo_EndBlock2(proj,"ReaMier: "..name,-1)
  r.UpdateArrange()
  if not ok then r.ShowMessageBox(tostring(msg),"Effect Controls",0) end
end
local function loop()
  if not panelVisible() or gfx.getchar()<0 then return end
  local down=gfx.mouse_cap&1==1
  local click=down and not wasDown
  wasDown=down
  local w,h=gfx.w,gfx.h
  local function row(x,y,width,title,highlight)
    if width<1 or y<0 or y>=h then return false end
    local hover=gfx.mouse_x>=x and gfx.mouse_x<x+width and gfx.mouse_y>=y and gfx.mouse_y<y+24
    local v=hover and .32 or highlight and .23 or .15
    gfx.set(v,v+.025,v+.06,1)
    gfx.rect(x,y,width-1,23)
    gfx.set(.87,.92,1,1)
    gfx.x,gfx.y=x+5,y+3
    gfx.drawstr(title,0,x+width-3,y+23)
    return hover and click
  end
  gfx.set(.095,.106,.135,1) gfx.rect(0,0,w,h)
  if row(0,0,58,"Dock") then local d=gfx.dock(-1) gfx.dock(d~1) end
  if row(58,0,80,"FX Chain") then action("FX_CHAIN") end
  if row(138,0,w-138,filter=="" and "Find parameter..." or filter) then
    local ok,s=r.GetUserInputs("Filter",1,"Search",filter)
    if ok then filter=s:lower() scroll=0 end
  end
  local item=r.GetSelectedMediaItem(0,0)
  local track=item and r.GetMediaItemTrack(item) or r.GetSelectedTrack(0,0)
  local take=item and r.GetActiveTake(item)
  local target=take or track
  if not track or (item and not take) or select(2,r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.kind","",false))~="video" then
    row(0,28,w,"Select a Video item or track")
    gfx.update() r.defer(loop) return
  end
  local prefix=take and "TakeFX_" or "TrackFX_"
  local function fx(op,...) return r[prefix..op](target,...) end
  local _,solo=r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.solo","",false)
  local name=take and r.GetTakeName(take) or select(2,r.GetTrackName(track))
  row(0,25,w,(solo=="1" and "[VIDEO SOLO] " or "")..(take and "Take   " or "Track   ")..name,true)
  if last~=target then scroll=0 last=target end
  local start=item and r.GetMediaItemInfo_Value(item,"D_POSITION") or 0
  local rate=take and r.GetMediaItemTakeInfo_Value(take,"D_PLAYRATE") or 1
  local pos=localTime(r.GetCursorPosition(),start,rate)
  local function bakeAudio(i)
    local ok,answer=r.GetUserInputs("Bake audio in time selection",1,"Audio track number","1")
    if not ok then return end
    local number=tonumber(answer)
    local source=number and number>=1 and number%1==0 and r.GetTrack(0,number-1)
    assert(source,"Choose an existing audio track")
    local left,right=r.GetSet_LoopTimeRange(false,false,0,0,false)
    if item then left=math.max(left,start) right=math.min(right,start+r.GetMediaItemInfo_Value(item,"D_LENGTH")) end
    assert(right>left and rate>0,"Select a time range within the target")
    local fps=r.TimeMap_curFrameRate(0)
    assert(fps>0 and (right-left)*fps<=100000,"Choose a shorter time selection")
    local spectrum=fx("GetParam",i,0)>.5
    local accessor=assert(r.CreateTrackAudioAccessor(source))
    local frames={}
    local success,msg=pcall(function()
      local buffer=r.new_array(256)
      for j=0,math.ceil((right-left)*fps)-1 do
        local t=left+j/fps
        buffer.clear()
        assert(r.GetAudioAccessorSamples(accessor,24000,1,t,256,buffer)>=0,"Audio read failed")
        frames[#frames+1]={localTime(t,start,rate),analyze(buffer.table(),spectrum)}
      end
    end)
    r.DestroyAudioAccessor(accessor)
    assert(success,msg)
    for band=1,8 do
      local param=band+5
      local env
      if take then env=fx("GetEnvelope",i,param,true)
      else env=r.GetFXEnvelope(track,i,param,true) end
      assert(env,"Cannot create audio envelope")
      r.DeleteEnvelopePointRange(env,localTime(left,start,rate),localTime(right,start,rate))
      for _,frame in ipairs(frames) do
        assert(r.InsertEnvelopePoint(env,frame[1],(frame[2][band]+1)*.5,0,0,false,true))
      end
      r.Envelope_SortPoints(env)
    end
  end
  local count=fx("GetCount")
  local entries,found={},{}
  for i=0,count-1 do
    local _,label=fx("GetFXName",i,"")
    local kind=label:match("ReaMier%s+(%a+)")
    if take and label:find("ReaMier Time Remap",1,true) then kind="Time Remap" end
    local point
    if r[prefix.."GetNamedConfigParm"] then
      local ok,id=fx("GetNamedConfigParm",i,"fx_ident")
      if ok then point=pointByPlugin[id] end
    end
    if point or kind=="Time Remap" or kind=="Transform" or kind=="Opacity" or kind=="Brightness" then
      kind=point and point.name or kind
      found[kind]=true
      local guid=fx("GetFXGUID",i)
      entries[#entries+1]={index=i,key=guid,title=kind,point=point,
        params=point and #point.values or kind=="Transform" and 5 or 1}
    end
  end
  local buttons={"TRANSFORM","OPACITY","BRIGHTNESS"}
  if take then buttons[4]="TIME_REMAP" end
  buttons[#buttons+1]="POINT"
  for j,cmd in ipairs(buttons) do
    local width=w/#buttons
    local tag=cmd=="TIME_REMAP" and "Remap" or cmd=="POINT" and "More FX..." or cmd
    if row((j-1)*width,50,width,"+ "..tag) then
      if cmd~="POINT" then action("ADD_"..cmd)
      else
        local labels,index=catalogMenu(pointCatalog,"")
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local pick=gfx.showmenu("Search...|"..labels)
        local selected=index[pick-1]
        if pick==1 then
          local ok,q=r.GetUserInputs("Find effect",1,"Effect or category","")
          if ok then
            labels,index=catalogMenu(pointCatalog,q:lower())
            if #index>0 then selected=index[gfx.showmenu(labels)]
            else r.ShowMessageBox("No matching effect","Effect Controls",0) end
          end
        end
        if selected then edit("Add "..selected.name,function()
          local function add(name)
            if take then return fx("AddByName",name,-1) end
            return fx("AddByName",name,false,-1)
          end
          local i=add(selected.plugin)
          if i<0 then i=add("JS: ReaMier "..selected.name) end
          assert(i>=0,"Install ReaMier "..selected.name)
          local ok,id=fx("GetNamedConfigParm",i,"fx_ident")
          if not ok or id~=selected.plugin then
            fx("Delete",i)
            error("ReaMier could not identify the added effect")
          end
        end) end
      end
    end
  end
  scroll=math.max(0,scroll-gfx.mouse_wheel//120*50) gfx.mouse_wheel=0
  local y=76-scroll
  -- Unchanged defaults are virtual. Merely selecting a clip must not dirty the RPP.
  local fields={Transform={"Position X","Position Y","Scale X","Scale Y","Rotation"},Opacity={"Opacity"}}
  for _,kind in ipairs({"Transform","Opacity"}) do
    if not found[kind] then
      if y>=76 then row(0,y,w,kind.."   /   Default",true) end
      y=y+25
      for n,label in ipairs(fields[kind]) do
        if (kind.." "..label):lower():find(filter,1,true) then
          if y>=76 and y<h then
            row(12,y,w-120,label)
            local initial=defaults(kind,n-1)
            if row(w-108,y,108,tostring(initial),true) then
              local ok,value=r.GetUserInputs(label,1,"Value",tostring(initial))
              if ok and tonumber(value) and tonumber(value)~=initial then
                edit("Set "..label,function()
                  local plugin="JS: ReaMier "..kind
                  local i
                  if take then i=fx("AddByName",plugin,-1)
                  else i=fx("AddByName",plugin,false,-1) end
                  assert(i>=0,"Install ReaMier "..kind)
                  local _,lo,hi=fx("GetParam",i,n-1)
                  fx("SetParam",i,n-1,clamp(tonumber(value),lo,hi))
                  fx("EndParamEdit",i,n-1)
                end)
              end
            end
          end
          y=y+25
        end
      end
    end
  end
  local function draw(e)
    local i=e.index
    local enabled=fx("GetEnabled",i)
    if y>=76 then
      if row(0,y,28,"::",true) then drag={target=target,key=e.key,y=gfx.mouse_y} end
      if drag and not down and gfx.mouse_y>=y and gfx.mouse_y<y+24 and drag.target==target then
        for _,other in ipairs(entries) do
          if other.key==drag.key and other.index~=i then
            edit("Move FX",function() fx(take and "CopyToTake" or "CopyToTrack",other.index,target,i,true) end)
            drag=nil
            return true
          end
        end
      end
      if row(28,y,w-158,(folded[e.key] and "+  " or "-  ")..e.title,true) then folded[e.key]=not folded[e.key] end
      if row(w-130,y,58,enabled and "On" or "Off") then edit("Toggle FX",function() fx("SetEnabled",i,not enabled) end) end
      if row(w-72,y,72,"Options") then
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local audio=e.title=="Audio Display"
        local pick=gfx.showmenu("Open|Duplicate|Remove|Move up|Move down|Copy values|Paste values"..
          (audio and "|Bake audio (replace bands in time selection)" or ""))
        if audio and pick==8 then edit("Bake audio bands",function() bakeAudio(i) end) end
        if pick==6 then
          clipboard={kind=e.title}
          for n=1,e.params do clipboard[n]=fx("GetParam",i,n-1) end
        elseif pick==7 then
          if clipboard and clipboard.kind==e.title then
            edit("Paste values",function()
              for n,val in ipairs(clipboard) do fx("SetParam",i,n-1,val) fx("EndParamEdit",i,n-1) end
            end)
          else r.ShowMessageBox("Copy values from the same effect type first","Effect Controls",0) end
        end
        if pick==2 and e.title=="Time Remap" then return end
        if pick==1 then fx("Show",i,3)
        elseif pick==3 then edit("Remove FX",function() fx("Delete",i) end) return true
        elseif pick==2 or pick==4 or pick==5 then
          local dest=pick==2 and i+1 or pick==4 and i-1 or i+1
          if dest>=0 and (pick==2 or dest<count) then
            edit("Arrange FX",function() fx(take and "CopyToTake" or "CopyToTrack",i,target,dest,pick~=2) end)
          end
          return true
        end
      end
    end
    y=y+25
    if folded[e.key] and filter=="" then return end
    for p=0,math.min(fx("GetNumParams",i),e.params)-1 do
      local _,label=fx("GetParamName",i,p,"")
      if (e.title.." "..label):lower():find(filter,1,true) then
        if y>=76 and y<h then
          local value,lo,hi=fx("GetParam",i,p)
          local function envelope(create)
            if take then return fx("GetEnvelope",i,p,create) end
            return r.GetFXEnvelope(track,i,p,create)
          end
          local env=envelope(false)
          local idx=env and r.GetEnvelopePointByTime(env,pos+1e-8) or -1
          local function time(n)
            if not env or n<0 then return end
            local ok,t=r.GetEnvelopePoint(env,n)
            if ok then return t end
          end
          local t=time(idx)
          local here=t and math.abs(t-pos)<1e-7
          local param=e.point and e.point.values[p+1]
          if row(12,y,w-254,label) and param then
            local function put(n,v)
              fx("SetParam",i,n,v)
              fx("EndParamEdit",i,n)
            end
            local key=param.key
            local values=e.point.values
            if key:match("_r$") and values[p+3] and values[p+3].key==key:gsub("_r$","_b") then
              local function byte(n) return math.floor(fx("GetParam",i,n)*255+.5) end
              local ok,color=r.GR_SelectColor(0,r.ColorToNative(byte(p),byte(p+1),byte(p+2)))
              if ok==1 then
                local red,green,blue=r.ColorFromNative(color)
                edit("Set color",function() put(p,red/255) put(p+1,green/255) put(p+2,blue/255) end)
              end
            elseif key:match("_x$") and values[p+2] and values[p+2].key==key:gsub("_x$","_y") then
              local ok,result=r.GetUserInputs("Point",2,"X,Y",value..","..fx("GetParam",i,p+1))
              if ok then
                local x,y=result:match("^([^,]+),([^,]+)$")
                if tonumber(x) and tonumber(y) then
                  local _,low,high=fx("GetParam",i,p+1)
                  edit("Set point",function() put(p,clamp(tonumber(x),lo,hi)) put(p+1,clamp(tonumber(y),low,high)) end)
                end
              end
            end
          end
          local choices=param and param.choices or {}
          local choice=choices[enumValue(param,value)+1] or ("%.5g"):format(value)
          local reset=row(w-242,y,44,"Reset")
          if reset or row(w-198,y,86,choice,true) then
            local ok,v=true,param and param.initial or defaults(e.title,p)
            if not reset then
              if #choices>0 then
                gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
                local pick=gfx.showmenu(table.concat(choices,"|"))
                ok,v=pick>0,pick-1
              else ok,v=r.GetUserInputs(label,1,"Value",tostring(value)) end
            end
            if ok and tonumber(v) then edit("Set "..label,function()
              fx("SetParam",i,p,clamp(enumValue(param,tonumber(v)),lo,hi)) fx("EndParamEdit",i,p)
            end) end
          end
          local prev=row(w-112,y,32,"<")
          local nextKey=row(w-32,y,32,">")
          if prev or nextKey then
            local at=time(prev and (here and idx-1 or idx) or idx+1)
            if at and rate>0 then r.SetEditCurPos(projectTime(at,start,rate),true,false) end
          end
          if row(w-80,y,48,here and "- K" or "+ K",here) then
            edit("Toggle key",function()
              assert(not item or (pos>=0 and pos<=r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate),"Cursor outside item")
              assert(not env or r.CountAutomationItems(env)==0,"Edit Automation Items in Arrange")
              env=assert(envelope(true),"Envelope unavailable")
              if here then assert(r.DeleteEnvelopePointEx(env,-1,idx))
              else
                local v=r.ScaleToEnvelopeMode(r.GetEnvelopeScalingMode(env),value)
                local n=r.GetEnvelopePointByTime(env,pos+1e-8)
                local at=time(n)
                if at and math.abs(at-pos)<1e-7 then assert(r.SetEnvelopePoint(env,n,pos,v,nil,nil,nil,false))
                else assert(r.InsertEnvelopePoint(env,pos,v,0,0,false,false)) end
              end
              r.Envelope_SortPoints(env)
            end)
          end
        end
        y=y+25
      end
    end
  end
  for _,e in ipairs(entries) do if draw(e) then break end end
  if not down then drag=nil end
  scroll=math.min(scroll,math.max(0,y+scroll-h+24))
  gfx.update() r.defer(loop)
end
loop()
