-- SPDX-License-Identifier: GPL-3.0-or-later
-- Dedicated REAPER -newinst -new -cfgfile only. Never run in a working profile.
local r=reaper
local base=os.getenv("REAMIER_TABS_TEST_ROOT")
local function norm(path) return (path or ""):gsub("\\","/"):gsub("/+$",""):lower() end
if not norm(base):match("/reamier%-tabs%-[^/]+$") or norm(base)~=norm(r.GetResourcePath()) then return end
local file=base.."/tabs-parent.rpp"
if not r.file_exists(base.."/still.png") or r.file_exists(file) then return end
local log,owned={},{}
local function write(name,text)
  assert(norm(r.GetResourcePath())==norm(base))
  local f=assert(io.open(base.."/"..name,"w"))
  f:write(text,"\n")
  f:close()
end
local function pass(name)
  log[#log+1]="PASS "..name
  write("progress.txt",table.concat(log,"\n"))
end
local function active() return (r.EnumProjects(-1,"")) end
local function guard(expected)
  assert(norm(base)==norm(r.GetResourcePath()) and expected and active()==expected,"unexpected active tab")
  local seen={}
  for i=0,math.huge do
    local p,path=r.EnumProjects(i,"")
    if not p then break end
    assert(owned[p] and norm(path)==norm(owned[p]),"unexpected project or path")
    assert(r.GetPlayStateEx(p)==0,"transport started")
    seen[p]=true
  end
  for p in pairs(owned) do assert(seen[p],"test tab disappeared") end
end
local function close(p)
  guard(p)
  assert(r.EnumProjects(1,"") and r.IsProjectDirty(p)==0,"refuse closing last or dirty tab")
  r.Main_OnCommand(40860,0)
  owned[p]=nil
  guard(active())
end
local function selectTab(p)
  guard(active())
  assert(owned[p])
  r.SelectProjectInstance(p)
  guard(p)
end
local function command(op,id,track,time)
  return r.ReaMier_ProjectCommand(op,id or "",track or 0,time or 0)
end
local function expect(op,id,track,time)
  local err=command(op,id,track,time)
  assert(err=="",op..": "..tostring(err))
end
local function action(name)
  local id=r.NamedCommandLookup("_REAMIER_"..name)
  assert(id>0,"missing "..name)
  r.Main_OnCommand(id,0)
end
local function tabs()
  local result={}
  local data=command("tablabels")
  for row in data:gmatch("[^\n]+") do
    local i,pin,id,name,token,selected=row:match("^(%d+)\t([01])\t([^\t]+)\t([^\t]*)\t(%d+)\t([01])$")
    assert(i and not result[id],"invalid tab snapshot: "..row)
    result[id]={active=selected=="1",locked=pin=="1",name=name,token=token}
  end
  assert(result["@root"],"no Root tab")
  return result
end
local function wait(p,what,ready)
  local limit=r.time_precise()+6
  repeat
    coroutine.yield()
    guard(p)
    assert(r.time_precise()<limit,"timeout: "..what)
  until ready()
end
local function length(item) return r.GetMediaItemInfo_Value(item,"D_LENGTH") end
local function member(root,id)
  local found
  for i=0,r.CountMediaItems(root)-1 do
    local item=r.GetMediaItem(root,i)
    local _,owner=r.GetSetMediaItemInfo_String(item,"P_EXT:ReaMier.composition","",false)
    if owner==id then assert(not found,"duplicate definition") found=item end
  end
  return assert(found,"missing composition member")
end
local function test()
  local root=active()
  owned[root]=""
  guard(root)
  assert(r.CountTracks(root)==0 and r.IsProjectDirty(root)==0)
  assert(r.ReaMier_ProjectCommand and r.ReaMier_ProjectRoot and r.ReaMier_PrepareProject)
  pass("isolated REAPER "..r.GetAppVersion().." ReaMier "..r.ReaMier_GetVersion())
  r.InsertTrackAtIndex(0,false)
  local track=assert(r.GetTrack(root,0))
  assert(r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.kind","video",true))
  -- An unrelated hidden Sound track must keep its visibility and routing.
  r.InsertTrackAtIndex(1,false)
  local sound=assert(r.GetTrack(root,1))
  assert(r.SetMediaTrackInfo_Value(sound,"B_SHOWINTCP",0))
  assert(r.SetMediaTrackInfo_Value(sound,"D_VOL",.31))
  for pos=0,1 do
    local clip=assert(r.AddMediaItemToTrack(sound))
    assert(r.SetMediaItemInfo_Value(clip,"D_POSITION",pos))
    assert(r.SetMediaItemInfo_Value(clip,"D_LENGTH",1))
    local audio=assert(r.AddTakeToMediaItem(clip))
    assert(r.SetMediaItemTake_Source(audio,assert(r.PCM_Source_CreateFromFile(base.."/room.wav"))))
  end
  local item=assert(r.AddMediaItemToTrack(track))
  assert(r.SetMediaItemInfo_Value(item,"D_LENGTH",3))
  local take=assert(r.AddTakeToMediaItem(item))
  assert(r.SetMediaItemTake_Source(take,assert(r.PCM_Source_CreateFromFile(base.."/still.png"))))
  assert(r.ReaMier_SetVideoSize(root,640,360))
  r.SetMediaItemSelected(item,true)
  r.UpdateArrange()
  assert(r.ReaMier_PrepareProject(root),r.ReaMier_GetLastError(root))
  r.GetSet_LoopTimeRange2(root,true,false,.5,1.5,false)
  action("PRECOMPOSE")
  local id=assert(command("list"):match("^([^\t\n]+)\t[^\t]+\t1\t"),"missing new composition")
  assert(length(member(root,id))==3)
  expect("insert",id,1,4)
  assert(command("list"):match("^[^\t]+\t[^\t]+\t2\t"),"second instance missing")
  guard(root)
  r.Main_SaveProjectEx(root,file,8)
  owned[root]=file
  guard(root)
  assert(r.IsProjectDirty(root)==0)
  expect("open",id)
  assert(active()==root and not r.EnumProjects(1,""),"opening a comp created a native project tab")
  guard(root)
  assert(command("scope")==id and tabs()[id].active)
  local function switch(target)
    local undo,redo=r.Undo_CanUndo2(root),r.Undo_CanRedo2(root)
    expect("switchtab",tabs()[target].token)
    guard(root)
    assert(undo==r.Undo_CanUndo2(root) and redo==r.Undo_CanRedo2(root),"switch changed native history")
  end
  local function visible(t) return r.GetMediaTrackInfo_Value(t,"B_SHOWINTCP")~=0 end
  local function chosen() return r.GetSelectedMediaItem(root,0) end
  local function region()
    local a,b=r.GetSet_LoopTimeRange2(root,false,false,0,0,false)
    return a,b
  end
  local function frame()
    local a,b=r.GetSet_ArrangeView2(root,false,0,0)
    return a,b
  end
  local function near(x,y) return math.abs(x-y)<0.0001 end
  local first,last=region()
  assert(near(first,0) and near(last,3),"new composition inherited the parent time selection")
  local target=r.GetMediaItemTrack(member(root,id))
  assert(target~=track and visible(target) and not visible(track),"wrong comp tracks")
  local _,tag=r.GetSetMediaTrackInfo_String(target,"P_EXT:ReaMier.scope","",false)
  assert(tag==id)
  local native=r.GetActiveTake(r.GetTrackMediaItem(track,0))
  assert(r.GetSetMediaItemTakeInfo_String(native,"P_NAME","Native Intro",true))
  r.MarkProjectDirty(root)
  assert(tabs()[id].name=="Native Intro","native rename")
  local name="煙 | Intro"
  local entry="C\t\t5\t"..name
  r.SetProjExtState(root,"ReaMier.Project",id,entry)
  r.MarkProjectDirty(root)
  assert(tabs()[id].name==name)
  pass("one native project + distinct Arrange tracks + native and UTF-8 aliases")
  local lock=r.NamedCommandLookup("_REAMIER_LOCK_VIEWER")
  assert(lock>0 and r.GetToggleCommandStateEx(0,lock)==0)
  action("LOCK_VIEWER")
  assert(tabs()[id].locked and r.GetToggleCommandStateEx(0,lock)==1)
  local function editView(t,a,b,selectItem)
    r.SetEditCurPos2(root,t,false,false)
    r.GetSet_LoopTimeRange2(root,true,false,a,b,false)
    r.GetSet_ArrangeView2(root,true,0,0,a,b+3)
    -- Calling the bulk action in the fixture adds an Undo record of its
    -- own between switches, even with an unmodified project on Windows.
    for i=r.CountSelectedMediaItems(root)-1,0,-1 do
      r.SetMediaItemSelected(r.GetSelectedMediaItem(root,i),false)
    end
    r.SetMediaItemSelected(selectItem,true)
    r.SetOnlyTrackSelected(r.GetMediaItemTrack(selectItem))
  end
  local function verifyView(t,a,b,sel,fr)
    local u,v=region()
    local x,y=frame()
    assert(near(r.GetCursorPositionEx(root),t) and near(u,a) and near(v,b),"cursor/time selection")
    assert(near(x,fr[1]) and near(y,fr[2]),"Arrange zoom/scroll")
    assert(chosen()==sel and r.GetSelectedTrack(root,0)==r.GetMediaItemTrack(sel),"selection")
  end
  editView(1.2,.25,2,member(root,id))
  local compView={frame()}
  local old=tabs()["@root"].token
  local undo=r.Undo_CanUndo2(root)
  switch("@root")
  assert(command("switchtab",old)~="" and command("scope")=="@root")
  assert(visible(track) and not visible(target))
  assert(tabs()[id].locked and not tabs()["@root"].locked)
  editView(4.5,3,5,r.GetTrackMediaItem(track,1))
  local rootView={frame()}
  switch(id)
  verifyView(1.2,.25,2,member(root,id),compView)
  switch("@root")
  verifyView(4.5,3,5,r.GetTrackMediaItem(track,1),rootView)
  assert(undo==r.Undo_CanUndo2(root),"navigation pollutes undo")
  pass("per-scope cursor, time selection, zoom, scroll, tracks/items and stale token")
  -- This disposable profile uses REAPER's dummy audio system and a still.
  guard(root)
  r.Main_OnCommand(1007,0)
  local deadline=r.time_precise()+3
  repeat
    coroutine.yield()
    assert(active()==root and not r.EnumProjects(1,"") and r.time_precise()<deadline,"playback did not advance")
  until r.GetPlayStateEx(root)==1 and r.GetPlayPositionEx(root)>4.52
  local before=r.GetPlayPositionEx(root)
  expect("switchtab",tabs()[id].token)
  assert(command("scope")==id and r.GetPlayStateEx(root)==1)
  assert(near(r.GetCursorPositionEx(root),4.5) and near(region(),3),"switch sought during playback")
  expect("switchtab",tabs()["@root"].token)
  assert(r.GetPlayStateEx(root)==1 and r.GetPlayPositionEx(root)>=before-.01)
  r.Main_OnCommand(1016,0)
  guard(root)
  assert(not visible(sound) and near(r.GetMediaTrackInfo_Value(sound,"D_VOL"),.31))
  assert(r.GetMediaTrackInfo_Value(sound,"B_MAINSEND")==1 and r.GetMediaTrackInfo_Value(sound,"B_MUTE")==0)
  pass("live native transport, hidden Sound track, level, mute and routing preserved")
  switch(id)
  verifyView(1.2,.25,2,member(root,id),compView)
  r.Undo_BeginBlock2(root)
  assert(r.SetMediaItemInfo_Value(member(root,id),"D_LENGTH",2.5))
  r.Undo_EndBlock2(root,"Test shared item", -1)
  assert(length(member(root,id))==2.5)
  action("APPLY_COMPOSITION")
  guard(root)
  assert(command("scope")=="@root")
  assert(r.Undo_CanUndo2(root)=="Test shared item")
  r.Undo_DoUndo2(root)
  assert(length(member(root,id))==3)
  switch(id)
  assert(r.Undo_CanRedo2(root)=="Test shared item","tab switch destroyed redo")
  r.Undo_DoRedo2(root)
  assert(length(member(root,id))==2.5 and tabs()[id].locked)
  assert(command("list"):match("^[^\t]+\t[^\t]+\t2\t"),"shared reference count")
  assert(command("insert",id,0,0)~="","self cycle")
  pass("Undo / Redo across switches + two shared instances + recursive insert rejected")
  switch("@root")
  local late=tabs()[id].token
  r.Main_OnCommand(41929,0)
  local other=active()
  assert(other~=root and r.CountTracks(other)==0)
  owned[other]=""
  guard(other)
  assert(command("switchtab",late)~="" and not tabs()[id] and not tabs()["@root"].locked)
  selectTab(root)
  assert(tabs()[id].locked and r.GetToggleCommandStateEx(0,lock)==1)
  switch(id)
  r.Main_OnCommand(40026,0)
  guard(root)
  assert(r.IsProjectDirty(root)==0 and r.EnumProjects(2,"")==nil)
  pass("Viewer pin isolated by RPP + native Save from comp")
  local retired=tabs()[id].token
  close(root)
  guard(other)
  r.Main_openProject("noprompt:"..file)
  root=active()
  owned={[root]=file}
  guard(root)
  wait(root,"restored comp workspace",function() return command("scope")==id end)
  do
    local panel=assert(loadfile(base.."/UserPlugins/ReaMier/project_panel.lua"))("test")
    local undo,redo,dirty=r.Undo_CanUndo2(root),r.Undo_CanRedo2(root),r.IsProjectDirty(root)
    local rows=panel.load(root):rows("","name",false,"")
    local files=0
    for _,row in ipairs(rows) do
      if row.path then
        assert(row.name=="room.wav" and row.uses==2 and near(row.duration,1) and not row.offline)
        files=files+1
      end
    end
    assert(files==1 and undo==r.Undo_CanUndo2(root) and redo==r.Undo_CanRedo2(root))
    assert(dirty==r.IsProjectDirty(root))
    pass("reopened Sound media appears once, with native history and dirty state intact")
  end
  assert(tabs()[id].name==name and tabs()[id].locked and length(member(root,id))==2.5)
  assert(command("switchtab",retired)~="")
  switch("@root")
  assert(tabs()[id].locked)
  assert(command("closetab",tabs()["@root"].token)~="")
  expect("closetab",tabs()[id].token)
  assert(not tabs()[id] and r.GetToggleCommandStateEx(0,lock)==0)
  expect("open",id)
  assert(not tabs()[id].locked and length(member(root,id))==2.5)
  expect("pintab",tabs()["@root"].token)
  assert(tabs()["@root"].locked and tabs()[id].active)
  expect("closetab",tabs()[id].token)
  assert(tabs()["@root"].active and tabs()["@root"].locked and not r.EnumProjects(1,""))
  action("LOCK_VIEWER")
  assert(not tabs()["@root"].locked)
  pass("RPP reopen + stale token rejected + closing pinned and active tabs + Root protection")
  -- Undo of a full track snapshot can reinstate the view that was active
  -- when that edit happened, even after closing the last comp page.
  expect("open",id)
  r.Undo_BeginBlock2(root)
  r.SetMediaItemInfo_Value(member(root,id),"D_LENGTH",1.75)
  r.Undo_EndBlock2(root,"Edit before closing tab",-1)
  expect("closetab",tabs()[id].token)
  assert(r.Undo_DoUndo2(root)~=0 and length(member(root,id))==2.5)
  wait(root,"Root Arrange after Undo",function()
    return visible(r.GetTrack(root,0)) and not visible(r.GetMediaItemTrack(member(root,id)))
  end)
  assert(command("scope")=="@root" and not tabs()[id])
  assert(r.Undo_CanRedo2(root)=="Edit before closing tab")
  pass("Undo after closing the last comp restores Root tracks and preserves Redo")
  do
    -- Nonzero, off-grid bounds and a gap. An unrelated time selection must
    -- never trim the children or extend the generated composition item.
    for i=r.CountSelectedMediaItems(root)-1,0,-1 do
      r.SetMediaItemSelected(r.GetSelectedMediaItem(root,i),false)
    end
    local lane=r.GetTrack(root,0)
    for _,pair in ipairs({{12.5,2.125},{8.125,1.375}}) do
      local child=assert(r.AddMediaItemToTrack(lane))
      assert(r.SetMediaItemInfo_Value(child,"D_POSITION",pair[1]))
      assert(r.SetMediaItemInfo_Value(child,"D_LENGTH",pair[2]))
      local t=assert(r.AddTakeToMediaItem(child))
      assert(r.SetMediaItemTake_Source(t,assert(r.PCM_Source_CreateFromFile(base.."/still.png"))))
      r.SetMediaItemSelected(child,true)
    end
    r.GetSet_LoopTimeRange2(root,true,false,1,20,false)
    r.SetEditCurPos2(root,0,false,false)
    action("PRECOMPOSE")
    local wrapper=assert(chosen())
    assert(near(r.GetMediaItemInfo_Value(wrapper,"D_POSITION"),8.125) and near(length(wrapper),6.5))
    action("OPEN_COMPOSITION")
    local a,b=region()
    assert(command("scope")~="@root" and near(a,8.125) and near(b,14.625))
    assert(near(r.GetCursorPositionEx(root),8.125))
    switch("@root")
    a,b=region()
    assert(near(a,1) and near(b,20) and near(r.GetCursorPositionEx(root),0))
    pass("tight nonzero precompose, gap retained, source bounds and parent time selection")
  end
  r.Main_SaveProject(root,false)
  -- The launcher reserves toolbar 1 for a pre-existing user action.
  local function shown(id) return r.GetToggleCommandStateEx(0,id) end
  assert(shown(41679)==0 and shown(41680)==0,"unexpected initial toolbar state")
  action("TOOLBAR")
  wait(root,"toolbar 2 open",function() return shown(41680)==1 end)
  action("TOOLBAR")
  coroutine.yield()
  guard(root)
  assert(shown(41680)==1 and shown(41679)==0,"toolbar reopened or user toolbar toggled")
  pass("native toolbar in free slot + repeated show leaves user toolbar alone")
  local undo,redo=r.Undo_CanUndo2(root),r.Undo_CanRedo2(root)
  -- The standalone toolbar is optional. Respect both user choices across
  -- a deferred workspace transition, checking multiple REAPER timer ticks.
  for _,expected in ipairs({1,0}) do
    if expected==0 then
      r.Main_OnCommand(41680,0)
      wait(root,"manual toolbar close",function() return shown(41680)==0 end)
    end
    for _,mode in ipairs({"AUDIO","VIDEO","COMPOSITING","AUDIO"}) do
      action(mode)
      local untilTime=r.time_precise()+.25
      repeat
        coroutine.yield()
        guard(root)
        assert(shown(41680)==expected and shown(41679)==0,"workspace toggled a toolbar")
      until r.time_precise()>=untilTime
      assert(r.GetExtState("ReaMier.UI","mode"):upper()==(mode=="COMPOSITING" and "VIDEO" or mode))
      local video=r.GetToggleCommandStateEx(0,r.NamedCommandLookup("_REAMIER_VIDEO"))
      assert(video==(mode=="AUDIO" and 0 or 1))
      assert(r.GetToggleCommandStateEx(0,r.NamedCommandLookup("_REAMIER_COMPOSITING"))==video)
      assert(r.GetExtState("ReaMier.UI","running.log")=="","log should stay hidden")
    end
  end
  assert(r.Undo_CanUndo2(root)==undo and r.Undo_CanRedo2(root)==redo)
  pass("workspace modes preserve manual toolbar visibility, user toolbar and native history")
  write("success.txt",table.concat(log,"\n"))
  r.Main_OnCommand(40004,0)
end
local co=coroutine.create(test)
local function pump()
  local ok,err=coroutine.resume(co)
  if not ok then write("failure.txt",debug.traceback(co,tostring(err)))
  elseif coroutine.status(co)~="dead" then r.defer(pump) end
end
r.defer(pump)
