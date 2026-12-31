local typeValues=dofile("../tests/host/inline_keys.lua")
-- Run the actual deferred Effect Controls loop with a scratch REAPER/gfx facade.
-- Nothing in this test drives a real REAPER process or accesses user projects.
local realLoad=loadfile
local appearance=assert(realLoad("../tools/ui_theme_tokens.lua"))()
local function rgb(rgb24)
  return {(rgb24>>16&255)/255,(rgb24>>8&255)/255,(rgb24&255)/255,1}
end
local function equalRGB(a,b)
  return a and b and a[1]==b[1] and a[2]==b[2] and a[3]==b[3] and a[4]==b[4]
end
local video=assert(realLoad("../tools/video_stack.lua"))()
local field="P_EXT:ReaMier.videoStack"
local envelopeChunk="<PARMENV 0 0 1 0.5\nACT 1 -1\nVIS 0 1 1\nARM 0\nPT 0 0.5 0\n>\n"
local trackEnvelope,takeEnvelope={fixture=true},{fixture=true}
local opacity={plugin="reamier.opacity",values={{key="value",initial=.5}}}
local transform={plugin="reamier.transform",values={
  {key="translate_x",initial=0},{key="translate_y",initial=0},
  {key="scale_x",initial=1},{key="scale_y",initial=1},{key="rotation_degrees",initial=0}}}
local initial=video.encode({video.new(opacity,"opacity-1"),video.new(transform,"transform-1")})
local animated=video.new(opacity,"opacity-1")
video.put(animated.params.value,0,.25)
video.put(animated.params.value,2,.75)
local withKeys=video.encode({animated,video.new(transform,"transform-1")})

local japanese=string.rep("外部エンベロープの長い値名",8)
local published={name="External Value Fixture",plugin="reamier.fixture_long_value",values={
  {key="value",label=japanese,initial=.35,low=0,high=1,choices={},native_curve=true}}}
local obsoleteDef={name=published.name,plugin=published.plugin,values={
  {key="value",label=japanese,initial=.35,low=0,high=1,choices={},native_curve=false}}}
local linkedValue=video.new(published,"published-1")
local bridge="{fixture-bridge}"
linkedValue.params.value.bridge=bridge
local withEnvelope=video.encode({linkedValue,video.new(opacity,"opacity-1"),video.new(transform,"transform-1")})
local toneModule=assert(realLoad("../tools/tone_curve.lua"))()
local curveDef,checkerDef
for _,d in ipairs(assert(realLoad("../tools/point_effects.lua"))()) do
  if d.plugin=="reamier.curves" then curveDef=d elseif d.plugin=="reamier.checkerboard" then checkerDef=d end
end
assert(curveDef and checkerDef)
local choiceDef={name="Choice FX",group="Color",plugin="reamier.choice_fixture",values={
  {key="mode",label="Choice mode",initial=0,low=0,high=2,discrete=true,kind="enum",choices={"Film","Video","Linear"}},
  {key="map_track",label="Choose track",initial=0,low=0,high=512,discrete=true,kind="track",choices={}},
  {key="toggle",label="Enabled",initial=0,low=0,high=1,discrete=true,kind="toggle",choices={}},
}}
local defs={[curveDef.plugin]=curveDef,[opacity.plugin]=opacity,[transform.plugin]=transform,[published.plugin]=published,
  [choiceDef.plugin]=choiceDef,[checkerDef.plugin]=checkerDef}

local function fixture(width,binding,keyFixture,takeMetadata,virtual,clipStart,clipRate,standalone)
  local merge=""
  local selected,revision,writes,begins,ends=1,200,0,0,0
  local appearanceRaw,focusFlags,session="",0,""
  local text=virtual and "" or binding=="fixed" and video.encode({video.new(checkerDef,"checkerboard-1")}) or binding=="choices" and video.encode({video.new(choiceDef,"choices")})
    or binding and withEnvelope or keyFixture and withKeys or initial
  local cursor,clock,tip=keyFixture and 1 or (clipStart or 0),0,""
  local states,scratch={[1]=text,[2]=text},{}
  local labels, labelChoice, labelWrites={[1]="",[2]=""},0,0
  local onExit
  local queued,drawn,boxes,lines,fills,rects={},{},{},{},{},{}
  local color
  local key,menu,deletes,command,guidSerial=0,0,0,7,0
  local secondary,invocations=nil,{}
  local parameterMenu,parameterMenuResult,menuChangesRevision
  local chunk,nativeWrites,queries=envelopeChunk,0,{}
  local legacyBridge=binding=="linked" or binding=="obsolete"
  local proxies,serial,fail,lastError,refuseStorage={},0,nil,nil,nil
  local snapshots={}
  local ownerSnapshots,restores={},0
  local currentUndo,previousUndo,failCall
  local function clone(data)
    if type(data)~="table" then return data end
    local result={}
    for k,v in pairs(data) do result[k]=clone(v) end
    return result
  end
  local function ownerChunk(_,_,undo)
    assert(not undo)
    local group=takeMetadata and "ITEM" or "TRACK"
    local fields={states[selected]}
    for _,p in ipairs(proxies) do
      fields[#fields+1]=p.guid
      fields[#fields+1]=tostring(p.value)
      for _,k in ipairs(p.env and p.env.points or {}) do
        for _,x in ipairs(k) do fields[#fields+1]=tostring(x) end
      end
    end
    local token="<"..group.." fixture\n"..table.concat(fields,"|").."\n>\n"
    ownerSnapshots[token]={raw=states[selected],proxies=clone(proxies)}
    return true,token
  end
  local function setOwnerChunk(_,token,undo)
    assert(not undo)
    local saved=assert(ownerSnapshots[token])
    states[selected],proxies=saved.raw,clone(saved.proxies)
    restores=restores+1
    return true
  end
  if legacyBridge then
    local env=takeMetadata and takeEnvelope or trackEnvelope
    env.points,env.items,env.active={{0,.62,0,0,false}},0,true
    proxies[1]={guid=bridge,legacy=true,env=env,active=true}
  end
  local function getProxy(index) return assert(proxies[index+1],"Unknown FX") end
  local function snapshot(env)
    local copy={}
    for i,v in ipairs(env.points) do copy[i]={table.unpack(v)} end
    return copy
  end
  local function mutate(which)
    if fail==which then fail=nil return false end
    if failCall and failCall.kind==which then
      failCall.left=failCall.left-1
      if failCall.left==0 then failCall=nil return false end
    end
    return true
  end
  local function nativeEnvelope(index,param,create)
    assert(param==0)
    local proxy=getProxy(index)
    queries[#queries+1]=takeMetadata and "take" or "track"
    if create and not proxy.env then
      assert(not proxy.legacy)
      proxy.env={points={{0,proxy.value*2,0,0,false}},active=true,items=0}
    end
    return proxy.env
  end
  local confirmed,confirmReset=false,false
  local project={}
  reaper={
    genGuid=function()
      guidSerial=guidSerial+1
      return guidSerial==1 and "materialized-fixture" or "materialized-fixture-"..guidSerial
    end,
    GetUserInputs=function() error("Unexpected native input") end,
    GetTrackStateChunk=ownerChunk, SetTrackStateChunk=setOwnerChunk,
    GetItemStateChunk=ownerChunk, SetItemStateChunk=setOwnerChunk,
    CountSelectedMediaItems=function() return takeMetadata and 1 or 0 end,
    CountSelectedTracks=function() return secondary and 2 or 1 end,
    GetSelectedMediaItem=function(_,n) if takeMetadata and (n or 0)==0 then return "item" end end,
    NamedCommandLookup=function(name) return ({_REAMIER_SHOW_EASING=104,_REAMIER_ADD_TRANSFORM=100,_REAMIER_ADD_OPACITY=101,
      _REAMIER_ADD_BRIGHTNESS=102,_REAMIER_ADD_TIME_REMAP=103})[name] or 0 end,
    Main_OnCommand=function(id) invocations[#invocations+1]=id end,
    GetMediaItemTrack=function(item) assert(item=="item") return selected end,
    GetActiveTake=function(item) assert(item=="item") return "take" end,
    GetTakeName=function(take) assert(take=="take") return "Layer fixture" end,
    GetMediaItemInfo_Value=function(_,key)
      if key=="D_POSITION" then return clipStart or 0 end
      assert(key=="D_LENGTH") return 8
    end,
    GetMediaItemTakeInfo_Value=function(_,key) assert(key=="D_PLAYRATE") return clipRate or 1 end,
    GetSetMediaItemTakeInfo_String=function(take,k,data,write)
      assert(take=="take")
      if k=="P_EXT:ReaMier.layer" then return true,takeMetadata end
      if k=="GUID" then return true,"take-guid" end
      if k==field or k=="P_EXT:ReaMier.effectLabels" then
        return reaper.GetSetMediaTrackInfo_String(selected,k,data,write)
      end
      return true,""
    end,
    GetSetMediaItemInfo_String=function(item,key,value,set)
      if key=="P_EXT:ReaMier.merge" then
        assert(item=="item")
        if set then merge=value writes=writes+1 end
        return true,merge
      end
      return true,"item-guid"
    end,
    TakeFX_GetEnvelope=function(take,i,p,create)
      assert(take=="take")
      return nativeEnvelope(i,p,create)
    end,
    GetFXEnvelope=function(track,i,p,create)
      assert(track==selected)
      return nativeEnvelope(i,p,create)
    end,
    GetEnvelopeStateChunk=function(env,_,undo)
      assert(undo==false)
      if not env.fixture then
        local id=tostring(#snapshots+1)
        snapshots[#snapshots+1]=snapshot(env)
        return true,id
      end
      assert(env==(takeMetadata and takeEnvelope or trackEnvelope))
      return true,chunk
    end,
    SetEnvelopeStateChunk=function(env,updated,undo)
      assert(undo==true)
      if not env.fixture then
        env.points=assert(snapshots[tonumber(updated)])
      else
        assert(env==(takeMetadata and takeEnvelope or trackEnvelope))
        chunk,nativeWrites=updated,nativeWrites+1
      end
      return true
    end,
    CountEnvelopePoints=function(env) return #env.points end,
    CountAutomationItems=function(env) return env.items end,
    GetSetEnvelopeInfo_String=function(env,k,_,write)
      assert(k=="ACTIVE" and not write)
      return true,env.active and "1" or "0"
    end,
    GetEnvelopeScalingMode=function() return 91 end,
    ScaleToEnvelopeMode=function(mode,v) assert(mode==91) return v*2 end,
    ScaleFromEnvelopeMode=function(mode,v) assert(mode==91) return v/2 end,
    GetEnvelopePointByTime=function(env,t)
      local r=-1
      for i,v in ipairs(env.points) do if v[1]<=t then r=i-1 else break end end
      return r
    end,
    GetEnvelopePoint=function(env,index)
      local v=env.points[index+1]
      if v then return true,table.unpack(v) end
      return false
    end,
    Envelope_Evaluate=function(env,t)
      local value=env.points[1][2]
      for i,p in ipairs(env.points) do
        if p[1]<=t then
          value=p[2]
          local f=env.points[i+1]
          if f and f[1]>t and p[3]~=1 then value=p[2]+(t-p[1])/(f[1]-p[1])*(f[2]-p[2]) end
        end
      end
      return 1,value
    end,
    Envelope_SortPoints=function(env) table.sort(env.points,function(a,b)return a[1]<b[1]end) end,
    InsertEnvelopePoint=function(env,t,v,shape,tension,selected,_)
      if not mutate("insert") then return false end
      env.points[#env.points+1]={t,v,shape,tension,selected}
      return true
    end,
    SetEnvelopePoint=function(env,index,...)
      if not mutate("point") then return false end
      local point=assert(env.points[index+1])
      for j=1,5 do local v=select(j,...) if v~=nil then point[j]=v end end
      return true
    end,
    DeleteEnvelopePointEx=function(env,lane,index)
      assert(lane==-1 and #env.points>1)
      table.remove(env.points,index+1)
      return true
    end,
    UpdateItemInProject=function(item) assert(item=="item") end,
    GetSelectedTrack=function(_,n) return n==1 and secondary or selected end,
    CountTracks=function() return 2 end,
    GetTrack=function(_,n) return n+1 end,
    GetTrackName=function(track) return true,("素材 %d"):format(track) end,
    GetTrackGUID=function(track) return "track-"..track end,
    GetCursorPosition=function() return cursor end,
    SetEditCurPos=function(t) cursor=t end,
    time_precise=function() return clock end,
    TrackCtl_SetToolTip=function(label) tip=label end,
    EnumProjects=function() return project end,
    GetProjectStateChangeCount=function() return revision end,

    GetSetMediaTrackInfo_String=function(track,k,data,write)
      if k=="P_EXT:ReaMier.kind" then return true,"video" end
      if k=="P_EXT:ReaMier.effectLabels" then
        if write then labels[track],labelWrites=data,labelWrites+1 end
        return write or labels[track]~="",labels[track]
      end
      if k==field then
        if write then
          if refuseStorage and data~=states[track] then refuseStorage=false return false end
          states[track]=data revision=revision+1 writes=writes+1
        end
        return true,states[track]
      end
      return true,""
    end,
    GetExtState=function(section,k)
      if section==appearance.section then return k=="sessionPalette" and session or appearanceRaw end
      return scratch[k] or ""
    end,
    SetExtState=function(_,k,v) scratch[k]=v end,
    Undo_BeginBlock2=function(p) assert(p==project) begins=begins+1 end,
    Undo_EndBlock2=function(p,label,flags)
      assert(p==project) ends=ends+1
      previousUndo=currentUndo
      if flags~=0 then currentUndo=label end
    end,
    UpdateArrange=function() end, MarkProjectDirty=function() end,
    ShowMessageBox=function(msg,_,kind)
      if kind==4 and msg:find("Remove external envelope",1,true) then return confirmed and 6 or 7 end
      if fail=="reported" or tostring(msg):match("Append a new") or tostring(msg):match("Cannot guarantee") or tostring(msg):match("Could not") or tostring(msg):match("cannot create") or tostring(msg):match("Duplicate is unavailable") then lastError=msg return end
      error(msg)
    end,
    atexit=function(f) onExit=f end,
    defer=function(fn) queued[#queued+1]=fn end,
  }
  for _,prefix in ipairs({"TrackFX_","TakeFX_"}) do
    local function set(op,f) reaper[prefix..op]=f end
    set("GetCount",function() return #proxies end)
    set("AddByName",function(_,plugin,first,second)
      assert(plugin=="ReaMier/video_control_v1.jsfx")
      assert(prefix=="TakeFX_" and first==-1 or prefix=="TrackFX_" and first==false and second==-1)
      if not mutate("create") then return -1 end
      serial=serial+1
      proxies[#proxies+1]={guid="proxy-"..serial,value=0,active=true}
      return #proxies-1
    end)
    set("GetFXGUID",function(_,i)return getProxy(i).guid end)
    set("GetNamedConfigParm",function(_,i,k)
      assert(k=="fx_ident" and getProxy(i))
      return true,"ReaMier/video_control_v1.jsfx"
    end)
    set("SetNamedConfigParm",function() return true end)
    set("SetParam",function(_,i,k,v) assert(k==0) getProxy(i).value=v return true end)
    set("EndParamEdit",function() end)
    set("GetEnabled",function(_,i)return getProxy(i).active end)
    set("GetOffline",function(_,i)return not not getProxy(i).offline end)
    set("Delete",function(_,i)
      if not mutate("delete") then return false end
      assert(table.remove(proxies,i+1))
      deletes=deletes+1
      return true
    end)
  end
  gfx={w=width,h=600,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,
    quit=function() end,setfont=function() end,rect=function(x,y,w,h) rects[#rects+1]={x,y,w,h,color=color} end,
    set=function(...) color={...} end,update=function() end,
    clienttoscreen=function(x,y) return x,y end,
    circle=function() end,
    line=function(x1,y1,x2,y2,aa) lines[#lines+1]={x1,y1,x2,y2,aa} end,
    triangle=function(...) fills[#fills+1]={coords={...},color=color} end,
    drawstr=function(str,_,right,bottom) drawn[str]=true boxes[str]={gfx.x,gfx.y,right,bottom,_,color} end,
    getchar=function(flag) if flag==65537 then return focusFlags end local k=key key=0 return k end,
    showmenu=function(text)
      if text:find("Multiply",1,true) or text:find("Film",1,true) or text:find("Enter video index...",1,true) then
        parameterMenu=text
        if menuChangesRevision then revision=revision+1 end
        return parameterMenuResult or 0
      end
      if text:match("^Reset parameter to default") then return confirmReset and 1 or 0 end
      if text:find("Label color...",1,true) then return command end
      if text:find("Sea Foam",1,true) then return labelChoice end
      assert(text:find("Transform",1,true)) menu=menu+1 return 0
    end,
  }
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then return function(mode)
      assert(mode=="layout")
      return function(role,title)
        if standalone then assert(role=="easing" and title=="ReaMier Easing")
        else assert(role=="controls") end
        return function() return true end,function() end
      end
    end end
    if binding and path:match("point_effects%.lua$") then
      return function() return {binding=="obsolete" and obsoleteDef or binding=="choices" and choiceDef or binding=="fixed" and checkerDef or published} end
    end
    return realLoad(path,...)
  end
  if standalone then scratch.controls,scratch.scrub,scratch.guide="1","active","keep" end
  local ok,err=pcall(assert(realLoad(standalone and "../tools/easing.lua" or "../tools/effect_controls.lua")))
  loadfile=realLoad
  assert(ok,err)
  return {
    frame=function(x,y,down,k)
      gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x,y,type(down)=="number" and down or (down and 1 or 0),k or 0
      for k in pairs(drawn) do drawn[k],boxes[k]=nil,nil end
      for i=#lines,1,-1 do lines[i]=nil end
      for i=#fills,1,-1 do fills[i]=nil end
      for i=#rects,1,-1 do rects[i]=nil end
      clock=clock+.5
      local nextFrame=assert(table.remove(queued,1))
      nextFrame()
    end,
    select=function(track) selected=track end,
    setTheme=function(raw,flags,palette) appearanceRaw,focusFlags,session=raw,flags or 0,palette or "" end,
    width=function(px) gfx.w=px end,
    height=function(px) gfx.h=px end,
    wheel=function(ticks) gfx.mouse_wheel=120*ticks end,
    secondary=function(track) secondary=track end,
    invocations=invocations,exit=onExit,scratch=scratch,
    merge=function() return merge end,
    parameterMenu=function() return parameterMenu end,
    parameterMenuPick=function(pick,stale) parameterMenuResult,menuChangesRevision=pick,stale end,
    check=function(w,b,e)
      assert(writes==w and begins==b and ends==e,("writes %d undo begin %d end %d"):format(writes,begins,ends))
    end,
    scrub=function() return scratch.scrub or "" end,
    state=function(t,index) return video.decode(states[t],defs,0)[index or 1] end,
    command=function(i,y)
      command=i
      local frame=table.remove(queued,1)
      gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=265,y or 87,1
      frame()
      gfx.mouse_cap=0
      table.remove(queued,1)()
    end,
    drawn=drawn,boxes=boxes,lines=lines,fills=fills,rects=rects,menus=function() return menu end,
    cursor=function(t) if t then cursor=t end return cursor end,
    tip=function() return tip end,
    confirmReset=function() confirmReset=true end,
    native=function() return chunk,nativeWrites,queries[#queries] end,
    proxy=function(i) return proxies[i or 1] end,
    fxCount=function() return #proxies end,
    fails=function(which) fail=which end,
    failsNth=function(kind,n) failCall={kind=kind,left=n} end,
    ownerChunk=function() return select(2,ownerChunk(nil,nil,false)) end,
    restores=function() return restores end,
    undo=function() return currentUndo,previousUndo end,
    storageFails=function() refuseStorage=true end,
    error=function() return lastError end,
    revision=function() revision=revision+1 end,
    raw=function(value) if value then states[selected]=value revision=revision+1 end return states[selected] end,
    labels=function(i) return labels[i],labelWrites end,
    labelChoice=function(i) labelChoice=i end,
    loadChunk=function(value) chunk=value end,
    approve=function() confirmed=true end,deletes=function() return deletes end,
  }
end

for _,take in ipairs({false,true}) do
  local panel=fixture(280,nil,false,take and "" or nil,false,take and 4 or 0,take and 2 or 1)
  local start=take and 4 or 0
  local second=start+(take and .5 or 1)
  panel.frame(244,110,true) -- first native key at time 0
  panel.frame(244,110,false)
  local source=panel.proxy()
  source.env.points={{0,.5,0,0,false},{1,1.5,5,.2,false}}
  panel.cursor((start+second)/2)
  panel.command(1)
  local clone=assert(panel.proxy(2),"Duplicate must create an independent native curve")
  local copy=panel.state(1,2)
  assert(copy.id~="opacity-1" and copy.params.value.bridge==clone.guid and source.guid~=clone.guid)
  assert(#copy.params.value.keys==0 and #clone.env.points==2)
  for i=1,2 do for j=1,4 do assert(source.env.points[i][j]==clone.env.points[i][j]) end end
  clone.env.points[2][2]=.8
  assert(source.env.points[2][2]==1.5)
  panel.check(2,2,2)
end

do
  local panel=fixture(280)
  -- A second, static Opacity is the clipboard target.
  local raw=video.decode(panel.raw(),defs,0)
  raw[1].params.value.base=.25
  local target=video.new(opacity,"paste-target")
  target.params.value.base=.35
  table.insert(raw,2,target)
  panel.raw(video.encode(raw))
  panel.frame(244,110,true)
  panel.frame(244,110,false)
  panel.proxy().env.points={{0,.5,0,0,false},{1,1.5,0,0,false}}
  panel.cursor(.5)
  panel.command(5)
  panel.command(6,131)
  assert(panel.state(1,2).params.value.base==.5,"Copy values must use the curve, not the static fallback")
  -- Distinguish .5 (live) from the stored source's .25 and target .35.
  panel.proxy().env.points[1][2]=0
  panel.cursor(.25)
  panel.command(5)
  panel.command(6,131)
  assert(panel.state(1,2).params.value.base==.1875)
  panel.check(3,3,3)
end

for _,failure in ipairs({"automation","insert","storage"}) do
  local panel=fixture(280)
  panel.frame(244,110,true)
  panel.frame(244,110,false)
  local before=panel.raw()
  local original=panel.proxy()
  original.env.points={{0,.5,0,0,false},{1,1.5,0,0,false}}
  if failure=="automation" then original.env.items=1
  elseif failure=="storage" then panel.storageFails()
  else panel.fails("insert") end
  panel.command(1)
  assert(panel.error() and panel.raw()==before and panel.fxCount()==1 and panel.proxy()==original)
  assert(original.env.points[2][2]==1.5)
end
print("Native effect duplication clones independent envelope points, shape and tension; Copy values evaluates the cursor; failures roll back")

for _,virtual in ipairs({false,true}) do
  local panel=fixture(255,nil,false,nil,virtual)
  local header=virtual and "Transform   /   Default" or "Transform"
  assert(panel.drawn[header] and panel.drawn["Scale X"])
  if not virtual then
    panel.frame(12,131,true) -- the Transform effect is collapsed before filtering
    panel.frame(12,131,false)
    assert(not panel.drawn["Position X"])
  end
  panel.frame(60,12,true)
  panel.frame(60,12,false,string.byte("P"))
  panel.frame(60,12,false,string.byte("o"))
  panel.frame(60,12,false,string.byte("s"))
  assert(panel.drawn[header] and panel.drawn["Position X"] and panel.drawn["Position Y"])
  assert(not panel.drawn["Scale X"] and not panel.drawn["Rotation"] and not panel.drawn["Opacity"])
  panel.check(0,0,0)
  panel.frame(60,12,false,13)
  assert(panel.drawn["Position X"]) -- Enter releases focus without changing the result.
  panel.frame(60,12,false,string.byte("z"))
  assert(panel.drawn["Position Y"])
  panel.frame(60,12,true)
  panel.frame(60,12,false,string.byte("z"))
  assert(panel.drawn["No matching parameters"] and not panel.drawn[header])
  panel.frame(60,12,false,8)
  assert(panel.drawn["Position Y"])
  panel.frame(60,12,false,27)
  assert(not panel.drawn["No matching parameters"] and panel.drawn["Opacity"])
  assert(virtual or not panel.drawn["Position X"],"clearing restores original collapsed state")
  panel.frame(60,12,true)
  panel.frame(60,12,false,string.byte("%"))
  assert(panel.drawn["No matching parameters"],"literal search, never a Lua pattern")
  panel.frame(203,12,true)
  panel.frame(203,12,false)
  assert(not panel.drawn["No matching parameters"])
  panel.check(0,0,0)
end
print("Inline search displays only matching parameter rows and their parent, restores folded state and creates no edits")

do
  local panel=fixture(280,"linked")
  panel.frame(65,12,true)
  panel.frame(65,12,false,(string.byte("u")<<24)|utf8.codepoint("外"))
  assert(panel.drawn["External Value Fixture"] and panel.drawn[japanese] and not panel.drawn["Opacity"])
  panel.frame(65,12,false,8)
  assert(panel.drawn["Opacity"],"Backspace removes one full UTF-8 character")
end

for _,width in ipairs({220,255,530}) do
  local f=fixture(width)
  f.secondary(2)
  f.frame(40,55,true)
  assert(f.drawn["Find effect..."] and not f.drawn["Time Remap   /   Basic / Time"])
  f.frame(40,55,false,1685026670)
  f.frame(40,55,false,13)
  assert(#f.invocations==1 and f.invocations[1]==101,"catalog routes to the established multi-selection action")
  f.check(0,0,0)
  f.frame(40,55,true)
  f.frame(40,55,false)
  f.secondary(3)
  f.frame(40,55,false,13)
  assert(#f.invocations==1,"secondary selection changed; cannot add to a new owner")
  f.check(0,0,0)
end
do
  local take=fixture(255,nil,false,"")
  take.frame(40,55,true)
  assert(take.drawn["Time Remap   /   Basic / Time"])
  take.frame(40,55,false)
  local b=assert(take.boxes["Time Remap   /   Basic / Time"])
  take.frame(b[1]+4,b[2]+1,true)
  assert(take.invocations[1]==103)
  take.check(0,0,0)
end
print("Add Effect stays inline across 220/255/530, selects via keyboard or pointer, rejects stale scopes, preserves native action routing")

for _,width in ipairs({220,255,530}) do
  local f=fixture(width,"choices")
  local input=width<270 and "Input" or "Effect input"
  assert(f.drawn["Film"] and f.drawn[input] and f.drawn["[ ] Off"])
  local function at(title)
    local b=assert(f.boxes[title],title)
    local x,y=b[1]+3,b[2]+3
    local triangle
    for _,t in ipairs(f.fills) do
      -- The triangle lies to the right of the clipping edge, within the same row.
      if math.abs(t.coords[1]-b[3]-6*(width<270 and width/270 or 1))<1e-8 and math.abs(t.coords[2]-y)<8 then triangle=t break end
    end
    assert(triangle~=nil,"choice has its own arrow gutter")
    return triangle.coords[5],y
  end
  local x,y=at("Film")
  f.parameterMenuPick(1)
  f.frame(x,y,true)
  assert(f.parameterMenu()=="!Film|Video|Linear")
  f.check(0,0,0) -- selecting the checked choice is a no-op
  f.frame(x,y,false)
  f.parameterMenuPick(2,true)
  f.frame(x,y,true)
  f.check(0,0,0) -- changed project revision while native menu open
  f.frame(x,y,false)
  f.parameterMenuPick(2)
  f.frame(x,y,true)
  f.frame(x,y,false)
  assert(f.drawn["Video"] and f.state(1).params.mode.base==1)
  f.check(1,1,1)
  x,y=at(input)
  f.parameterMenuPick(3)
  f.frame(x,y,true)
  f.frame(x,y,false)
  assert(f.parameterMenu():find("!0  Effect input",1,true) and f.drawn["素材 2"] and f.state(1).params.map_track.target=="track-2")
  f.check(2,2,2)
  local b=f.boxes["[ ] Off"]
  f.frame(b[1]+2,b[2]+2,true)
  f.frame(b[1]+2,b[2]+2,false)
  assert(f.drawn["[x] On"] and f.state(1).params.toggle.base==1)
  f.check(3,3,3)
end
print("Enum and track arrow hits, checked current choice, cancellation/no-op, stale-menu protection, track GUID, and unmodified toggle path passed")

-- The panel remains authoritative even when the native capture path runs
-- between deferred ticks. The appended step is unmodified per physical pixel.
do
  local p=fixture(240)
  local sent,accept={},true
  reaper.ReaMier_ViewerScrub=function(wire) sent[#sent+1]=wire return accept end
  p.frame(150,96,true)
  p.frame(166,96,5) -- Ctrl affects the anchor value only.
  assert(#sent==1 and p.scrub()=="","continuous drag must use direct input")
  local value,x,step=sent[1]:match("opacity value (%S+) (%S+) (%S+)$")
  assert(x=="166" and math.abs(tonumber(step)-.004*270/240)<1e-10)
  assert(math.abs(tonumber(value)-(.5+16*.0004*270/240))<1e-10)
  p.frame(166,96,5)
  assert(sent[2]==sent[1],"stationary drag must renew its heartbeat")
  p.frame(166,96,true,27)
  assert(sent[3]=="" and p.scrub()=="","escape must revoke native input")
  p.frame(166,96,false)
  p.check(0,0,0)
  accept=false
  p.frame(150,96,true)
  p.frame(166,96,true)
  assert(p.scrub():match("opacity value %S+$"),"rejected direct input needs the legacy wire")
  accept=true
  p.frame(167,96,true)
  assert(p.scrub()=="","recovered input must clear the legacy wire")
  p.frame(167,96,false)
  assert(sent[#sent]=="" and p.scrub()=="")
  local count=#sent
  p.frame(150,96,64)
  p.frame(166,96,64)
  assert(#sent==count and p.scrub()~="","middle-drag ladder must keep its own steps")
  local oldPulse=reaper.GetExtState("ReaMier.Controls","scrubPulse")
  p.frame(166,96,64)
  assert(oldPulse~="" and oldPulse~=reaper.GetExtState("ReaMier.Controls","scrubPulse"),
    "A stationary ladder needs a heartbeat from the panel")
  p.frame(166,96,64,27)
  assert(reaper.GetExtState("ReaMier.Controls","scrubPulse")=="")
  p.frame(166,96,false)
  p.frame(150,96,true)
  p.frame(166,96,true)
  assert(sent[#sent]~="")
  p.select(2)
  p.frame(166,96,true)
  assert(sent[#sent]=="" and p.scrub()=="","selection change must revoke native input")
  p.frame(166,96,false)
  p.check(1,1,1)
end

local narrow=fixture(280)
assert(narrow.drawn["Track   素材 1"] and narrow.drawn["+ Add effect..."])
narrow.frame(40,55,true)
assert(narrow.drawn["Find effect..."] and narrow.drawn["Transform   /   Basic"],"the narrow add catalog is reachable")
narrow.frame(0,0,false,27)
narrow.frame(0,0,false)
-- First effect header y=76; label and value both begin y=99 in a narrow dock.
narrow.frame(167,110,true)
narrow.frame(185,110,true)
assert(narrow.scrub():match("200 track track%-1 track%-1 opacity%-1 reamier%.opacity value "))
narrow.check(0,0,0)
narrow.frame(187,110,false)
assert(narrow.scrub()=="" and narrow.state(1).params.value.base>.5)
narrow.check(1,1,1)
-- Cancel a second preview while pressed and then release. No persistent mutation.
narrow.frame(169,110,true)
narrow.frame(153,110,true)
assert(narrow.scrub()~="")
narrow.frame(153,110,true,27)
narrow.frame(153,110,false)
assert(narrow.scrub()=="")
narrow.check(1,1,1)
-- A collapse below the minimum cancels; growing again cannot release stale input.
narrow.frame(170,110,true)
narrow.frame(151,110,true)
assert(narrow.scrub()~="")
narrow.width(180)
narrow.frame(151,110,true)
assert(narrow.scrub()=="" and narrow.drawn["Widen Effect Controls"])
narrow.width(280)
narrow.frame(151,110,false)
narrow.check(1,1,1)
-- Changing the selected track during a drag cannot commit to either target.
narrow.frame(170,110,true)
narrow.frame(151,110,true)
assert(narrow.scrub()~="")
narrow.select(2)
narrow.frame(151,110,false)
assert(narrow.scrub()=="" and narrow.state(2).params.value.base==.5)
narrow.check(1,1,1)
-- Diamond belongs to its own hit region and records a key without editing the value.
narrow.frame(244,110,true)
assert(#narrow.state(2).params.value.keys==0 and narrow.state(2).params.value.bridge~="-")
assert(narrow.fxCount()==1 and #narrow.proxy().env.points==1 and narrow.proxy().env.points[1][2]==1)
narrow.check(2,2,2)
narrow.frame(0,0,false)
-- Resting wide layout uses a single row. Click then keyboard edit and confirm once.
local wide=fixture(490)
wide.frame(320,107,true)
wide.frame(320,107,false)
wide.frame(320,107,false,string.byte("0"))
wide.frame(320,107,false,string.byte("."))
wide.frame(320,107,false,string.byte("2"))
wide.check(0,0,0)
wide.frame(320,107,false,13)
assert(wide.state(1).params.value.base==.2)
wide.check(1,1,1)
print("Effect Controls narrow/wide pointer paths: preview, commit, cancel, stale target, key, menu and inline typing passed")

-- Missing supported receivers remain read-only; stale ineligible references
-- are invisible to the panel and do not claim the native host FX.
for _,width in ipairs({240,255,280,359,360}) do
  local missing=fixture(width,"missing")
  assert(missing.drawn.Lost and not missing.drawn.Unlink and not missing.drawn.Link and not missing.drawn.Pub)
  local label=assert(missing.boxes[japanese],"long label has its own clipped row")
  local route=assert(missing.boxes[width<280 and "Missing env." or "Envelope missing"])
  local fallback=assert(missing.boxes[width<280 and "Fallback: 0.35" or "Internal fallback: 0.35"])
  assert(label[3]<=width and utf8.len(japanese)*10>label[3]-label[1])
  assert(route[2]>label[2] and route[3]<fallback[1] and route[2]==fallback[2] and fallback[3]<=width)
  missing.frame(fallback[1]+1,fallback[2]+1,true)
  missing.frame(fallback[1]+1,fallback[2]+1,false)
  missing.frame(fallback[1]+1,fallback[2]+1,false,string.byte("1"))
  missing.frame(fallback[1]+1,fallback[2]+1,false,13)
  missing.check(0,0,0)
  assert(missing.scrub()=="" and missing.state(1).params.value.bridge==bridge)
  local old=fixture(width,"obsolete")
  assert(old.drawn["0.35"] and not old.drawn["0.31"] and not old.drawn.Lost and not old.drawn.Unlink)
  assert(old.state(1).params.value.bridge==bridge and old.fxCount()==1 and select(3,old.native())==nil)
  old.check(0,0,0)
end
print("Obsolete controls ignore native FX without writing on display; missing eligible curves stay read-only")
-- Check all three separate key targets including exact shared x boundaries.
-- The same assertions catch a reintroduction of font glyphs via the draw call log.
for _,width in ipairs({220,240,255,280,300,359,360,490}) do
  local keys=fixture(width,nil,true)
  local logical=math.max(width,270)
  local scale=width/logical
  local k=logical<360 and 20 or 24
  local x=logical-(logical<360 and 66 or 80)
  local y=110*scale
  local function edge(px) return math.ceil(px*scale) end
  local function lineFrom(xx,yy)
    for _,line in ipairs(keys.lines) do
      if math.abs(line[1]-xx*scale)<1e-9 and math.abs(line[2]-yy*scale)<1e-9 and line[5]==1 then return true end
    end
  end
  assert(lineFrom(x+k//2+7,106) and lineFrom(x+k+k//2-4,110) and lineFrom(x+2*k+k//2-7,106),"missing key graphics")
  assert(not keys.drawn["◆"] and not keys.drawn["◇"] and not keys.drawn["›"] and not keys.drawn["⌄"])
  keys.frame(edge(x+k)-1,y,true)
  assert(keys.cursor()==0)
  keys.check(0,0,0)
  keys.frame(edge(x+k)-1,y,false)
  local filled=assert(keys.fills[1],"present key has a filled diamond")
  assert(filled.color[3]==1 and filled.color[1]<.65 and math.abs(filled.coords[1]-(x+k+k//2-4)*scale)<1e-9)
  keys.frame(edge(x+k)-1,y,false)
  assert(keys.tip()=="Previous keyframe")
  keys.cursor(1)
  keys.frame(edge(x+2*k),y,true)
  assert(keys.cursor()==2)
  keys.check(0,0,0)
  keys.frame(edge(x+2*k),y,false)
  keys.cursor(1)
  keys.frame(edge(x+k),y,true)
  assert(keys.cursor()==1 and #keys.proxy().env.points==3 and #keys.state(1).params.value.keys==0)
  keys.check(1,1,1)
  keys.frame(edge(x+k),y,false)
  assert(keys.tip()=="")
  keys.frame(edge(x+2*k)-1,y,true)
  assert(keys.cursor()==1 and #keys.proxy().env.points==2 and #keys.state(1).params.value.keys==0)
  keys.check(1,2,2)
  keys.frame(0,0,false)
  -- Gap keeps a click just to the left of the key group from starting a value edit.
  keys.frame(edge(x)-1,y,true)
  keys.frame(edge(x-12),y,true)
  assert(keys.scrub()=="")
  keys.frame(edge(x-12),y,false)
  keys.check(1,2,2)
  assert(math.abs(keys.boxes["Transform"][2]-124*scale)<1e-9,"unexpected parameter row pitch")
end
print("Vector disclosure and key graphics, tooltip, independent hit boundaries and compact pitch passed")

-- Badge is taken from the selected Solid's typed host record, not its name.
local function swatch(panel,x,y,w,h)
  for _,rect in ipairs(panel.rects) do
    if rect[1]==x and rect[2]==y and rect[3]==w and rect[4]==h then return rect.color end
  end
end
local black=fixture(280,nil,false,'{"kind":"solid","rgb":0}')
assert(black.drawn["Solid   Layer fixture"])
local color=assert(swatch(black,9,32,14,10))
assert(color[1]==0 and color[2]==0 and color[3]==0 and color[4]==1)
local outline=assert(swatch(black,8,31,16,12))
assert(equalRGB(outline,rgb(appearance.palette.dark.line_control)))
black.check(0,0,0)
local orange=fixture(490,nil,false,'{"kind":"solid","rgb":16744448}')
assert(orange.drawn["Solid   Layer fixture"])
color=assert(swatch(orange,9,32,14,10))
assert(color[1]==1 and color[2]==128/255 and color[3]==0)
orange.check(0,0,0)
for _,metadata in ipairs({
  "",'{"kind":"adjustment","rgb":0}','{"kind":"solid","rgb":16777216}',
  '{"kind":"solid","rgb":-1}','{"kind":"solid","rgb":00000000}',
  '{"kind":"solid","rgb":"0"}','{"other":{"kind":"solid","rgb":0}}',
}) do
  local invalid=fixture(220,nil,false,metadata)
  assert(invalid.drawn["Take   Layer fixture"] and not swatch(invalid,8,31,16,12))
  invalid.check(0,0,0)
end
print("Solid swatch reads typed selected-take color, preserves dark outline and ignores malformed metadata")

for _,width in ipairs({220,255,530}) do
  local p=fixture(width,"choices",false,'{"kind":"solid","rgb":16744448}')
  local scale=width<270 and width/270 or 1
  local function point(x,y) return math.ceil(x*scale),math.ceil(y*scale) end
  local function paint(x,y,w,h)
    local xx,yy=point(x,y)
    local lastX,lastY=point(x+w,y+h)
    return swatch(p,xx,yy,lastX-xx,lastY-yy)
  end
  local callout=rgb(0xff8000)
  local before=p.raw()
  local labelBox,enumBox
  for _,name in ipairs({"dark","light"}) do
    p.setTheme("1:"..name,7)
    p.frame(0,0,false)
    local palette=appearance.palette[name]
    assert(equalRGB(paint(0,0,width<270 and 270 or width,2),rgb(palette.state_focus)))
    assert(equalRGB(paint(9,32,14,10),callout),"profile changed the actual Solid swatch")
    local currentLabel=p.boxes["Choice mode"]
    local currentEnum=p.boxes.Film
    assert(equalRGB(currentLabel[6],rgb(palette.text_primary)))
    assert(equalRGB(currentEnum[6],rgb(palette.accent_action)))
    if labelBox then
      for j=1,5 do
        assert(currentLabel[j]==labelBox[j] and currentEnum[j]==enumBox[j],"theme changed layout or clipping")
      end
    end
    labelBox,enumBox=currentLabel,currentEnum
    assert(p.raw()==before)
    p.check(0,0,0)
  end
  local v=fixture(width)
  local val=assert(v.boxes["0.5"])
  local x,y=val[1]+2,val[2]+2
  v.frame(x,y,true) v.frame(x,y,false)
  v.setTheme("1:light",7) v.frame(x,y,false)
  local edit=assert(v.boxes["0.5|"])
  assert(equalRGB(edit[6],rgb(appearance.palette.light.accent_action)),"theme lost inline numeric edit")
  v.frame(x,y,false,27)
  v.check(0,0,0)
end
print("Inspector Dark/Light focus, actual swatch color, choice ink, layout, and in-progress numeric edit preserved at 220/255/530")

do
  local live=fixture(530,"choices")
  local before=live.raw()
  live.setTheme("1:follow",7,"2:3c3c3c3c3c3c757575"..string.rep("101010",13)..
    "ffffff000000cccccc"..string.rep("a0a0a0",6).."000000000005")
  live.frame(-1,-1,false)
  assert(equalRGB(live.boxes["Choice FX"][6],rgb(0xffffff)),"Header must pair with the inactive Docker face")
  assert(equalRGB(live.boxes["Choice mode"][6],rgb(0x101010)),"Body must use its own ink")
  assert(live.raw()==before)
  live.check(0,0,0)
end


do
  local narrow=fixture(280)
  assert(not narrow.drawn.Fx and not narrow.drawn.On and not narrow.drawn.Off)
  assert(not narrow.drawn.Link and not narrow.drawn.Pub)
  assert(narrow.state(1).enabled)
  narrow.frame(45,87,true)
  assert(not narrow.state(1).enabled)
  narrow.check(1,1,1)
  narrow.frame(45,87,false)
  narrow.frame(28,87,true)
  assert(narrow.state(1).enabled)
  narrow.check(2,2,2)
  narrow.frame(125,106,false)
  narrow.frame(125,106,true) -- No native envelope: left click does not publish.
  narrow.check(2,2,2)
  assert(select(2,narrow.native())==0)
  narrow.frame(125,106,false)
  narrow.frame(160,110,true)
  narrow.frame(173,110,true)
  assert(narrow.scrub()~="")
  narrow.frame(173,110,false)
  narrow.check(3,3,3)
  assert(narrow.state(1).params.value.base>.5)
  narrow.frame(172,110,2)
  narrow.frame(172,110,0)
  narrow.check(3,3,3)
  narrow.confirmReset()
  narrow.frame(172,110,66) -- Right+MMB cannot open the reset menu.
  narrow.frame(172,110,0)
  narrow.check(3,3,3)
  narrow.frame(172,110,2)
  narrow.frame(172,110,2)
  narrow.frame(172,110,0)
  narrow.check(4,4,4)
  assert(narrow.state(1).params.value.base==1) -- widget's catalog default (not fixture baseline).
end

for _,isTake in ipairs({false,true}) do
  local graph=fixture(280,"linked",false,isTake and "" or nil)
  local original=graph.native()
  graph.frame(130,107,true)
  local change,writes,scope=graph.native()
  assert(change==original:gsub("VIS 0","VIS 1") and writes==1 and scope==(isTake and "take" or "track"))
  graph.check(0,1,1)
  graph.frame(130,107,false)
  graph.frame(130,107,true)
  assert(graph.native()==original and select(2,graph.native())==2)
  graph.check(0,2,2)
  graph.frame(130,107,false)
  graph.loadChunk(original:gsub("VIS 0", "VIS 4"))
  graph.frame(130,107,true)
  assert(select(2,graph.native())==2)
  graph.check(0,2,2)
end
local malformed=fixture(280,"missing")
malformed.frame(259,107,true)
malformed.check(0,0,0)
assert(select(2,malformed.native())==0)
local flip=assert(realLoad("../tools/effect_controls.lua"))("test").flipEnvelopeVisibility
local nested=envelopeChunk:gsub("PT 0", "<AI\r\nVIS 0 1 1\r\n>\r\nPT 0")
local visible,on=flip(nested)
assert(on and visible==nested:gsub("VIS 0","VIS 1",1))
local hidden,off=flip(visible)
assert(not off and hidden==nested)
assert(not flip(envelopeChunk:gsub("VIS 0 1 1","VIS 0 1 1\nVIS 1 1 1")))
assert(not flip(envelopeChunk:gsub("<PARMENV","<VOLENV")))
assert(not flip(envelopeChunk:gsub("ACT 1 %-1","ACT 1 -1\nVIS")))
assert(not flip(envelopeChunk:sub(1,-3)))
print("Fx checkbox, right-click reset, strict read-only envelope scope and independent visibility toggles passed")

-- Real REAPER host semantics mocked here: creating a native envelope introduces
-- a t=0 point, last-point deletion removes the envelope, TakeFX time differs.
local function tap(panel,x,y,button)
  panel.frame(x,y,button or true)
  panel.frame(x,y,false)
end
local function typeValue(panel,x,y,text)
  tap(panel,x,y)
  for i=1,#text do panel.frame(x,y,false,text:byte(i)) end
  panel.frame(x,y,false,13)
end
local function near(a,b) return math.abs(a-b)<1e-10 end
for _,take in ipairs({false,true}) do
  local panel=fixture(490,nil,false,take and "" or nil,false,take and 4 or nil,take and 2 or nil)
  local curveX,keyX,y=330,446,110
  local at=take and 4.375 or 1.375
  local localAt=take and .75 or at
  panel.cursor(at)
  typeValue(panel,curveX,y,"0.65")
  assert(panel.fxCount()==0 and panel.state(1).params.value.base==.65)
  panel.check(1,1,1)
  tap(panel,keyX,y)
  assert(panel.fxCount()==1 and #panel.proxy().env.points==1)
  local env=panel.proxy().env
  local originalGUID=panel.proxy().guid
  assert(near(env.points[1][1],localAt) and near(env.points[1][2],1.3),"implicit zero was not reused")
  assert(panel.state(1).params.value.bridge==originalGUID and #panel.state(1).params.value.keys==0)
  panel.check(2,2,2)
  -- Simulate editing the native envelope in Arrange, including original hard
  -- selection and interpolation metadata. Panel must read .30, never .65.
  env.points[1]={localAt,.6,5,-.25,true}
  panel.revision()
  panel.frame(0,0,false)
  assert(panel.drawn["0.3"] and not panel.drawn["0.65"])
  typeValue(panel,curveX,y,"0.3")
  panel.check(2,2,2) -- equal value is not an edit
  typeValue(panel,curveX,y,"0.45")
  assert(#env.points==1 and near(env.points[1][2],.9) and env.points[1][3]==5
    and env.points[1][4]==-.25 and env.points[1][5]==true and panel.fxCount()==1)
  panel.check(2,3,3)
  -- At a non-key, typing and Reset write to this same native curve.
  panel.cursor(at+.5)
  typeValue(panel,curveX,y,"0.75")
  assert(#env.points==2 and near(env.points[2][1],localAt+(take and 1 or .5)))
  panel.confirmReset()
  tap(panel,curveX,y,2)
  assert(#env.points==2 and near(env.points[2][2],2) and panel.proxy().guid==originalGUID)
  panel.check(2,5,5)
  tap(panel,427,y)
  assert(near(panel.cursor(),at))
  tap(panel,465,y)
  assert(near(panel.cursor(),at+.5))
  -- Left and middle drags preview only while held; Escape/stale cancel.
  panel.frame(curveX,y,true) panel.frame(curveX-20,y,true)
  assert(#env.points==2 and near(env.points[2][2],2) and panel.scrub()~="")
  panel.frame(curveX-20,y,true,27) panel.frame(curveX-20,y,false)
  assert(panel.scrub()=="" and near(env.points[2][2],2))
  panel.frame(curveX,y,64) panel.frame(curveX-12,y,64)
  assert(near(env.points[2][2],2) and panel.scrub()~="")
  panel.revision()
  panel.frame(curveX-12,y,0)
  assert(panel.scrub()=="" and near(env.points[2][2],2))
  panel.frame(curveX,y,64) panel.frame(curveX-12,y,64)
  panel.frame(curveX-12,y,0)
  assert(env.points[2][2]<2)
  panel.check(2,6,6)
  local value=env.points[2][2]/2
  env.items=1 panel.revision()
  panel.frame(0,0,false)
  assert(panel.drawn["Edit items in Arrange"])
  tap(panel,keyX,y)
  assert(#env.points==2)
  panel.check(2,6,6)
  env.items=0
  env.active=false panel.revision()
  panel.frame(0,0,false)
  assert(panel.drawn["Envelope inactive"] and not panel.drawn[("%.5g"):format(value)])
  typeValue(panel,curveX,y,"0.2")
  panel.check(2,6,6)
  env.active=true
  panel.proxy().offline=true panel.revision()
  panel.frame(0,0,false)
  assert(panel.drawn["Envelope inactive"])
  panel.proxy().offline=false
  panel.revision()
  panel.frame(0,0,false)
  tap(panel,keyX,y)
  assert(#env.points==1 and panel.proxy().guid==originalGUID)
  panel.check(2,7,7)
  panel.cursor(at)
  panel.fails("delete")
  tap(panel,keyX,y)
  assert(panel.error() and panel.state(1).params.value.bridge==originalGUID and #env.points==1 and panel.fxCount()==1)
  tap(panel,keyX,y)
  assert(panel.fxCount()==0 and panel.state(1).params.value.bridge=="-" and near(panel.state(1).params.value.base,.45))
end

local legacy=fixture(490,nil,true)
local old=legacy.raw()
legacy.fails("insert")
tap(legacy,446,110)
assert(legacy.fxCount()==0 and legacy.raw()==old and legacy.error())
legacy.storageFails()
tap(legacy,446,110)
assert(legacy.fxCount()==0 and legacy.raw()==old)
-- Editing at a nonkey is also an explicit edit of a legacy curve.
typeValue(legacy,330,110,"0.75")
assert(legacy.fxCount()==1 and #legacy.proxy().env.points==3)
local points=legacy.proxy().env.points
assert(points[1][1]==0 and near(points[1][2],.5) and points[2][1]==1 and near(points[2][2],1.5)
  and points[3][1]==2 and near(points[3][2],1.5))
local owned=legacy.proxy()
local old=legacy.raw()
legacy.fails("point")
typeValue(legacy,330,110,"0.80")
assert(legacy.raw()==old and legacy.proxy()==owned and near(owned.env.points[2][2],1.5))
owned.env=nil -- User deleted the curve in Arrange, leaving only the proxy.
legacy.revision()
legacy.frame(0,0,false)
assert(legacy.drawn["Envelope missing"])
typeValue(legacy,330,110,"0.2")
assert(legacy.proxy()==owned and legacy.raw()==old)

-- Clicking a virtual default's diamond creates an owning effect and its curve
-- in one edit. Selecting and drawing it alone is still sterile.
local virtual=fixture(490,nil,false,nil,true)
virtual.cursor(2)
virtual.frame(0,0,false)
assert(virtual.raw()=="" and virtual.fxCount()==0)
tap(virtual,446,106)
assert(virtual.fxCount()==1 and #virtual.proxy().env.points==1 and virtual.proxy().env.points[1][1]==2)
virtual.check(1,1,1)
print("Unified native scalar curves: track/take, first key, Arrange edits, typed/Reset/MMB, migration and rollback passed")

-- Effect checkbox uses a drawn square/check and a separate width; label colors
-- alter presentation only and stay with the effect ID on its owning target.
do
  local panel=fixture(255)
  local logical,scale=270,255/270
  local function clickAt(x,y) return math.ceil(x*scale), math.ceil(y*scale) end
  local function paint(x,y,w,h)
    local xx,yy=clickAt(x,y)
    return swatch(panel,xx,yy,math.ceil((x+w)*scale)-xx,math.ceil((y+h)*scale)-yy)
  end
  local function logicalTap(x,y)
    local xx,yy=clickAt(x,y)
    tap(panel,xx,yy)
  end
  local function hover(x,y)
    local xx,yy=clickAt(x,y)
    panel.frame(xx,yy,false) panel.frame(xx,yy,false)
  end
  local raw=panel.raw()
  local header=assert(paint(0,76,logical,22),"missing darker effect header")
  assert(header[1]<.125 and header[2]<.137 and header[3]<.153)
  local checkbox=assert(paint(31,81,13,13),"missing drawn checkbox")
  assert(checkbox[3]>checkbox[1] and not panel.drawn.Fx)
  hover(37,86)
  assert(panel.tip()=="Bypass effect")
  logicalTap(37,86)
  assert(not panel.state(1).enabled and not panel.drawn.Fx)
  hover(37,86)
  assert(panel.tip()=="Enable effect")
  panel.labelChoice(9) -- None + eight colors = Blue.
  logicalTap(255,86)
  assert(panel.labels(1)=="EL1|private:opacity-1=8" and panel.labels(2)=="")
  local sw=assert(paint(54,83,8,8),"missing swatch from persisted color")
  local tint=assert(paint(0,99,logical,22),"missing low-saturation group tint")
  assert(sw[1]==0x66/255 and sw[2]==0x8b/255 and sw[3]==0xcc/255 and tint[3]>.153 and tint[3]<.192)
  local changed=panel.raw()
  assert(changed==raw:gsub("reamier.opacity 1","reamier.opacity 0"))
  logicalTap(255,86)
  assert(select(2,panel.labels(1))==1 and panel.raw()==changed) -- No-op leaves Undo alone.
  panel.check(1,2,2)
  panel.select(2)
  panel.frame(0,0,false)
  assert(not paint(54,83,8,8))
  panel.select(1)
  panel.frame(0,0,false)
  assert(paint(54,83,8,8))
  panel.labelChoice(1)
  logicalTap(255,86)
  assert(panel.labels(1)=="" and not paint(54,83,8,8) and panel.raw()==changed)
  panel.check(1,3,3)
end

-- An ineligible historical binding never replaces the value of its local
-- parameter. Normal compact labels expose full text even if clipped.
for _,width in ipairs({240,255,300}) do
  local panel=fixture(width,"obsolete")
  local label=assert(panel.boxes[japanese],"normal long label missing")
  local value=assert(panel.boxes["0.35"],"normal value missing")
  assert(label[2]==value[2] and label[3]<value[1] and utf8.len(japanese)*10>label[3]-label[1])
  panel.frame(label[1]+1,label[2],false) panel.frame(label[1]+1,label[2],false)
  assert(panel.tip()==japanese)
  panel.frame(value[1]+1,value[2],true) panel.frame(value[1]+1,value[2],false)
  panel.frame(value[1]+1,value[2],false,string.byte("."))
  panel.frame(value[1]+1,value[2],false,string.byte("4"))
  panel.frame(value[1]+1,value[2],false,13)
  assert(panel.state(1).params.value.base==.4 and panel.state(1).params.value.bridge=="-")
  assert(panel.fxCount()==1 and panel.proxy().guid==bridge and panel.proxy().env.points[1][2]==.62)
  panel.check(1,1,1)
end
print("Single-row compact values, independent controls, checkbox/chrome and owner-local label UI passed")

do
  local editor=assert(realLoad("../tools/effect_controls.lua"))("test")
  local cases={
    {"rgb_gain","red",false}, {"corner_pin","top_left_x",false}, {"checkerboard","dark_r",false},
    {"shape_fill","width",false}, {"gradient_wipe","map_track",false},
    {"levels","input_black",false}, {"levels","gamma",true},
    {"posterize","levels",true}, {"invert","channel",false},
  }
  for _,c in ipairs(cases) do
    local def=assert(editor.pointByPlugin["reamier."..c[1]])
    local e=video.new(def,"obsolete-gate")
    local curve=assert(e.params[c[2]], c[1].." / "..c[2])
    curve.bridge="{historical-binding}"
    editor.ownedScalarCurves({e})
    assert((curve.bridge~="-")==c[3],c[1].." / "..c[2])
  end
  local def=editor.pointByPlugin["reamier.exposure"]
  local e=video.new(def,"later-profile-change")
  local curve=e.params.ev
  curve.bridge="{existing-automatic}"
  local ui=def.ui
  def.ui={pads={{x=1,y=2}}}
  assert(not editor.scalarNative(def,def.values[1]))
  editor.ownedScalarCurves({e})
  assert(curve.bridge=="{existing-automatic}")
  curve.target="override-ref" -- even malformed metadata cannot steal a track reference
  editor.ownedScalarCurves({e})
  assert(curve.bridge=="-" and curve.target=="override-ref")
  def.ui=ui
  local obsolete=fixture(280,"obsolete")
  obsolete.command(2) -- Removing its ReaMier effect must never delete the obsolete FX.
  assert(obsolete.fxCount()==1 and obsolete.proxy().guid==bridge and obsolete.deletes()==0)
  assert(not obsolete.raw():find("published-1",1,true))
end
print("Canonical native eligibility preserves integer and existing profile-bound curves, with no obsolete FX deletion")

-- Real independent panel entry point. Unrelated Controls state must survive.
do
  local function click(p,label)
    local b=assert(p.boxes[label],label)
    p.frame(b[1]+1,b[2]+1,true)
    p.frame(-1,-1,false)
  end
  local p=fixture(320,nil,true,nil,false,nil,nil,true)
  assert(p.scratch["running.easing"]=="1" and not p.boxes["Find parameter..."])
  click(p,"Ease In")
  p.check(0,0,0)
  click(p,"Apply")
  assert(p.state(1).params.value.keys[1].ease[1]==.42)
  click(p,"Apply")
  p.check(1,1,1)
  click(p,"Auto")
  click(p,"0.42, 0, 1, 1")
  assert(p.boxes["Cubic Bezier"])
  p.revision()
  p.frame(-1,-1,false,13)
  p.check(1,1,1)
  p.frame(-1,-1,false,-1)
  p.exit()
  assert(p.scratch["running.easing"]=="" and p.scratch["layout2.Video.easing.hidden"]=="1")
  assert(p.scratch.controls=="1" and p.scratch.scrub=="active" and p.scratch.guide=="keep")
  p=fixture(380,"linked",nil,nil,false,nil,nil,true)
  local env=p.proxy().env
  env.points[2]={1,.9,0,0,true}
  p.frame(-1,-1,false)
  click(p,"Out")
  p.check(0,1,1)
  assert(env.points[1][3]==3 and env.points[2][5]==true)
  p.exit()
end

-- Actual Effect Controls frame loop, including the catalog add operation.
do
  local p=fixture(530,nil,false,nil,false)
  p.height(850)
  p.frame(-1,-1,false)
  local ease=assert(p.boxes.Easing)
  p.frame(ease[1]+1,ease[2]+1,true)
  p.frame(-1,-1,false)
  assert(p.invocations[1]==104 and not p.boxes["Create two keyframes..."] and p.boxes["Find parameter..."],
    "Easing command must leave Effect Controls open")
  p.check(0,0,0)
  local add=assert(p.boxes["+ Add effect..."])
  p.frame(add[1]+1,add[2]+1,true)
  for c in ("curves"):gmatch(".") do p.frame(500,55,false,c:byte()) end
  p.frame(500,55,false,13)
  p.frame(500,55,false)
  p.check(1,1,1)
  local curve=p.state(1,3)
  assert(curve.def.plugin=="reamier.curves" and #curve.tones==4)
  for _,a in ipairs(curve.tones) do assert(#a==2 and a[1].y==0 and a[2].y==1) end
  local function box()
    local channel=assert(p.boxes["RGB"],"RGB channel tab missing")
    -- Text rows are inset within the 22 px tabs; locate the actual plot rectangle.
    for _,r in ipairs(p.rects) do if r[3]>100 and r[4]>28 and equalRGB(r.color,rgb(appearance.palette.dark.surface_input)) then
      return {x=r[1],y=r[2],size=r[3]-1},channel
    end end
    error("Curves canvas missing")
  end
  local b=box()
  assert(b.size==360)
  local red=assert(p.boxes.Red)
  p.frame(red[1]+1,red[2]+1,true)
  p.frame(red[1]+1,red[2]+1,false)
  local activeTab
  for _,r in ipairs(p.rects) do
    if equalRGB(r.color,rgb(appearance.palette.dark.state_selected)) and r[1]<red[1] and r[1]+r[3]>red[1] and r[2]<red[2] then activeTab=true end
  end
  assert(activeTab,"Selected Red channel must be visually distinct")
  assert(p.boxes.Red[5]==1 and p.boxes.Green[5]==1,"Tabs must remain centered regardless of selection")
  p.check(1,1,1)
  b=box()
  local ax,ay=b.x+90,b.y+90
  p.frame(ax,ay,true)
  p.check(1,1,1)
  p.frame(ax,ay,false)
  p.check(2,2,2)
  curve=p.state(1,3)
  local knot=curve.tones[2][2]
  assert(knot.x==250000 and knot.y==.75)
  for _,ch in ipairs({1,3,4}) do assert(#curve.tones[ch]==2) end
  p.frame(ax+3,ay+2,true) -- near-handle grab must not snap its center to the pointer
  p.frame(ax+93,ay+38,true)
  p.check(2,2,2)
  p.frame(ax+102,ay+38,false) -- release may carry a final coordinate not seen in the held frame
  p.check(3,3,3)
  local moved=p.state(1,3).tones[2][2]
  assert(moved.id==knot.id and moved.x==525000 and math.abs(moved.y-.65)<1e-9)
  p.frame(ax+99,ay+36,true)
  p.frame(ax+100,ay+54,true)
  p.revision()
  p.frame(ax+100,ay+54,false)
  p.check(3,3,3)
  p.frame(ax+99,ay+36,true)
  p.frame(ax+100,ay+54,true)
  p.frame(ax+100,ay+54,false,27)
  p.check(3,3,3)
  local remove=assert(p.boxes.Remove)
  p.frame(remove[1]+1,remove[2]+1,true)
  p.frame(remove[1]+1,remove[2]+1,false)
  p.check(4,4,4)
  assert(#p.state(1,3).tones[2]==2)
  b=box()
  p.frame(b.x,b.y+b.size,true)
  p.frame(b.x+28,b.y+b.size-36,true)
  p.frame(b.x+28,b.y+b.size-36,false)
  p.check(5,5,5)
  local bottom=p.state(1,3).tones[2][1]
  assert(bottom.x==0 and math.abs(bottom.y-.1)<1e-9)
  local reset=assert(p.boxes.Reset)
  p.frame(reset[1]+1,reset[2]+1,true)
  p.frame(reset[1]+1,reset[2]+1,false)
  p.check(6,6,6)
  local clean=p.state(1,3).tones[2]
  assert(clean[1].id==bottom.id and clean[1].y==0 and clean[2].y==1)
  local old=p.raw()
  local alpha=assert(p.boxes.Alpha)
  p.frame(alpha[1]+1,alpha[2]+1,true)
  p.frame(alpha[1]+1,alpha[2]+1,false)
  p.check(6,6,6)
  assert(p.raw()==old and #p.state(1,3).tones==4,"Selecting identity Alpha must not migrate an RGB project")
  b=box()
  p.frame(b.x+90,b.y+180,true)
  p.check(6,6,6)
  p.frame(b.x+90,b.y+180,false)
  p.check(7,7,7)
  local all=p.state(1,3).tones
  assert(#all==5 and all[5][2].x==250000 and all[5][2].y==.5)
  for c=1,4 do assert(#all[c]==2 and all[c][1].y==0 and all[c][2].y==1) end

  p.width(220)
  p.height(280)
  p.frame(0,0,false)
  local dock=assert(toneModule.box(270,0))
  local scale=220/270
  local expected=math.ceil((dock.x+dock.size+1)*scale)-math.ceil(dock.x*scale)
  p.wheel(-4)
  p.frame(0,0,false)
  local visible
  for _,r in ipairs(p.rects) do if r[3]>100 and r[4]>28 and equalRGB(r.color,rgb(appearance.palette.dark.surface_input)) then
    visible=true
    assert(r[3]==expected and r[2]>=math.ceil(76*scale) and r[2]+r[4]<=280,"square plot must scroll without overlaying header")
  end end
  assert(visible,"Curves canvas must be reachable while scrolling")
  p.check(7,7,7)
end
print("Curves editor: new identity, RGB/Alpha isolation, lazily persisted alpha, add/drag/remove/reset, stale/Esc and one Undo, square dock clipping")

-- Both widths below 270 share one logical viewport. Changing physical scale
-- mid-gesture still invalidates that gesture rather than retargeting its click.
do
  local p=fixture(220)
  local x,y=135,90
  p.frame(x,y,true)
  p.frame(x+11,y,true)
  assert(p.scrub()~="")
  p.width(255)
  p.frame(x+11,y,false)
  p.check(0,0,0)
  assert(p.scrub()=="" and p.state(1).params.value.base==.5)
  local function tapValue()
    p.frame(159,104,true)
    p.frame(159,104,false)
  end
  tapValue()
  p.frame(159,104,false,string.byte("."))
  p.frame(159,104,false,string.byte("3"))
  p.frame(159,104,false,13)
  assert(p.state(1).params.value.base==.3)
  p.check(1,1,1)
  p.width(219)
  p.frame(150,90,true)
  assert(p.drawn["Widen Effect Controls"] and not p.drawn.Opacity)
  p.frame(150,90,false)
  p.check(1,1,1)
end
print("Physical resize cancels a scaled drag; typed edit commits once; 219px guard remains")


-- Native-facing vector transactions drive the actual panel. Mock state chunks
-- contain the whole track/item so failure assertions compare all receivers.
local function clickFixed(panel,x,label)
  local y=assert(panel.boxes[label] or panel.boxes[label.."  [Keys]"],label)[2]+5
  panel.frame(x,y,true) panel.frame(x,y,false)
end
for _,take in ipairs({false,true}) do
  local base=take and 4 or 0
  local p=fixture(255,"fixed",false,take and "" or nil,false,base,take and 2 or 1)
  local start=base+(take and .625 or 1.25)
  p.cursor(start) p.frame(12,12,false)
  local raw=p.raw()
  clickFixed(p,163,"Dark Color")
  assert(p.fxCount()==3 and p.undo()=="ReaMier: Key Dark Color")
  local state=p.state(1)
  for i,key in ipairs({"dark_r","dark_g","dark_b"}) do
    local proxy=assert(p.proxy(i))
    assert(state.params[key].bridge==proxy.guid and #proxy.env.points==1 and state.params[key].vector_range[1]==0 and state.params[key].vector_range[2]==1)
    assert(proxy.env.points[1][1]==1.25,"Must replace the implicit t0, not add another point")
  end
  assert(state.params.light_r.bridge=="-" and state.params.mix.bridge=="-")
  p.check(1,1,1)
  p.cursor(start+(take and .5 or 1)) p.frame(12,12,false)
  clickFixed(p,163,"Dark Color")
  assert(p.fxCount()==3)
  local originals={}
  for i=1,3 do
    originals[i]=p.proxy(i).env.points
    originals[i][2][3], originals[i][2][4], originals[i][2][5]=5,.17,true
  end
  clickFixed(p,195,"Dark Color")
  clickFixed(p,33,"RGB...")
  assert(p.boxes["Dark Color RGB"] and p.boxes.Red and p.boxes.Green and p.boxes.Blue)
  typeValues(p.frame,"0.2,0.4,0.6")
  clickFixed(p,120,"Apply")
  for i=1,3 do
    local point=originals[i][2]
    assert(math.abs(point[2]-i*.4)<1e-9 and point[3]==5 and point[4]==.17 and point[5]==true)
  end
  assert(p.undo()=="ReaMier: Set Dark Color")
  clickFixed(p,163,"Dark Color")
  for i=1,3 do assert(#p.proxy(i).env.points==1 and p.proxy(i).env.points[1][1]==1.25) end
  p.cursor(start) p.frame(12,12,false)
  p.failsNth("delete",2)
  local old=p.ownerChunk()
  clickFixed(p,163,"Dark Color")
  assert(p.restores()==1 and p.ownerChunk()==old and p.fxCount()==3 and p.undo()=="ReaMier: Remove Dark Color key")
  clickFixed(p,163,"Dark Color")
  assert(p.fxCount()==0 and p.state(1).params.dark_g.bridge=="-" and p.raw()~=nil)
end
for _,failure in ipairs({1,2,3}) do
  local p=fixture(255,"fixed")
  p.cursor(1.25) p.frame(15,15,false)
  local before=p.ownerChunk()
  p.failsNth("create",failure)
  clickFixed(p,163,"Dark Color")
  assert(p.fxCount()==0 and p.ownerChunk()==before and p.restores()==0 and not p.undo())
  p.check(0,1,1)
end
do
  -- A group clock may insert a key into an existing lane before creating
  -- two missing lanes. An interrupted allocation must reverse both kinds.
  local p=fixture(530,"fixed")
  p.cursor(1.25) p.frame(15,15,false)
  clickFixed(p,12,"Dark Color")
  clickFixed(p,486,"Dark R")
  assert(p.fxCount()==1 and p.proxy().env.points[1][1]==1.25)
  p.cursor(2.25) p.frame(15,15,false)
  local before=p.ownerChunk()
  p.failsNth("create",2)
  clickFixed(p,438,"Dark Color")
  assert(p.fxCount()==1 and p.ownerChunk()==before and p.restores()==0 and p.undo()=="ReaMier: Toggle key")
  clickFixed(p,438,"Dark Color")
  assert(p.fxCount()==3 and #p.proxy().env.points==2 and p.proxy().env.points[2][1]==2.25)
end
do
  -- Existing Transform scalar X key is a real partial group. Color/XY Apply
  -- does not allocate missing receivers; the explicit clock alone can.
  local p=fixture(530)
  p.cursor(2) p.frame(12,12,false)
  clickFixed(p,486,"Position X")
  assert(p.fxCount()==1)
  p.proxy().env.points[1][3],p.proxy().env.points[1][4]=5,.25
  clickFixed(p,483,"Position") -- partial group remains read-only to bulk edit
  assert(p.fxCount()==1)
  clickFixed(p,442,"Position")
  assert(p.fxCount()==2 and p.proxy(1).env.points[1][3]==5 and p.proxy(1).env.points[1][4]==.25)
  local old=p.ownerChunk()
  clickFixed(p,482,"Position")
  assert(p.boxes["Position XY"])
  p.revision()
  p.frame(-1,-1,false,13)
  assert(p.ownerChunk()==old and p.fxCount()==2 and p.undo()=="ReaMier: Key Position")
  clickFixed(p,482,"Position")
  typeValues(p.frame,"12,34")
  assert(p.fxCount()==2 and p.undo()=="ReaMier: Set Position" and p.proxy(1).env.points[1][3]==5)
end
print("Fixed Vec RGB/XY actual UI: track/take timeline, partial completion, native shape/tension, stale draft, shared apply, scoped rollback and final deletion passed")

-- The order on the wire starts with the selected corner, not the first
-- parameter in the schema. Preview metadata must follow that same order.
do
  local p=fixture(530)
  local pin=assert(realLoad("../tools/effect_controls.lua"))("test").pointByPlugin["reamier.corner_pin"]
  defs[pin.plugin]=pin
  p.raw(video.encode({video.new(pin,"pin-1")}))
  p.frame(0,0,false)
  local x,y=p.boxes.View[1]+5,p.boxes["Bottom Left X"][2]+5
  p.frame(x,y,true) p.frame(x,y,false)
  local function fields(key)
    local t={}
    for word in reaper.GetExtState("ReaMier.Controls",key):gmatch("%S+") do t[#t+1]=word end
    return t
  end
  local function checkBinding()
    local wire,bind=fields("guide"),fields("guideBinding")
    assert(#wire==10 and wire[2]=="track-1|pin-1")
    assert(#bind==41 and bind[1]==wire[1],"Viewer preview needs the same token and one binding per axis")
    for index,k in ipairs({"bottom_left","top_left","top_right","bottom_right"}) do
      for j,axis in ipairs({"_x","_y"}) do
        local i=2+10*(index-1)+5*(j-1)
        assert(bind[i]==k..axis and tonumber(bind[i+1])==-2 and tonumber(bind[i+2])==3)
        assert(tonumber(bind[i+3])==0 and tonumber(bind[i+4])==1)
      end
    end
    return wire[1]
  end
  local token=checkBinding()
  p.frame(0,0,false)
  assert(checkBinding()==token)
  p.check(0,0,0)
  reaper.SetExtState("ReaMier.Controls","commit",token.." 0.4 0.6 2",false)
  p.frame(0,0,false)
  local params=p.state(1).params
  assert(params.top_left_x.base==.4 and params.top_left_y.base==.6 and params.bottom_left_x.base==0)
  assert(p.undo()=="ReaMier: Move control point" and checkBinding()~=token)
  p.check(1,1,1)
  reaper.SetExtState("ReaMier.Controls","commit",token.." 0.7 0.9 2",false)
  p.frame(0,0,false)
  p.select(2) p.frame(0,0,false)
  assert(#fields("guide")==0 and #fields("guideBinding")==0)
  p.check(1,1,1)
end
print("Viewer corner order, transient bindings, single release, stale token and target change passed")

-- Viewer selection is transient. Only a valid, changed release can create
-- the default Transform, and each gesture must be a single stack write.
do
  local function release(p,token,values)
    p.scratch.commit=token.." "..values
    p.frame(0,0,false)
    assert(p.scratch.commit=="")
  end
  local function transformToken(p,owner,flags)
    local token,stage,state=(p.scratch.guide or ""):match("^(%S+) (%S+) @transform ([01] [01] [01])$")
    assert(token and stage==owner and state==(flags or "1 1 1"),"Missing Transform gizmo for "..owner)
    assert(p.scratch.guideBinding=="")
    return token
  end
  local p=fixture(255,nil,false,"",true)
  assert((p.scratch.guide or "")=="")
  clickFixed(p,70,"Transform   /   Default")
  local token=transformToken(p,"take-guid|@transform")
  release(p,token,"0 0 1")
  release(p,token,"2 3 7")
  release(p,token,"1e900 5 1")
  assert(p.raw()=="")
  p.check(0,0,0)
  release(p,token,"32.5 -12 1")
  local entry=p.state(1)
  assert(entry.params.translate_x.base==32.5 and entry.params.translate_y.base==-12)
  local owner="take-guid|"..entry.id
  local nextToken=transformToken(p,owner)
  assert(nextToken~=token)
  release(p,token,"7 1 1")
  p.check(1,1,1)
  release(p,nextToken,"1.25 .75 5")
  local params=p.state(1).params
  assert(params.scale_x.base==1.25 and params.scale_y.base==.75 and params.translate_x.base==32.5)
  release(p,transformToken(p,owner),"-45 0 6")
  assert(p.state(1).params.rotation_degrees.base==-45)
  p.check(3,3,3)
  local before=transformToken(p,owner)
  p.cursor(1)
  release(p,before,"40 20 1")
  assert(transformToken(p,owner)~=before)
  p.check(3,3,3)
  clickFixed(p,30,"Opacity   /   Default")
  assert(p.scratch.guide=="")
  clickFixed(p,85,"Transform")
  transformToken(p,owner)
  clickFixed(p,85,"Transform")
  assert(p.scratch.guide=="")
  clickFixed(p,24,"Scale Y")
  transformToken(p,owner)
  p.exit()
  assert(p.scratch.guide=="")
  p.check(3,3,3)

  p=fixture(530)
  clickFixed(p,80,"Transform")
  token=transformToken(p,"track-1|transform-1")
  assert(p.drawn["Scale X"],"Selecting the title must not close the controls")
  clickFixed(p,486,"Scale X")
  local current=transformToken(p,"track-1|transform-1","1 0 1")
  assert(token~=current and p.fxCount()==1)
  release(p,current,"2 3 2")
  p.check(1,1,1)
  assert(p.state(1,2).params.scale_x.bridge==p.proxy().guid)
  clickFixed(p,35,"Transform")
  assert(p.scratch.guide=="" and not p.state(1,2).enabled)
  clickFixed(p,80,"Transform")
  assert(p.scratch.guide=="")
  p.check(2,2,2)

  p=fixture(490,nil,false,nil,true)
  typeValue(p,330,p.boxes["Position X"][2]+5,"52")
  assert(p.state(1).params.translate_x.base==52)
  owner="track-1|"..p.state(1).id
  token=transformToken(p,owner)
  p.frame(0,0,false)
  typeValue(p,330,p.boxes["Scale Y"][2]+5,"2")
  assert(p.state(1).params.scale_y.base==2 and transformToken(p,owner)~=token)
  token=transformToken(p,owner)
  local play=1
  reaper.GetPlayStateEx=function() return play end
  release(p,token,"11 22 1")
  release(p,transformToken(p,owner),"33 44 1")
  play=2
  release(p,transformToken(p,owner),"55 66 1")
  p.check(2,2,2)
  release(p,transformToken(p,owner),"77 88 1")
  p.check(3,3,3)
  assert(p.state(1).params.translate_x.base==77)
  p.scratch.commit=transformToken(p,owner).." 100 100 1"
  p.setTheme("",1) p.frame(0,0,false)
  assert(p.scratch.guide=="" and p.scratch.commit=="")
  p.check(3,3,3)
end
print("Transform title, row, virtual commit, scale, rotation, bypass, native envelope and stale release passed")

do
  local p=fixture(530)
  local pin=defs["reamier.corner_pin"]
  p.height(1024)
  p.raw(video.encode({video.new(pin,"pin-1"),video.new(opacity,"opacity-1")}))
  p.frame(0,0,false)
  clickFixed(p,78,"Corner Pin")
  assert(p.scratch.guide:match("^auto:"),"Selection guide did not yield to playback")
  assert(p.scratch.guide:find("track-1|pin-1",1,true))
  assert(p.scratch.guideBinding:find("top_left_x",1,true) and p.scratch.guideBinding:find("bottom_right_y",1,true))
  local token=p.scratch.guide:match("^(%S+) ")
  p.scratch.commit=token.." 0.2 0.7 1"
  clickFixed(p,75,"Opacity")
  assert(p.scratch.guide=="" and p.scratch.guideBinding=="" and p.scratch.commit=="")
  clickFixed(p,24,"Bottom Right Y")
  assert(p.scratch.guide:find("track-1|pin-1",1,true) and p.scratch.guide:match("^(%S+) ")~=token)
  local text=p.scratch.guide
  p.revision()
  p.scratch.commit=text:match("^(%S+) ").." 0.3 0.4 1"
  p.frame(0,0,false)
  assert(p.scratch.guide~=text and p.scratch.commit=="")
  clickFixed(p,p.boxes.Hide[1]+4,"Hide")
  assert(p.scratch.guide=="" and p.scratch.guideBinding=="")
  p.check(0,0,0)
  typeValue(p,360,p.boxes["Bottom Left Y"][2]+5,".6")
  assert(p.state(1).params.bottom_left_y.base==.6)
  local fields={}
  for field in p.scratch.guide:gmatch("%S+") do fields[#fields+1]=field end
  assert(#fields==10 and tonumber(fields[10])==.6,"Moved handle must follow the numeric edit")
  p.check(1,1,1)

  local zoom=assert(realLoad("../tools/effect_controls.lua"))("test").pointByPlugin["reamier.zoom_blur"]
  defs[zoom.plugin]=zoom
  p.raw(video.encode({video.new(pin,"pin-1"),video.new(zoom,"zoom-2")}))
  p.frame(0,0,false)
  clickFixed(p,22,"Amount")
  assert(p.scratch.guide:find("track-1|zoom-2",1,true))
  assert(p.scratch.guideBinding:find("center_x",1,true) and not p.scratch.guideBinding:find("top_left_x",1,true))
  clickFixed(p,22,"Bottom Left Y")
  assert(p.scratch.guide:find("track-1|pin-1",1,true))
  p.check(1,1,1)
end
print("Spatial FX activation by title and row, switch to nonspatial controls, stale commit and Hide passed")

do
  local p=fixture(255,nil,false,"")
  local function add(name)
    tap(p,40,55)
    for i=1,#name do p.frame(0,0,false,name:byte(i)) end
    p.frame(0,0,false,13)
  end
  add("zoom blur")
  local id=p.state(1,3).id
  assert((p.scratch.guide or ""):find("take-guid|"..id,1,true))
  local old=p.scratch.guide:match("^(%S+) ")
  add("corner pin")
  assert(p.scratch.guide:find("take-guid|"..p.state(1,4).id,1,true))
  p.scratch.commit=old.." .1 .7 1"
  p.frame(0,0,false)
  assert(p.scratch.commit=="" and p.state(1,3).params.center_x.base==.5)
  p.check(2,2,2)
  p.storageFails()
  add("zoom blur")
  assert(p.error() and p.scratch.guide:find("take-guid|"..p.state(1,4).id,1,true))
end
print("Only successfully added spatial effects activate Viewer handles")

-- At 64 vertices the final point starts at slot 378, since each record
-- also carries four tangent components. Preview and release must map the
-- same UV to local coordinates even with off-center, non-square bounds.
do
  local p=fixture(530,nil,false,"")
  local shape=assert(realLoad("../tools/effect_controls.lua"))("test").pointByPlugin["reamier.shape_fill"]
  defs[shape.plugin]=shape
  local entry=video.new(shape,"shape-1")
  entry.params.center_x.base=.25
  entry.params.center_y.base=.375
  entry.params.width.base=.5
  entry.params.height.base=.25
  entry.path={}
  for i=1,64 do
    local angle=2*math.pi*i/64
    entry.path[i]={id="pt-"..i,math.cos(angle),math.sin(angle),0,0,.125,-.125}
  end
  p.raw(video.encode({entry}))
  p.frame(0,0,false)
  gfx.showmenu=function(menu) assert(menu:match("^View vertices|")) return 1 end
  clickFixed(p,25,"Path (64) / Options")
  local wire=reaper.GetExtState("ReaMier.Controls","guide")
  local token=assert(wire:match("^(%S+) take%-guid|shape%-1 "))
  local fields={}
  for s in reaper.GetExtState("ReaMier.Controls","guideBinding"):gmatch("%S+") do fields[#fields+1]=s end
  assert(#fields==641 and fields[1]==token,"Missing path bindings for all 64 vertices")
  for i=0,63 do
    for axis=0,1 do
      local at=2+i*10+axis*5
      assert(fields[at]=="vertex_"..(6*i+axis))
      assert(tonumber(fields[at+1])==-16 and tonumber(fields[at+2])==16)
      assert(tonumber(fields[at+3])==(axis==0 and .25 or .375))
      assert(tonumber(fields[at+4])==(axis==0 and .25 or .125))
    end
  end
  p.check(0,0,0)
  reaper.SetExtState("ReaMier.Controls","commit",token.." 0.375 0.25 64",false)
  p.frame(0,0,false)
  local point=p.state(1).path[64]
  assert(point[1]==.5 and point[2]==-1 and point[5]==.125 and point[6]==-.125)
  p.check(1,1,1)
end
print("Viewer take path maps 64 vertices to local positions and preserves handles")

-- Viewer releases write both coordinates. A native envelope on either
-- axis leaves that pair to the numeric fields and Arrange.
for _,axis in ipairs({"X","Y"}) do
  local p=fixture(530)
  reaper.GetPlayStateEx=function() return 1 end
  p.raw(video.encode({video.new(defs["reamier.corner_pin"],"pin-1")}))
  p.frame(0,0,false)
  assert(p.boxes.View[2]==p.boxes["Bottom Left X"][2])
  clickFixed(p,486,"Bottom Left "..axis)
  local key="bottom_left_"..axis:lower()
  assert(p.state(1).params[key].bridge==p.proxy().guid)
  assert(p.boxes.View[2]~=p.boxes["Bottom Left X"][2],"View offered a native "..axis.." axis")
  tap(p,p.boxes.View[1]+5,p.boxes["Bottom Right X"][2]+5)
  local binding=reaper.GetExtState("ReaMier.Controls","guideBinding")
  for _,corner in ipairs({"bottom_right","top_left","top_right"}) do
    assert(binding:find(corner.."_x") and binding:find(corner.."_y"))
  end
  assert(not binding:find("bottom_left"))
  local token=assert(binding:match("^(%S+) "))
  reaper.SetExtState("ReaMier.Controls","commit",token.." 0.4 0.6 1",false)
  p.frame(0,0,false)
  local params=p.state(1).params
  assert(params.bottom_right_x.base==.4 and params.bottom_right_y.base==.6)
  assert(params[key].bridge==p.proxy().guid and #p.proxy().env.points==1)
  p.check(2,2,2)
end

if arg and arg[1] then
  local policy=assert(realLoad("../tools/effect_controls.lua"))("test")
  local numeric,guides,editable=0,0,0
  for line in io.lines(arg[1]) do
    local began,state,expected=line:match("^panelFresh (%d) (%d+) (%d)$")
    if began then
      assert(policy.panelFresh(began=="1",tonumber(state))==(expected=="1"),line)
      numeric=numeric+1
    end
    local before,after,changed,recording,stale=line:match("^staleGuide (%d) (%d) (%d) (%d) (%d)$")
    if before then
      assert(policy.staleGuide(before=="1",after=="1",changed=="1",recording=="1")==(stale=="1"),line)
      guides=guides+1
    end
    local x,y,available=line:match("^guideEditable (%d) (%d) (%d)$")
    if x then
      assert(policy.guideEditable(x=="1",y=="1")==(available=="1"),line)
      editable=editable+1
    end
  end
  assert(numeric==16 and guides==16 and editable==4,"Missing Lean playback input cases")
  print("36 Lean playback panel and guide cases passed")
end

-- The edit cursor is stationary while the transport advances. Keep the
-- editing target fixed, even when a native envelope is evaluated elsewhere.
do
  local function transport()
    local state,position=1,5
    reaper.GetPlayStateEx=function() return state end
    reaper.GetPlayPositionEx=function() return position end
    return function(nextState)
      state=nextState
      position=position+1/30
    end
  end

  local p=fixture(490,nil,false,"",false,4,2)
  local advance=transport()
  p.cursor(4.375)
  tap(p,446,110)
  local points=p.proxy().env.points
  assert(#points==1 and near(points[1][1],.75))
  local sent={}
  reaper.ReaMier_ViewerScrub=function(wire) sent[#sent+1]=wire return true end
  p.frame(330,110,true)
  for i=1,8 do
    advance(1)
    p.frame(330+4*i,110,true)
    assert(sent[i]:match("clip item%-guid take%-guid opacity%-1 reamier%.opacity value "))
    assert(#points==1 and near(points[1][2],1))
  end
  p.frame(362,110,false)
  assert(sent[#sent]=="" and #points==1 and near(points[1][1],.75) and points[1][2]>1)
  p.check(1,2,2)

  -- A drag begun while stopped retains its existing single-Undo behavior.
  p=fixture(240)
  advance=transport()
  advance(0) p.frame(150,96,true) p.frame(166,96,true)
  advance(1) p.frame(170,96,true)
  advance(0) p.frame(170,96,false)
  p.check(1,1,1)

  for _,button in ipairs({1,64}) do
    for _,stop in ipairs({0,2,5}) do
      p=fixture(240)
      advance=transport()
      p.frame(150,96,button) p.frame(166,96,button)
      assert(p.scrub()~="")
      advance(stop) p.frame(170,96,button)
      assert(p.scrub()=="","stale playback preview survived a transport change")
      advance(1) p.frame(180,96,false)
      p.check(0,0,0)
    end
  end

  -- Release can be the first tick after the edit context changed. The
  -- direct capture must be revoked even when the last value is in range.
  for _,event in ipairs({"stop","record","revision","cursor","composition"}) do
    p=fixture(240)
    advance=transport()
    local epoch,wire=1,nil
    reaper.ReaMier_ProjectCommand=function(op) if op=="scopeepoch" then return epoch end end
    reaper.ReaMier_ViewerScrub=function(msg) wire=msg return true end
    p.frame(0,0,false)
    p.frame(150,96,true) p.frame(162,96,true)
    assert(wire and wire~="")
    if event=="stop" then advance(0)
    elseif event=="record" then advance(5)
    elseif event=="revision" then p.revision()
    elseif event=="cursor" then p.cursor(1)
    else epoch=epoch+1 end
    p.frame(162,96,false)
    assert(wire=="" and p.scrub()=="",event)
    p.check(0,0,0)
  end

  -- At a transport change keep the requested guide visible, but do not
  -- apply queued releases from the previous transport or project revision.
  p=fixture(530)
  advance=transport()
  advance(0)
  p.raw(video.encode({video.new(defs["reamier.corner_pin"],"pin-1")}))
  p.frame(0,0,false)
  tap(p,p.boxes.View[1]+5,p.boxes["Bottom Left X"][2]+5)
  local section="ReaMier.Controls"
  local function token()
    local key=assert(reaper.GetExtState(section,"guide"):match("^(%S+) "))
    assert(reaper.GetExtState(section,"guideBinding"):match("^(%S+) ")==key)
    return key
  end
  for _,nextState in ipairs({1,0,1,5,1,2,1,"edit"}) do
    local old=token()
    reaper.SetExtState(section,"commit",old.." 0.4 0.6 2",false)
    if nextState=="edit" then p.revision() else advance(nextState) end
    p.frame(0,0,false)
    assert(reaper.GetExtState(section,"commit")=="" and token()~=old)
    if nextState==5 then
      local held=token()
      reaper.SetExtState(section,"commit",held.." 0.4 0.6 2",false)
      p.frame(0,0,false)
      assert(token()==held and reaper.GetExtState(section,"commit")=="")
    end
    p.check(0,0,0)
  end
  local current=token()
  for i=1,8 do advance(1) p.frame(0,0,false) assert(token()==current) end
  reaper.SetExtState(section,"commit",current.." 0.2 0.7 2",false)
  p.frame(0,0,false)
  local params=p.state(1).params
  assert(params.top_left_x.base==.2 and params.top_left_y.base==.7)
  p.check(1,1,1)
  reaper.SetExtState(section,"commit",token().." 0.1 0.8 2",false)
  p.select(2) p.frame(0,0,false)
  assert(reaper.GetExtState(section,"guide")=="" and reaper.GetExtState(section,"commit")=="")
  p.check(1,1,1)
end
print("Playback previews: fixed edit time, moving transport, stop, pause, record, revision and selection changes")

do
  -- Exercise the real caption mask and video stack, including a failed
  -- rasterization. The chooser must never start an Undo block on preview.
  local p=fixture(310,nil,false,'{"kind":"text"}')
  for _,def in ipairs(assert(realLoad("../tools/point_effects.lua"))()) do
    if def.plugin=="reamier.readout" then defs[def.plugin]=def end
  end
  local motion=assert(realLoad("../tools/motion_layer.lua"))("module")
  local baseline=motion.make("text",function() return "caption-1" end,
    {font="Arial",text="日本語",w=1,h=1,mask="ff"})
  p.raw(baseline)
  local iw,ih,font,tooWide
  gfx.measurestr=function(text) return font==2 and tooWide and 2048 or utf8.len(text)*7,15 end
  gfx.setfont=function(slot) font=slot end
  gfx.setimgdim=function(_,w,h) iw,ih=w,h end
  gfx.getimgdim=function() return iw,ih end
  gfx.getpixel=function() return 1,1,1 end
  reaper.ReaMier_FontFamilies=function() return "1\nArial\nYu Gothic\nNoto Sans JP\n" end
  p.frame(0,0,false)
  local row=assert(p.boxes["Font   Arial"])
  tap(p,row[1]+5,row[2]+2)
  assert(p.drawn["Noto Sans JP"])
  p.frame(0,0,false,27)
  p.check(0,0,0)
  assert(p.raw()==baseline)
  tap(p,row[1]+5,row[2]+2)
  p.frame(0,0,false,string.byte("N"))
  p.revision()
  p.frame(0,0,false,13)
  p.check(0,0,0)
  tap(p,row[1]+5,row[2]+2)
  p.frame(0,0,false,string.byte("N"))
  tooWide=true
  p.frame(0,0,false,13)
  p.frame(0,0,false)
  assert(p.drawn["Text is too wide for a 1024 x 128 mask."])
  p.check(0,0,0)
  tooWide=false
  p.frame(0,0,false,13)
  p.check(1,1,1)
  local saved=p.state(1).caption
  assert(saved.text=="日本語" and saved.font=="Noto Sans JP" and #saved.mask==2*saved.w*saved.h)
  p.frame(0,0,false)
  row=assert(p.boxes["Text   日本語"])
  tap(p,row[1]+5,row[2]+2)
  for _,cp in utf8.codes("字幕, A") do p.frame(0,0,false,(117<<24)|cp) end
  p.frame(0,0,false,13)
  p.check(2,2,2)
  saved=p.state(1).caption
  assert(saved.text=="字幕, A" and saved.font=="Noto Sans JP")
end
print("Caption integration passed with UTF-8 text, font search, cancel, stale edits, retry and one Undo per commit")

for _,width in ipairs({220,530}) do
  local f=fixture(width,"choices",false,'{"kind":"solid","rgb":16744448}')
  local button=assert(f.boxes["Over"],"Missing item merge selector")
  local x,y=button[1]+3,button[2]+3
  for _,pick in ipairs({0,1,6}) do
    f.parameterMenuPick(pick,pick==6)
    f.frame(x,y,true)
    assert(f.parameterMenu():find("!Over",1,true))
    f.frame(x,y,false)
    f.check(0,0,0)
  end
  f.parameterMenuPick(6)
  f.frame(x,y,true)
  f.frame(x,y,false)
  assert(f.merge()=="multiply" and f.drawn.Multiply)
  f.check(1,1,1)
  local excluded=fixture(width,"choices",false,'{"kind":"adjustment"}')
  assert(not excluded.drawn.Over)
end
print("Layer merge selector, stale and cancelled menu, item persistence and Undo passed")
