-- SPDX-License-Identifier: GPL-3.0-or-later
-- The native workspace actions must work even with no gfx window or active project.
local savedHost,savedGfx=reaper,gfx
local vars,actions={},{}
local deferred,choice,mixer=nil,0,1
local ids={_REAMIER_SHOW_EFFECTS=1,_REAMIER_PROJECT_PANEL=2,_REAMIER_SHOW_VIEWER=3,
  _REAMIER_SHOW_COMMAND_LOG=4,_REAMIER_RESET_WORKSPACE=5,_REAMIER_UI_SCALE=6}
reaper={
  GetExtState=function(section,k)
    if section=="ReaMier.Appearance" then return "" end
    assert(section=="ReaMier.UI")
    return vars[k] or ""
  end,
  SetExtState=function(section,k,v,persist)
    assert(section=="ReaMier.UI")
    assert(k=="mode" or k=="tabs.request" or k=="layout.request" or k:match("%.slot$") or k:match("^layout2%."))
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

run("40078,2,1,3,4")
assert(vars.mode=="Video" and menus==0 and not vars.running)
vars.mode="Audio"
mixer=0
run("40078")
vars.mode="Compositing"
vars["Compositing.slot"]="2"
run("40455,2,1,3")
vars.project,vars.controls,vars["running.log"]="1","1","1"
run("40455,3")
vars["running.log"]=""
for _,slot in ipairs({"-1","4","1.5","broken"}) do
  vars["Compositing.slot"]=slot
  run("3,4") -- Invalid values must never execute an unrelated REAPER action.
end
vars["Compositing.slot"]="2"
local function layout(n,expected)
  local before=menus
  choice=n
  vars["layout.request"]="1"
  run(expected)
  assert(menus==before+1)
end
layout(0,"")
assert(vars["Compositing.slot"]=="2")
layout(1,"3,4")
assert(vars["Compositing.slot"]=="0")
for n=1,3 do
  layout(n+1,tostring(40453+n)..",3")
  assert(vars["Compositing.slot"]==tostring(n) and not vars["Video.slot"])
end
layout(5,"5")
layout(6,"6")
run("40456,3")
assert(menus==7)

-- The native project tabs own selection. A transient popup dispatches only
-- the token belonging to the row that was presented, even if tabs reorder.
local active,owner,comp,other=2,{}, {}, {}
local projects={[0]=owner,[2]=comp,[3]=other}
local token="9007199254740993"
local expectedToken,err,message=nil,""
local snapshot="0\t1\t@root\tRoot\t125\n"..
  "1\t0\tclosed\tOld\t126\n"..
  "2\t0\tkey\t煙|Title\t"..token.."\n"..
  "3\t0\talt\t!#<>Intro\t128\n"
reaper.EnumProjects=function(i)return projects[i==-1 and active or i] end
reaper.ReaMier_ProjectCommand=function(op,id)
  if op=="tablabels" then return snapshot end
  assert(op=="switchtab" and expectedToken and id==expectedToken,"stale or unexpected tab selection")
  expectedToken=nil
  return err
end
reaper.ShowMessageBox=function(text)message=text end
gfx.showmenu=function(labels)
  assert(vars["tabs.request"]=="")
  local items={}
  for name in labels:gmatch("[^|]+") do items[#items+1]=name end
  assert(#items==3 and items[1]:find("Viewer: Root",1,true))
  assert(items[2]:match("^!") and items[2]:find("煙",1,true) and items[2]:find("Title",1,true))
  assert(not items[3]:match("^[!#<>]") and items[3]:find("Intro",1,true))
  -- A native action during the popup invalidates its selected project index.
  if choice==2 then projects[2]=nil end
  return choice
end
local function tabs(n,want)
  choice=n
  expectedToken=want
  vars["tabs.request"]="1"
  run("")
  assert(not expectedToken)
end
tabs(0)
tabs(3,"128")
assert(message==nil)
err="The selected project was closed."
tabs(2,token)
assert(message==err)
run("40456,3")

-- Exercise the actual gfx controllers, including a reset racing the old exit callback.
local layoutModule=assert(loadfile("tools/workspace.lua"))("test")
assert(layoutModule.dock(2)==769 and layoutModule.dock(3)==0)
assert(layoutModule.docked("project","Video")==769,"missing side must fall back to attached docker")
reaper.DockGetPosition=function(i)return i end
local position
gfx.init=function(_,_,_,v) position=v end
gfx.dock=function(v) if v>=0 then position=v end return position end
for _,role in ipairs({"project","controls","log"}) do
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
  assert(position==769 and vars[a..role]=="513")
  position=0
  vars.mode="Video"
  sync()
  assert(position==513 and vars[b..role]=="0")
  vars[a..role]=""
  vars[a.."epoch"]=role
  save()
  assert(vars[a..role]=="")
  sync()
  assert(position==257 and vars[b..role]=="0")
  vars.mode="Compositing"
  sync()
  assert(position==0)
  vars.mode="Video"
  sync()
  assert(position==257)
  vars.mode="Audio"
  assert(not sync())
end
reaper,gfx=savedHost,savedGfx
print("Workspace actions: no Timeline window, native Layout menu, Window Sets, log, dock and reset")
