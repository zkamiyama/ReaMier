-- SPDX-License-Identifier: GPL-3.0-or-later
-- Run in a disposable -newinst -new -cfgfile REAPER instance only.
local r=reaper
local root=os.getenv("REAMIER_INLINE_TEST_ROOT")
local function norm(path) return (path or ""):gsub("\\","/"):gsub("/+$",""):lower() end
if not norm(root):match("/reamier%-inline%-[^/]+$") or norm(root)~=norm(r.GetResourcePath()) then return end
local project,initial=r.EnumProjects(-1,"")
local fixture=root.."/inline.rpp"
if not project or initial~="" or r.EnumProjects(1,"") or r.GetPlayStateEx(project)~=0 or
   r.IsProjectDirty(project)~=0 or r.CountTracks(project)~=0 or r.file_exists(fixture) then return end
local function guard()
  local p,path=r.EnumProjects(-1,"")
  assert(norm(r.GetResourcePath())==norm(root) and p==project and not r.EnumProjects(1,"") and
    r.GetPlayStateEx(p)==0 and (path=="" or norm(path)==norm(fixture)),"Unexpected session or transport")
end
local log={}
local function write(file,text)
  local out=assert(io.open(root.."/"..file,"w"))
  out:write(text,"\n")
  out:close()
end
local function pass(label)
  log[#log+1]="PASS "..label
  write("progress.txt",table.concat(log,"\n"))
end
local function tick()
  coroutine.yield()
  guard()
end
local function action(name)
  guard()
  local id=r.NamedCommandLookup("_REAMIER_"..name)
  assert(id>0,"Missing action "..name)
  r.Main_OnCommand(id,0)
end
local api=r.ReaMier_InlineSettings
local function open(name,owner)
  owner=owner or "controls"
  action(name)
  local id=api("poll",owner,"")
  assert(id:match("^%d+$"),"Missing "..owner.." draft for "..name)
  local form=api("open",id,"")
  assert(form:find("\n",1,true),"Empty "..name.." form")
  return id,form
end
local function apply(id,text)
  local err=api("apply",id,text)
  assert(err=="",err)
end
local function takeField(key)
  local item=assert(r.GetMediaItem(project,0),"No text item")
  local take=assert(r.GetActiveTake(item),"No active take")
  local _,value=r.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier."..key,"",false)
  return value
end
local function test()
  pass("isolated REAPER "..r.GetAppVersion().." ReaMier "..r.ReaMier_GetVersion())
  assert(api and r.ReaMier_FontFamilies,"Missing extension APIs")
  local deadline=r.time_precise()+15
  local families=r.ReaMier_FontFamilies(1)
  while families=="" do
    tick()
    assert(r.time_precise()<deadline,"Font scan timed out")
    families=r.ReaMier_FontFamilies(0)
  end
  assert(families:sub(1,2)=="1\n" and utf8.len(families),"Invalid font response")
  local count,seen=0,{}
  for name in families:sub(3):gmatch("[^\n]+") do
    assert(#name<=256 and not seen[name] and name:sub(1,1)~="@" and not name:find("%c"))
    count,seen[name]=count+1,true
  end
  assert(count>0 and r.ReaMier_FontFamilies(0)==families,"Font snapshot did not persist")
  pass("system font scan and cache, "..count.." families")

  local undo=r.Undo_CanUndo2(project)
  local scale=r.GetExtState("ReaMier.Appearance","uiScale")
  local id,form=open("UI_SCALE","inspector")
  tick()
  assert(form:find("\tint\t1\t75\t200",1,true),"Missing drag range")
  assert(api("apply",id,"201")~="","Scale above maximum accepted")
  api("cancel",id,"")
  tick()
  tick()
  assert(r.GetExtState("ReaMier.Appearance","uiScale")==scale and r.Undo_CanUndo2(project)==undo)
  pass("standalone inspector validation and cancel")

  r.SetExtState("ReaMier.UI","mode","Video",false)
  r.SetExtState("ReaMier.UI","layout2.Video.controls","0",false)
  action("SHOW_EFFECTS")
  tick()
  assert(r.GetExtState("ReaMier.UI","controls")=="1","Effect Controls did not open")
  do
    local key="video_sync_offset_ms"
    local previous=r.GetExtState("ReaMier",key)
    local saved=r.GetExtState("ReaMier","performance")
    local cache=r.GetExtState("ReaMier","viewer_cache_parent")
    local revision=r.GetProjectStateChangeCount(project)
    local function preview(expected)
      local draft,description=open("PERFORMANCE")
      local values={}
      for value in description:gmatch("\n[^\t\n]+\t([^\t]*)\t") do values[#values+1]=value end
      assert(#values==7 and values[7]==expected,"Missing global video offset")
      assert(description:find("Video sync (ms)\t"..expected.."\tint\t1\t-500\t500",1,true))
      return draft,table.concat(values,"\n",1,6).."\n"
    end
    r.DeleteExtState("ReaMier",key,true)
    local draft,wire=preview("0")
    for _,bad in ipairs({"501","-501","1.1","1ms",""}) do
      assert(api("apply",draft,wire..bad)~="" and r.GetExtState("ReaMier",key)=="")
    end
    api("cancel",draft,"")
    draft,wire=preview("0")
    r.SetExtState("ReaMier",key,"-1",true)
    assert(api("apply",draft,wire.."25")~="" and r.GetExtState("ReaMier",key)=="-1")
    api("cancel",draft,"")
    for _,nextValue in ipairs({"-500","+1","500","0"}) do
      draft,wire=preview(r.GetExtState("ReaMier",key))
      apply(draft,wire..nextValue)
      assert(r.GetExtState("ReaMier",key)==tostring(tonumber(nextValue)))
    end
    assert(r.GetExtState("ReaMier","performance")==saved and r.GetExtState("ReaMier","viewer_cache_parent")==cache)
    assert(r.Undo_CanUndo2(project)==undo and r.GetProjectStateChangeCount(project)==revision)
    assert(r.GetProjExtState(project,"ReaMier",key)==0)
    if previous=="" then r.DeleteExtState("ReaMier",key,true)
    else r.SetExtState("ReaMier",key,previous,true) end
    pass("global video offset, rollback, stale form, no cache settings, project or Undo changes")
  end
  local previous=open("PERFORMANCE")
  id=open("VIDEO_SIZE")
  assert(previous~=id,"Different settings reused one draft token")
  tick()
  api("cancel",previous,"")
  assert(api("poll","controls","")==id,"Stale token dismissed a newer draft")
  assert(api("apply",id,"9999\n360")~="","Oversized canvas accepted")
  assert(r.Undo_CanUndo2(project)==undo,"Validation created Undo")
  apply(id,"640\n360")
  assert(r.ReaMier_GetCompositionSize(project)=="640 360","Dimension commit missing")
  pass("in-panel token replacement, validation and canvas edit")

  undo=r.Undo_CanUndo2(project)
  id=open("CREATE_TEXT")
  tick()
  api("cancel",id,"")
  assert(r.CountTracks(project)==0 and r.Undo_CanUndo2(project)==undo,"Cancelled text changed project")
  local caption="日本語, A|B"
  id=open("CREATE_TEXT")
  tick()
  apply(id,caption)
  local encoded=caption:gsub(".",function(c) return ("%02x"):format(c:byte()) end)
  assert(takeField("videoStack"):lower():find(" "..encoded.." ",1,true),"Caption is not lossless")
  assert(r.GetExtState("ReaMier.Motion","caption")=="","Caption leaked outside insert")
  assert(r.CountTracks(project)==1 and r.Undo_DoUndo2(project)~=0 and r.CountTracks(project)==0,"Text not one undo")
  assert(r.Undo_DoRedo2(project)~=0 and r.CountTracks(project)==1,"Missing redo")
  tick()
  pass("UTF-8 text, punctuation, cancel, Undo and Redo")

  local item=assert(r.GetMediaItem(project,0))
  r.SetMediaItemSelected(item,true)
  id=open("FEEDBACK")
  r.SetMediaItemSelected(item,false)
  assert(api("apply",id,"0.25")~="" and takeField("feedback")=="","Wrong selection was edited")
  api("cancel",id,"")
  r.SetMediaItemSelected(item,true)
  id=open("FEEDBACK")
  apply(id,"0.25")
  assert(tonumber(takeField("feedback"))==.25)
  pass("stale selection rejection and numeric commit")

  local stack=takeField("videoStack")
  r.Main_SaveProjectEx(project,fixture,8)
  guard()
  assert(r.IsProjectDirty(project)==0 and r.file_exists(fixture))
  r.Main_openProject("noprompt:"..fixture)
  project=r.EnumProjects(-1,"")
  tick()
  assert(stack==takeField("videoStack") and tonumber(takeField("feedback"))==.25,"Failed round trip")
  pass("save and reopen")
end
local function finish(ok,errorMessage)
  write(ok and "success.txt" or "failure.txt",ok and table.concat(log,"\n") or errorMessage)
  guard()
  r.SetExtState("ReaMier.UI","mode","Audio",false)
  if r.IsProjectDirty(project)~=0 then
    if r.file_exists(fixture) then r.Main_SaveProject(project,false)
    else r.Main_SaveProjectEx(project,fixture,8) end
  end
  guard()
  if r.IsProjectDirty(project)==0 then r.Main_OnCommand(40004,0) end
end
local co=coroutine.create(test)
local function pump()
  local ok,err=coroutine.resume(co)
  if not ok then finish(false,debug.traceback(co,tostring(err)))
  elseif coroutine.status(co)=="dead" then finish(true)
  else r.defer(pump) end
end
r.defer(pump)
