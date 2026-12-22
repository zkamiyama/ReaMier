-- Lean differential and the real Effect Controls deferred frame loop.
local load=loadfile
local tools="../tools/"
local selectOrder=assert(load(tools.."effect_selection.lua"))()
local function parseList(text)
  local list={}
  for id in text:gmatch("%d+") do list[#list+1]=tonumber(id) end
  return list
end
local function showList(list) return #list==0 and "-" or table.concat(list,",") end
local n=0
for line in io.lines(assert(arg[1])) do
  local words={}
  for word in line:gmatch("%S+") do words[#words+1]=word end
  if words[1]=="order" then
    assert(showList(selectOrder.reconcile(parseList(words[2]),parseList(words[3])))==words[4],line)
  elseif words[1]=="owner" then
    local items,tracks=parseList(words[2]),parseList(words[3])
    local kind,id=selectOrder.priority(items,tracks)
    assert((id or 0)==tonumber(words[4]) and kind==(items[1] and "item" or tracks[1] and "track" or nil),line)
  elseif words[1]=="guard" then
    local a={project=51,target=6,epoch=8,revision=100}
    local live={project=words[3]=="true" and 51 or 52,target=words[2]=="true" and 6 or nil,
      epoch=words[4]=="true" and 8 or 9,revision=words[5]=="true" and 100 or 101}
    local v=not not selectOrder.current(a,live)
    assert(tostring(v)==words[6],line)
  else error(line) end
  n=n+1
end
assert(n==528)
assert(not selectOrder.reconcile({},{1,1}))

local noop=function()end
local function fixture()
  local field="P_EXT:ReaMier.videoStack"
  local project,revision,cursor="p1",100,0
  local selectedItems,selectedTracks={},{}
  local takes,tracks={A="A-take",B="B-take",C="C-take"},{A="TA",B="TB",C="TC"}
  local itemsAlive={A=true,B=true,C=true}
  local types={TA="video",TB="video",TC="video"}
  local bytes,ext,boxes,invocations,shows={},{},{},{},{}
  local begins,writes=0,0
  local queued,menu,menuChanges,key=nil,nil,nil,0
  local guidSerial=0
  local function state(owner,k,value,write)
    if k=="GUID" then return true,owner.."-guid" end
    if k=="P_EXT:ReaMier.kind" then return true,types[owner] or "" end
    if k~=field then return false,"" end
    local tag=project.."/"..owner
    if write then bytes[tag]=value writes=writes+1 revision=revision+1 end
    return true,bytes[tag] or ""
  end
  reaper={
    EnumProjects=function() return project end,
    CountSelectedMediaItems=function() return #selectedItems end,
    CountSelectedTracks=function() return #selectedTracks end,
    GetSelectedMediaItem=function(_,i) return selectedItems[i+1] end,
    GetSelectedTrack=function(_,i) return selectedTracks[i+1] end,
    GetTrackGUID=function(track) return track.."-guid" end,
    GetSetMediaItemInfo_String=function(item) return true,item.."-guid" end,
    GetMediaItemTrack=function(item) return tracks[item] end,
    GetActiveTake=function(item) return takes[item] end,
    ValidatePtr2=function(p,ptr,kind)
      if p~=project then return false end
      if kind=="MediaItem*" then return itemsAlive[ptr]~=false end
      return true
    end,
    GetTrackName=function(track) return true,track end,
    GetTakeName=function(take) return take end,
    GetMediaItemInfo_Value=function(_,key) return key=="D_LENGTH" and 11 or 0 end,
    GetMediaItemTakeInfo_Value=function() return 1 end,
    GetCursorPosition=function() return cursor end,
    GetProjectStateChangeCount=function() return revision end,
    TrackFX_GetCount=function() return 0 end,TakeFX_GetCount=function() return 0 end,
    TakeFX_Show=function(take,fx,mode) assert(fx==0 and mode==1) shows[#shows+1]=take end,
    TrackFX_Show=function(track,fx,mode) assert(fx==0 and mode==1) shows[#shows+1]=track end,
    GetSetMediaTrackInfo_String=state,GetSetMediaItemTakeInfo_String=state,
    GetExtState=function(_,k) return ext[k] or "" end,
    SetExtState=function(_,k,v) ext[k]=v end,
    Undo_BeginBlock2=function(p) assert(p==project) begins=begins+1 end,
    Undo_EndBlock2=noop,MarkProjectDirty=noop,UpdateItemInProject=noop,UpdateArrange=noop,atexit=noop,
    defer=function(f) queued=f end,
    genGuid=function() guidSerial=guidSerial+1 return "fx-"..guidSerial end,
    ShowMessageBox=function(m) error(m) end,
    NamedCommandLookup=function(name) return ({_REAMIER_ADD_TRANSFORM=100,_REAMIER_ADD_OPACITY=101,
      _REAMIER_ADD_BRIGHTNESS=102,_REAMIER_ADD_TIME_REMAP=103})[name] or 0 end,
    Main_OnCommand=function(id) invocations[#invocations+1]={id,table.concat(selectedItems,","),table.concat(selectedTracks,",")} end
  }
  gfx={w=530,h=680,texth=14,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,
    setfont=noop,set=noop,rect=noop,line=noop,triangle=noop,circle=noop,update=noop,
    drawstr=function(s,_,right,bottom) boxes[s]={gfx.x,gfx.y,right,bottom} end,
    measurestr=function(s) return #s*7,14 end,
    getchar=function(q) if q then return 7 end return key end,
    showmenu=function(title)
      if menuChanges then menuChanges(title) end
      return assert(menu)
    end}
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then
      return function() return function() return function() return true end,noop end end
    end
    return load(path,...)
  end
  local ok,err=xpcall(assert(load(tools.."effect_controls.lua")),debug.traceback)
  loadfile=load
  assert(ok,err)
  local f={}
  function f.frame(x,y,cap,k)
    boxes={}
    gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x or 0,y or 0,cap or 0,k or 0
    local fn=assert(queued) queued=nil fn()
  end
  function f.row(s) return assert(boxes[s],s.." absent") end
  function f.rows() return boxes end
  function f.click(x,y) f.frame(x,y,1) f.frame(x,y) end
  function f.push(s,x) local row=f.row(s) f.click(x or row[1]+4,row[2]+4) end
  function f.menu(number,onOpen) menu,menuChanges=number,onOpen end
  function f.selection(items,tr,noPoll)
    selectedItems,selectedTracks=items,tr
    if not noPoll then f.frame() end
  end
  function f.tab(id,noPoll) project=id if not noPoll then f.frame() end end
  function f.take(item,take,noPoll) takes[item]=take if not noPoll then f.frame() end end
  function f.trackKind(track,how) types[track]=how f.frame() end
  function f.itemAlive(item,valid) itemsAlive[item]=valid f.frame() end
  function f.check(n1,n2) assert(writes==n1 and begins==n2,("[%d,%d] observed instead of [%d,%d]"):format(writes,begins,n1,n2)) end
  function f.raw(owner) return bytes[project.."/"..owner] or "" end
  function f.show() return shows[#shows],#shows end
  function f.invoked() return invocations[#invocations],#invocations end
  function f.type(text) for i=1,#text do f.frame(0,0,0,text:byte(i)) end end
  return f
end

local f=fixture()
f.selection({},{"TB"})
f.row("Track   TB")
f.selection({},{"TA","TB"})
f.row("Track   TB") -- track chronology also independent of enum rank
f.selection({"B"},{"TA","TB"})
f.row("Take   B-take")
f.selection({"A","B"},{"TA","TB"})
f.row("Take   B-take")
f.menu(2)
f.click(520,10)
assert(f.show()=="B-take")
f.menu(2,function() f.selection({"A"},{"TA"},true) end)
f.click(520,10)
local shown,count=f.show()
assert(shown=="B-take" and count==1)
f.row("Take   A-take")
f.selection({"A","B"},{"TA"})
f.row("Take   A-take")
f.take("A","A-alt")
f.row("Take   A-alt")
f.take("A",nil)
f.row("First selected item has no active take")
f.take("A","A-alt")
f.trackKind("TA","audio")
f.row("First selected item is not on a Video track")
f.trackKind("TA","video")
f.itemAlive("A",false)
f.row("Selection unavailable. Select a Video item or track.")
f.itemAlive("A",true)
f.row("Take   A-alt")
f.check(0,0)

-- No project change counter increments anywhere in these selection-only paths.
f.selection({"B"},{"TB"})
f.selection({"A","B"},{"TA","TB"})
f.row("Take   B-take")
f.tab("p2")
f.row("Take   A-alt") -- simultaneous/startup fallback, not transferred order
f.tab("p1")
f.row("Take   A-alt")

-- SDK effects are added to the displayed, oldest selected take only.
f.selection({"B"},{"TB"})
f.selection({"A","B"},{"TA","TB"})
f.push("+ Add effect...")
f.type("gradient ramp")
f.frame(0,0,0,13)
f.frame()
assert(f.raw("A-alt")=="" and f.raw("B-take"):find("reamier.gradient_ramp"))
f.check(1,1)
-- The application-host Transform action still consumes its complete selection.
f.push("+ Add effect...")
f.type("transform")
f.frame(0,0,0,13)
f.frame()
local invoked,invokes=f.invoked()
assert(invokes==1 and invoked[1]==100 and invoked[2]=="A,B" and invoked[3]=="TA,TB")
f.check(1,1)
-- The command is canceled when the selection changes, not silently widened.
f.push("+ Add effect...")
f.type("opacity")
f.selection({"A","B","C"},{"TA","TB"},true)
f.frame(0,0,0,13)
assert(select(2,f.invoked())==1)
f.check(1,1)

print("528 Lean selection cases; actual frame loop owner priority, same-poll fallback, no-op/invalid owners, FX Chain stale modal, independent Take and SDK/native action scope")
