-- @description ReaMier workspace actions and native tab menu
-- SPDX-License-Identifier: GPL-3.0-or-later
local r,section=reaper,"ReaMier.UI"
local dir=debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])") or ""
local scaling=assert(loadfile(dir.."effect_panel_scale.lua"))()
local function get(k) return r.GetExtState(section,k) end
local function put(k,v,p) r.SetExtState(section,k,v,p or false) end
local function action(k)
  local id=r.NamedCommandLookup("_REAMIER_"..k)
  if id>0 then r.Main_OnCommand(id,0) end
end
local function dock(side)
  for i=0,15 do if r.DockGetPosition(i)==side then return 1+256*i end end
  return 0
end
-- Shared by the dockable gfx scripts. Store only the panel's own placement.
local function activeMode()
  local mode=get("mode")
  if mode=="Compositing" or mode=="" then return "Video" end
  return mode
end
local function prefix(mode) return "layout2."..mode.."." end
local function attached(i)
  if not i or i%1~=0 or i<0 or i>15 or not r.DockGetPosition then return false end
  local side=r.DockGetPosition(i)
  return side and side>=0 and side<=3
end
local function docked(role,mode)
  local base=prefix(mode)
  local saved=math.tointeger(get(base..role))
  if saved and saved>=0 and saved<4096 and (saved&255)<=1 then
    if saved&1==0 or attached(saved>>8) then return saved end
  end
  local slot=tonumber(get(base.."default."..role))
  if attached(slot) then return 1+256*slot end
  if role=="easing" then
    -- Leave the three editing panes visible. A short bottom docker used by
    -- the log or transport cannot accommodate the curve and its controls.
    if not r.DockGetPosition then return 0 end
    local used={}
    for _,name in ipairs({"project","viewer","controls","log"}) do
      local default=math.tointeger(get(base.."default."..name))
      local state=math.tointeger(get(base..name))
      if default then used[default]=true end
      if state and name=="viewer" then used[state]=true
      elseif state and state&1==1 then used[state>>8]=true end
    end
    for _,side in ipairs({2,3}) do
      for i=0,15 do
        if not used[i] and r.DockGetPosition(i)==side then return 1+256*i end
      end
    end
    return 0
  end
  if not r.DockGetPosition then return 1 end
  local side=role=="log" and 0 or (role=="project" and 1 or 3)
  local preferred=dock(side)
  if preferred~=0 then return preferred end
  for i=0,15 do if attached(i) then return 1+256*i end end
  return 1
end
local function panel(role,title,width,height)
  local mode,epoch,last,priorSlot
  local function save()
    if not mode or not gfx.dock or get(prefix(mode).."epoch")~=epoch then return end
    local state=gfx.dock(-1)
    if state and state>=0 and state~=last and (state&1==0 or attached(state>>8)) then
      put(prefix(mode)..role,tostring(state),true)
      last=state
    end
  end
  local function sync()
    local nextMode=activeMode()
    if nextMode=="Audio" then return false end
    if role=="easing" then
      -- A new custom Window Set owns its windows. Let an explicit invocation
      -- in that set open Easing, without changing the built-in hidden flag.
      local slot=math.tointeger(get(nextMode..".slot")) or 0
      if priorSlot and slot~=priorSlot and slot>=1 and slot<=3 then
        mode=nil -- exit must not save a dock position from the incoming set
        return false
      end
      priorSlot=slot
    end
    local nextEpoch=get(prefix(nextMode).."epoch")
    if nextMode~=mode or nextEpoch~=epoch then
      save()
      local state=docked(role,nextMode)
      if mode then gfx.dock(state)
      else
        local w,h=scaling.prepare(gfx,r,width,height)
        gfx.init(title,w,h,state)
      end
      mode,epoch,last=nextMode,nextEpoch,state
    else
      save()
    end
    return true
  end
  sync()
  return sync,save
end
if ...=="layout" then return panel,scaling end
local function showLogInWorkspace(mode,slot)
  return r.ReaMier_ReadCommandLog and mode=="Video" and
    not (slot and slot>=1 and slot<=3) and get("running.log")=="" and get(prefix(mode).."log.hidden")=="0"
end
if ...=="test" then return {dock=dock,docked=docked,panel=panel,showLogInWorkspace=showLogInWorkspace} end

-- Run only when invoked. Suppress the automatic script Undo point without
-- keeping a window, timer or project enumeration loop alive.
if r.set_action_options then r.set_action_options(3) end
r.defer(function() end)
local function popup(labels)
  gfx.x,gfx.y=r.GetMousePosition()
  return gfx.showmenu(table.concat(labels,"|"))
end

if get("tabs.request")=="1" then
  put("tabs.request","")
  local data=r.ReaMier_ProjectCommand("tablabels","",0,0)
  local labels,tokens={},{}
  local active,root,pinned
  for line in data:gmatch("[^\n]+") do
    local i,pin,id,name,token,current=line:match("^(%d+)\t([01])\t([^\t]+)\t([^\t]*)\t(%d+)\t([01])$")
    if not i then r.ShowMessageBox(line,"ReaMier",0) return end
    -- The ordinal disambiguates duplicate names and escapes leading menu
    -- modifiers. Send the opaque snapshot token back unchanged after the popup.
    local label=(name~="" and name or id):gsub("|","｜"):gsub("&","&&")
    labels[#labels+1]=(current=="1" and "!" or "")..(tonumber(i)+1).."   "..
      (pin=="1" and "Viewer: " or "")..label
    tokens[#tokens+1]=token
    if current=="1" then active,root,pinned=token,id=="@root",pin=="1" end
  end
  if not active then return end
  labels[#labels+1]=""
  labels[#labels+1]=pinned and "Unpin Viewer" or "Pin Viewer to active tab"
  if not root then labels[#labels+1]="Close active composition tab" end
  local choice=popup(labels)
  local op,token="switchtab",tokens[choice]
  if choice==#tokens+1 then op,token="pintab",active
  elseif not root and choice==#tokens+2 then op,token="closetab",active end
  if token then
    local err=r.ReaMier_ProjectCommand(op,token,0,0)
    if err~="" then r.ShowMessageBox(err,"ReaMier",0) end
  end
  return
end

local mode=activeMode()
if mode~=get("mode") then put("mode",mode) end
local slot=math.tointeger(get(mode..".slot"))
if not slot or slot<1 or slot>3 then slot=0 end
if get("layout.request")=="1" then
  put("layout.request","")
  local options={"Built-in","Window set 01","Window set 02","Window set 03","Reset Workspace","UI scale..."}
  options[slot+1]="!"..options[slot+1]
  if mode=="Audio" then options[5]="#Reset Workspace" end
  local choice=popup(options)
  if choice==6 then action("UI_SCALE") return end
  if mode~=get("mode") then return end
  if choice==5 and mode~="Audio" then action("RESET_WORKSPACE") return end
  if choice<1 or choice>4 then return end
  slot=choice-1
  put(mode..".slot",tostring(slot),true)
end
if slot>0 then
  put("mixer.hidden","")
  r.Main_OnCommand(40453+slot,0)
else
  local mixer=r.GetToggleCommandState(40078)
  if mode=="Audio" then
    if mixer==0 and get("mixer.hidden")=="1" then r.Main_OnCommand(40078,0) end
    put("mixer.hidden","")
  elseif mixer==1 then
    r.Main_OnCommand(40078,0)
    put("mixer.hidden","1")
  end
end
if mode~="Audio" then
  if get("project")=="" then action("PROJECT_PANEL") end
  if get("controls")=="" then action("SHOW_EFFECTS") end
  if mode=="Video" and slot==0 and get("running.easing")=="" and get(prefix(mode).."easing.hidden")~="1" then
    action("SHOW_EASING")
  end
  action("SHOW_VIEWER")
  -- Do not inject a log into a custom Window Set or reopen a hidden log.
  if showLogInWorkspace(mode,slot) then action("SHOW_COMMAND_LOG") end
end
