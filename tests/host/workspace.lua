-- SPDX-License-Identifier: GPL-3.0-or-later
-- The native workspace actions must work even with no gfx window or active project.
local savedHost,savedGfx=reaper,gfx
local vars,actions={},{}
local deferred,choice,mixer=nil,0,1
local ids={_REAMIER_SHOW_EFFECTS=1,_REAMIER_PROJECT_PANEL=2,_REAMIER_SHOW_VIEWER=3,
  _REAMIER_SHOW_COMMAND_LOG=4,_REAMIER_RESET_WORKSPACE=5,_REAMIER_UI_SCALE=6,_REAMIER_SHOW_EASING=7}
reaper={
  GetExtState=function(section,k)
    if section=="ReaMier.Appearance" then return "" end
    assert(section=="ReaMier.UI")
    return vars[k] or ""
  end,
  SetExtState=function(section,k,v,persist)
    assert(section=="ReaMier.UI")
    assert(k=="running.easing" or k=="mixer.hidden" or k=="mode" or k=="tabs.request" or k=="layout.request" or k:match("%.slot$") or k:match("^layout2%."))
    local persistent=k:match("%.slot$") or k:match("^layout2%.")
    assert(persist==(persistent~=nil))
    vars[k]=v
  end,
  NamedCommandLookup=function(k)return assert(ids[k],"unexpected action "..k) end,
  Main_OnCommand=function(id)actions[#actions+1]=id end,
  GetToggleCommandState=function(id) assert(id==40078) return mixer end,
  GetMousePosition=function() return -710,170 end,
  ReaMier_ReadCommandLog=function() error("do not poll from a workspace action") end,
  DockGetPosition=function(i) return i==3 and 2 or -1 end,
  defer=function(f)assert(not deferred,"workspace must not start a permanent loop") deferred=f end,
}
local menus=0
gfx={
  init=function() error("a workspace action must not open a Timeline window") end,
  showmenu=function(labels)
    menus=menus+1
    assert(vars["layout.request"]=="","clear transient request before opening menu")
    assert(gfx.x==-710 and gfx.y==170,"native menu uses screen coordinates")
    assert(labels:find("Window set 03",1,true) and labels:find("Reset Workspace",1,true))
    assert(not labels:find("Dock or float",1,true))
    return choice
  end,
}
local function run(expected)
  actions={}
  dofile("tools/workspace.lua")
  assert(table.concat(actions,",")==expected,table.concat(actions,",").." expected "..expected)
  assert(deferred,"suppress automatic ReaScript undo")
  deferred()
  deferred=nil
end

run("40078,2,1,7,3")
assert(vars.mode=="Video" and menus==0 and not vars.running)
vars.mode="Audio"
mixer=0
run("40078")
assert(vars["mixer.hidden"]=="")
-- The user had already hidden the mixer. Audio must not turn it back on.
vars.mode="Video"
vars["layout2.Video.easing.hidden"]="1"
run("2,1,3")
vars["layout2.Video.easing.hidden"]=""
vars["running.easing"]="1"
run("2,1,3")
vars["running.easing"]=""
vars.mode="Audio"
run("")
vars.mode="Compositing"
vars["Compositing.slot"]="1"
vars["Video.slot"]="2"
run("40455,2,1,3")
assert(vars.mode=="Video" and vars["Compositing.slot"]=="1")
vars.project,vars.controls,vars["running.log"]="1","1","1"
run("40455,3")
vars["running.log"]=""
vars["running.easing"]="1"
for _,slot in ipairs({"-1","4","1.5","broken"}) do
  vars["Video.slot"]=slot
  run("3") -- Invalid values must never execute an unrelated REAPER action.
end
vars["Video.slot"]="2"
local function layout(n,expected)
  local before=menus
  choice=n
  vars["layout.request"]="1"
  run(expected)
  assert(menus==before+1)
end
layout(0,"")
assert(vars["Video.slot"]=="2")
layout(1,"3")
assert(vars["Video.slot"]=="0")
for n=1,3 do
  layout(n+1,tostring(40453+n)..",3")
  assert(vars["Video.slot"]==tostring(n) and vars["Compositing.slot"]=="1")
end
layout(5,"5")
layout(6,"6")
run("40456,3")
assert(menus==7)

-- One native RPP contains all of these composition tabs. Menu selection,
-- pinning and closing are based on the exact snapshot token, not the index.
local token="9007199254740993"
local expectedOp,expectedToken,err,message=nil,nil,""
local function snapshot(root)
  return "0\t1\t@root\tRoot\t125\t"..(root and "1" or "0").."\n"..
    "1\t0\tkey\t煙|Title\t"..token.."\t"..(root and "0" or "1").."\n"..
    "2\t0\talt\t!#<>Intro & FX\t128\t0\n"
end
local data=snapshot(false)
reaper.EnumProjects=function() error("composition menu must not resolve native tab indexes") end
reaper.ReaMier_ProjectCommand=function(op,id)
  if op=="tablabels" then return data end
  assert(op==expectedOp and expectedToken and id==expectedToken,"stale or unexpected tab action")
  expectedToken=nil
  return err
end
reaper.ShowMessageBox=function(text)message=text end
gfx.showmenu=function(labels)
  assert(vars["tabs.request"]=="")
  local items={}
  for name in labels:gmatch("[^|]+") do items[#items+1]=name end
  local root=data==snapshot(true)
  assert(#items==(root and 4 or 5) and items[1]:find("Viewer: Root",1,true))
  assert((items[1]:sub(1,1)=="!")==root and (items[2]:sub(1,1)=="!")~=root)
  assert(items[2]:find("煙",1,true) and items[2]:find("Title",1,true))
  assert(not items[3]:match("^[!#<>]") and items[3]:find("Intro && FX",1,true))
  assert(items[4]:find(root and "Unpin Viewer" or "Pin Viewer",1,true))
  assert(root or items[5]:find("Close",1,true))
  return choice
end
local function tabs(n,op,want)
  choice=n
  expectedOp,expectedToken=op,want
  vars["tabs.request"]="1"
  run("")
  assert(not expectedToken)
end
tabs(0)
tabs(3,"switchtab","128")
tabs(4,"pintab",token)
tabs(5,"closetab",token)
assert(message==nil)
err="The selected composition was closed."
tabs(2,"switchtab",token)
assert(message==err)
err,message="",nil
data=snapshot(true)
tabs(4,"pintab","125")
assert(message==nil)
data="No Root project"
tabs(0)
assert(message==data)
run("40456,3")

-- Exercise the actual gfx controllers, including a reset racing the old exit callback.
local layoutModule=assert(loadfile("tools/workspace.lua"))("test")
assert(layoutModule.dock(2)==769 and layoutModule.dock(3)==0)
assert(layoutModule.docked("project","Video")==769,"missing side must fall back to attached docker")
-- Preserve visible panels. A bottom strip can be just 59 px tall.
do
  local base="layout2.Video."
  for i,role in ipairs({"project","viewer","controls"}) do vars[base.."default."..role]=tostring(i+10) end
  reaper.DockGetPosition=function(i) return i>=11 and i<=14 and 2 or 0 end
  assert(layoutModule.docked("easing","Video")==1+14*256,"Use the spare fourth top docker")
  vars[base.."controls"]=tostring(1+14*256)
  assert(layoutModule.docked("easing","Video")==0,"Do not cover a saved control panel or fall back to the bottom")
  vars[base.."controls"]=nil
  vars[base.."viewer"]="14"
  assert(layoutModule.docked("easing","Video")==0,"Native Viewer stores the docker index directly")
  vars[base.."viewer"]=nil
  reaper.DockGetPosition=function(i) return i>=11 and i<=13 and 2 or i==4 and 3 or 0 end
  assert(layoutModule.docked("easing","Video")==1+4*256,"Prefer a free right docker to the bottom")
  for _,role in ipairs({"project","viewer","controls"}) do vars[base.."default."..role]=nil end
end
reaper.DockGetPosition=function(i)return i end
local position
gfx.init=function(_,_,_,v) position=v end
gfx.dock=function(v) if v>=0 then position=v end return position end
for _,role in ipairs({"project","controls","easing","log"}) do
  vars.mode="Video"
  local a="layout2.Video."
  local b="layout2.Compositing."
  vars[a.."default."..role]="1"
  vars[b.."default."..role]="3"
  vars[a..role]="1025" -- floating docker must never win over an attached one
  local sync,save=layoutModule.panel(role,"test",100,100)
  assert(position==257)
  position=513
  vars.mode="Compositing"
  sync()
  assert(position==513 and vars[a..role]=="513" and not vars[b..role])
  vars.mode="Video"
  sync()
  assert(position==513)
  vars[a..role]=""
  vars[a.."epoch"]=role
  save()
  assert(vars[a..role]=="")
  sync()
  assert(position==257)
  position=0
  save()
  assert(vars[a..role]=="0" and not vars[b..role])
  vars.mode="Audio"
  assert(not sync())
end
for mask=0,15 do
  local video,builtin,running,opt=mask&1~=0,mask&2~=0,mask&4~=0,mask&8~=0
  vars["running.log"]=running and "1" or ""
  vars["layout2.Video.log.hidden"]=opt and "0" or ""
  assert(layoutModule.showLogInWorkspace(video and "Video" or "Audio",builtin and 0 or 1)==(mask==11))
end
-- Drive the independent script through the real workspace controller. A
-- hidden dock tab should never poll the project or compete with playback.
do
  local frame,exit,reads,opens,flags,key=nil,nil,0,0,7,0
  local function noop() end
  vars.mode,vars["Video.slot"],vars["running.easing"]="Video","0",""
  vars["layout2.Video.easing"],vars["layout2.Video.easing.hidden"]="513",""
  reaper.atexit=function(fn) exit=fn end
  reaper.defer=function(fn) assert(not frame) frame=fn end
  reaper.EnumProjects=function() reads=reads+1 end
  gfx.init=function(title,_,_,state)
    assert(title=="ReaMier Easing" and state==513)
    position,opens=state,opens+1
  end
  gfx.w,gfx.h,gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=325,458,0,0,0
  gfx.rect,gfx.setfont,gfx.set,gfx.quit,gfx.update=noop,noop,noop,noop,noop
  gfx.drawstr,gfx.line,gfx.circle,gfx.triangle=noop,noop,noop,noop
  gfx.getchar=function(request) return request and flags or key end
  local function tick()
    local fn=assert(frame)
    frame=nil
    fn()
  end
  local function start() dofile("tools/easing.lua") end
  local options
  reaper.set_action_options=function(flags) options=flags end
  start()
  start()
  assert(opens==1 and reads==1 and vars["running.easing"]=="1")
  assert(options==2,"REAPER must ignore duplicate launches without a task-control dialog")
  flags=1
  tick()
  assert(reads==1,"hidden tab still polling selection")
  flags=7
  tick()
  assert(reads==2)
  vars.mode="Audio"
  tick()
  assert(not frame)
  exit()
  start()
  assert(opens==1 and vars["running.easing"]=="" and vars["layout2.Video.easing.hidden"]=="0")
  vars.mode="Video"
  start()
  assert(opens==2 and reads==3)
  vars["Video.slot"]="2"
  tick()
  assert(not frame,"switching to a custom Window Set must suspend the built-in panel")
  exit()
  assert(vars["layout2.Video.easing.hidden"]=="0" and vars["running.easing"]=="")
  start() -- A deliberate open in a custom Window Set is allowed.
  assert(opens==3)
  key=-1
  tick()
  exit()
  assert(not frame and vars["layout2.Video.easing.hidden"]=="1" and vars.controls=="1")
end
reaper,gfx=savedHost,savedGfx
print("Workspace actions: no Timeline window, native Layout menu, Window Sets, log, dock and reset")
