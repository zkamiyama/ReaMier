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
    local i,pin,id,name,token=row:match("^(%d+)\t([01])\t([^\t]+)\t([^\t]*)\t(%d+)$")
    assert(i and not result[id],"invalid tab snapshot: "..row)
    result[id]={project=r.EnumProjects(tonumber(i),""),locked=pin=="1",name=name,token=token}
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
local function change(editor,value)
  guard(editor)
  assert(r.CountMediaItems(editor)==1)
  assert(r.SetMediaItemInfo_Value(r.GetMediaItem(editor,0),"D_LENGTH",value))
  r.MarkProjectDirty(editor)
  assert(r.IsProjectDirty(editor)~=0)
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
  local item=assert(r.AddMediaItemToTrack(track))
  assert(r.SetMediaItemInfo_Value(item,"D_LENGTH",3))
  local take=assert(r.AddTakeToMediaItem(item))
  assert(r.SetMediaItemTake_Source(take,assert(r.PCM_Source_CreateFromFile(base.."/still.png"))))
  assert(r.ReaMier_SetVideoSize(root,640,360))
  r.SetMediaItemSelected(item,true)
  r.UpdateArrange()
  assert(r.ReaMier_PrepareProject(root),r.ReaMier_GetLastError(root))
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
  local editor=active()
  assert(editor~=root and r.ReaMier_ProjectRoot(editor)==root)
  owned[editor]=""
  guard(editor)
  pass("precompose + two references + native editor")
  local before=tabs()[id].name
  local reference
  for i=0,r.CountMediaItems(root)-1 do
    local take=r.GetActiveTake(r.GetMediaItem(root,i))
    local _,layer=r.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.layer","",false)
    if layer:find(id,1,true) then reference=take break end
  end
  assert(reference and before~="Native Intro")
  assert(r.GetSetMediaItemTakeInfo_String(reference,"P_NAME","Native Intro",true))
  r.MarkProjectDirty(root)
  assert(command("list"):find("Native Intro",1,true),"catalog rename")
  assert(tabs()[id].name=="Native Intro","stale native take name")
  pass("renaming the first REAPER take updates an open tab")
  local name="煙 | Intro"
  local entry="C\t\t5\t"..name
  r.SetProjExtState(root,"ReaMier.Project",id,entry)
  r.MarkProjectDirty(root)
  local lock=r.NamedCommandLookup("_REAMIER_LOCK_VIEWER")
  assert(lock>0 and r.GetToggleCommandStateEx(0,lock)==0,"lock should start off")
  action("LOCK_VIEWER")
  local rows=tabs()
  assert(rows[id].name==name and rows[id].project==editor and rows[id].locked)
  assert(rows["@root"].project==root and not rows["@root"].locked)
  assert(r.GetToggleCommandStateEx(0,lock)==1,"lock state did not refresh")
  pass("renamed UTF-8 composition + Viewer target + native toggle")
  wait(editor,"active editor",function() return r.IsProjectDirty(editor)==0 end)
  change(editor,2.5)
  selectTab(root)
  wait(root,"editor to Root handoff",function()
    return length(member(root,id))==2.5 and r.IsProjectDirty(editor)==0
  end)
  assert(tabs()[id].locked and r.IsProjectDirty(root)~=0)
  assert(r.Undo_CanUndo2(root)=="Edit ReaMier composition","unexpected Root undo")
  r.Undo_DoUndo2(root)
  assert(length(member(root,id))==3,"Root undo")
  r.Undo_DoRedo2(root)
  assert(length(member(root,id))==2.5,"Root redo")
  pass("native switch sync + Root Undo/Redo")
  guard(root)
  assert(command("switchtab","invalid")~="" and active()==root)
  expect("switchtab",tabs()[id].token)
  guard(editor)
  change(editor,2)
  local original=member(root,id)
  assert(r.SetMediaItemInfo_Value(original,"D_LENGTH",2.75))
  local conflict=command("switchtab",tabs()["@root"].token)
  assert(conflict:find("Root content changed",1,true),conflict)
  guard(editor)
  assert(length(original)==2.75 and length(r.GetMediaItem(editor,0))==2 and r.IsProjectDirty(editor)~=0)
  assert(r.SetMediaItemInfo_Value(original,"D_LENGTH",2.5))
  pass("external Root edit blocks conflicting menu switch and retains both versions")
  expect("switchtab",tabs()["@root"].token)
  guard(root)
  assert(length(member(root,id))==2 and r.IsProjectDirty(editor)==0,"popup did not flush synchronously")
  expect("open",id)
  guard(editor)
  pass("invalid token rejected + guarded popup switch + editor reuse")
  r.Main_OnCommand(41929,0) -- new project tab, ignoring project templates
  local other=active()
  assert(not owned[other] and r.CountTracks(other)==0 and r.IsProjectDirty(other)==0)
  owned[other]=""
  guard(other)
  selectTab(editor)
  wait(editor,"editor active again",function() return r.IsProjectDirty(editor)==0 end)
  change(editor,1.5)
  local foreign=tabs()["@root"].token
  selectTab(other)
  wait(other,"handoff to unrelated project",function()
    return length(member(root,id))==1.5 and r.IsProjectDirty(editor)==0
  end)
  assert(command("switchtab",foreign)~="" and active()==other)
  local unrelated=tabs()
  assert(not unrelated[id] and not unrelated["@root"].locked and r.GetToggleCommandStateEx(0,lock)==0)
  assert(r.CountTracks(other)==0 and r.IsProjectDirty(other)==0)
  pass("cross-project handoff + Viewer isolation + foreign token rejected")
  selectTab(editor)
  assert(tabs()[id].locked,"lost Viewer on return")
  change(editor,1.25)
  r.Main_OnCommand(40026,0) -- Save from the active editor
  guard(editor)
  assert(r.IsProjectDirty(root)==0 and r.IsProjectDirty(editor)==0)
  assert(length(member(root,id))==1.25)
  local closed=tabs()[id].token
  close(editor)
  selectTab(root)
  wait(root,"closed pin released",function() return r.GetToggleCommandStateEx(0,lock)==0 end)
  assert(command("switchtab",closed)~="" and active()==root and not tabs()[id])
  pass("editor Save to Root + closed pin and token invalidation")
  close(root)
  guard(other)
  assert(not r.EnumProjects(1,"") and r.IsProjectDirty(other)==0 and r.CountTracks(other)==0)
  r.Main_openProject("noprompt:"..file)
  root=active()
  owned={[root]=file}
  guard(root)
  assert(length(member(root,id))==1.25)
  local _,value=r.GetProjExtState(root,"ReaMier.Project",id)
  assert(value==entry,"name lost on reload")
  expect("open",id)
  editor=active()
  assert(editor~=root and r.ReaMier_ProjectRoot(editor)==root)
  owned[editor]=""
  guard(editor)
  assert(length(r.GetMediaItem(editor,0))==1.25)
  assert(tabs()[id].name==name and not tabs()[id].locked)
  close(editor)
  guard(root)
  assert(not r.EnumProjects(1,"") and r.IsProjectDirty(root)==0)
  pass("RPP reopen + name and content + no inherited pin")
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
