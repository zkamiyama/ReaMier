-- SPDX-License-Identifier: GPL-3.0-or-later
-- Only for a disposable REAPER -newinst -new -cfgfile profile.
local r=reaper
local root=os.getenv("REAMIER_INLINE_TEST_ROOT")
local function norm(path) return (path or ""):gsub("\\","/"):gsub("/+$",""):lower() end
if not norm(root):match("/reamier%-inline%-[^/]+$") or norm(root)~=norm(r.GetResourcePath()) then return end
local project,initial=r.EnumProjects(-1,"")
local fixture=root.."/composition-settings.rpp"
if not project or initial~="" or r.EnumProjects(1,"") or r.GetPlayStateEx(project)~=0 or
   r.IsProjectDirty(project)~=0 or r.CountTracks(project)~=0 or r.file_exists(fixture) then return end
local function guard()
  local p,path=r.EnumProjects(-1,"")
  assert(norm(r.GetResourcePath())==norm(root) and p==project and not r.EnumProjects(1,"") and
    r.GetPlayStateEx(p)==0 and (path=="" or norm(path)==norm(fixture)),"Unexpected session or transport")
end
local function tick(n)
  for i=1,n or 1 do coroutine.yield() guard() end
end
local log={}
local function write(file,text)
  assert(norm(r.GetResourcePath())==norm(root))
  local out=assert(io.open(root.."/"..file,"w"))
  out:write(text,"\n")
  out:close()
end
local function pass(label)
  log[#log+1]="PASS "..label
  write("progress.txt",table.concat(log,"\n"))
end
local function action(name)
  guard()
  local id=r.NamedCommandLookup("_REAMIER_"..name)
  assert(id>0,"Missing action "..name)
  r.Main_OnCommand(id,0)
end
local function command(op,id,index,time)
  guard()
  return r.ReaMier_ProjectCommand(op,id or "",index or 0,time or 0)
end
local function expect(...)
  local err=command(...)
  assert(err=="",err)
end
local function stored(key)
  local _,v=r.GetProjExtState(project,"ReaMier",key)
  return v or ""
end
local api=r.ReaMier_InlineSettings
local function poll() return api("poll","inspector","") end
local function open(name,target)
  if target~=nil then expect("settings",target) else action(name) end
  local id=poll()
  assert(id:match("^%d+$") and api("poll","controls","")=="","Missing settings popup")
  local title,rows=api("open",id,""):match("^([^\n]+)\n(.+)$")
  assert(title and title:match("^Composition settings"),"Unexpected settings title")
  local values={}
  for row in rows:gmatch("[^\n]+") do
    local value=assert(row:match("^[^\t]+\t([^\t]*)\t"),"Malformed field")
    values[#values+1]=value
  end
  assert(#values==9,"Expected 9 settings fields")
  tick()
  assert(poll()==id,"Popup closed before editing")
  return id,values
end
local function submit(id,values,reject)
  guard()
  assert(poll()==id,"Draft was lost")
  local err=api("apply",id,table.concat(values,"\n"))
  if reject then
    assert(err~="" and poll()==id,"Invalid or stale settings accepted")
  else
    assert(err=="",err)
    assert(poll()=="","Apply left a pending draft")
    tick(2)
  end
end
local function cancel(id)
  api("cancel",id,"")
  assert(poll()=="","Cancel left a pending draft")
  tick(2)
end
local function canvas() return r.ReaMier_GetCompositionSize(project) end
local function settings()
  pass("isolated REAPER "..r.GetAppVersion().." ReaMier "..r.ReaMier_GetVersion())
  assert(api and r.ReaMier_ProjectCommand and r.ReaMier_GetCompositionSize,"Missing extension APIs")
  local section=r.SectionFromUniqueID(0)
  local shortcut=r.NamedCommandLookup("_REAMIER_COMP_SETTINGS")
  local bound,desc=r.GetActionShortcutDesc(section,shortcut,0,"")
  assert(bound and desc=="Ctrl+K","Expected Ctrl+K in clean Main section, got "..tostring(desc))
  local pre=r.NamedCommandLookup("_REAMIER_PRECOMPOSE")
  local assigned,chord=r.GetActionShortcutDesc(section,pre,0,"")
  assert(assigned and chord=="Ctrl+Shift+P","Expected Ctrl+Shift+P, got "..tostring(chord))
  pass("Ctrl+Shift+P registered for Pre-compose in Main")
  pass("Ctrl+K registered for Composition Settings in Main")
  r.SetExtState("ReaMier.UI","mode","Video",false)
  r.SetExtState("ReaMier.UI","layout2.Video.controls","0",false)
  action("SHOW_EFFECTS")
  tick(3)
  assert(r.GetExtState("ReaMier.UI","controls")=="1","Effect Controls did not open")
  local original,undo=canvas(),r.Undo_CanUndo2(project)
  local id,v=open("COMP_SETTINGS") -- No selection in Root opens project settings.
  assert(v[1].." "..v[2]==original and table.concat(v,",",3)=="default,default,,,,inherit,inherit")
  submit(id,v)
  assert(stored("working.")=="" and stored("ocio_display")=="" and r.IsProjectDirty(project)==0
    and r.Undo_CanUndo2(project)==undo,"No-op changed a default project")
  id,v=open("PROJECT_SETTINGS")
  v[1],v[2],v[3],v[4]="640","360","10","linear"
  submit(id,v,true)
  v[1],v[3]="9999","16f"
  submit(id,v,true)
  cancel(id)
  assert(canvas()==original and stored("working.")=="" and r.Undo_CanUndo2(project)==undo)
  pass("Project fallback, untouched defaults, invalid color and size, cancellation")

  id,v=open("PROJECT_SETTINGS")
  v[1],v[2]="640","360"
  submit(id,v)
  assert(canvas()=="640 360" and stored("working.")=="" and stored("ocio_display")=="",
    "Size-only change enabled color management")
  id,v=open(nil,"")
  v[1],v[2],v[3],v[4]="720","404","16f","linear"
  submit(id,v)
  assert(canvas()=="720 404" and stored("working.")=="16f,linear")
  assert(r.Undo_DoUndo2(project)~=0 and canvas()=="640 360" and stored("working.")=="",
    "Combined canvas and profile edit was not one Undo")
  assert(r.Undo_DoRedo2(project)~=0 and canvas()=="720 404" and stored("working.")=="16f,linear",
    "Combined settings Redo failed")
  tick(2)
  pass("Project panel route, dimensions, working profile, combined Undo and Redo")

  action("CREATE_TEXT")
  local text=api("poll","controls","")
  assert(text:match("^%d+$"),"Missing text draft")
  local err=api("apply",text,"色空間テスト")
  assert(err=="" and r.CountSelectedMediaItems(project)==1,err)
  tick(2)
  action("PRECOMPOSE")
  local comp=assert(command("list"):match("^([^\t\n]+)\t[^\t]+\t1\t"),"Missing composition")
  local key="working."..comp
  local item=assert(r.GetSelectedMediaItem(project,0))
  id,v=open("COMP_SETTINGS")
  v[8],v[9]="32f","inherit"
  r.SetMediaItemSelected(item,false)
  submit(id,v,true)
  cancel(id)
  assert(stored(key)=="" and stored("working.")=="16f,linear","Stale selection changed profile")
  r.SetMediaItemSelected(item,true)
  id,v=open("COMP_SETTINGS")
  v[8]="32f"
  submit(id,v)
  assert(stored(key)=="32f,inherit" and stored("working.")=="16f,linear","Shared depth override")
  pass("Selected composition, stale selection rejection and inherited space")

  expect("insert",comp,0,6)
  assert(command("list"):match("^[^\t]+\t[^\t]+\t2\t"),"Second instance missing")
  r.SetMediaItemSelected(assert(r.GetSelectedMediaItem(project,0)),false)
  assert(r.CountSelectedMediaItems(project)==0)
  id,v=open(nil,comp)
  assert(v[8]=="32f" and v[9]=="inherit")
  v[8],v[9]="inherit","rec709"
  submit(id,v)
  assert(stored(key)=="inherit,rec709" and command("scope")=="@root" and r.CountSelectedMediaItems(project)==0)
  assert(r.Undo_DoUndo2(project)~=0 and stored(key)=="32f,inherit","Shared profile Undo failed")
  assert(r.Undo_DoRedo2(project)~=0 and stored(key)=="inherit,rec709","Shared profile Redo failed")
  tick(2)
  pass("Project panel edits a shared source by ID without selecting or opening it")

  expect("open",comp)
  tick(2)
  assert(command("scope")==comp)
  id,v=open("COMP_SETTINGS")
  assert(v[3]=="16f" and v[4]=="linear" and v[8]=="inherit" and v[9]=="rec709")
  v[9]="inherit"
  submit(id,v)
  assert(stored(key)=="" and stored("working.")=="16f,linear","Full inheritance failed")
  id,v=open("COMP_SETTINGS")
  v[8],v[9]="16","srgb"
  submit(id,v)
  assert(stored(key)=="16,srgb" and canvas()=="720 404" and command("scope")==comp)
  pass("Active composition honors independent inheritance and clears redundant overrides")

  r.Main_SaveProjectEx(project,fixture,8)
  guard()
  assert(r.IsProjectDirty(project)==0 and r.file_exists(fixture))
  r.Main_openProject("noprompt:"..fixture)
  project=r.EnumProjects(-1,"")
  tick(3)
  assert(canvas()=="720 404" and stored("working.")=="16f,linear" and stored(key)=="16,srgb")
  assert(command("scope")==comp and command("list"):match("^[^\t]+\t[^\t]+\t2\t"))
  id,v=open("COMP_SETTINGS")
  assert(v[1]=="720" and v[2]=="404" and v[3]=="16f" and v[4]=="linear" and v[8]=="16" and v[9]=="srgb")
  cancel(id)
  pass("Save and reopen retained project, active shared composition and both instances")
end
local function finish(ok,message)
  write(ok and "success.txt" or "failure.txt",ok and table.concat(log,"\n") or message)
  guard()
  if api and poll()~="" then api("cancel",poll(),"") end
  r.SetExtState("ReaMier.UI","mode","Audio",false)
  if r.IsProjectDirty(project)~=0 then
    if r.file_exists(fixture) then r.Main_SaveProject(project,false)
    else r.Main_SaveProjectEx(project,fixture,8) end
  end
  guard()
  if r.IsProjectDirty(project)==0 then r.Main_OnCommand(40004,0) end
end
local co=coroutine.create(settings)
local function pump()
  local ok,err=coroutine.resume(co)
  if not ok then finish(false,debug.traceback(co,tostring(err)))
  elseif coroutine.status(co)=="dead" then finish(true)
  else r.defer(pump) end
end
r.defer(pump)
