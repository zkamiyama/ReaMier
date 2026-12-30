-- @description ReaMier Workspaces and composition tabs
local r,section=reaper,"ReaMier.UI"
local dir=debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])") or ""
local scaling=assert(loadfile(dir.."effect_panel_scale.lua"))()
local function get(k) return r.GetExtState(section,k) end
local function put(k,v,p) r.SetExtState(section,k,v,p or false) end
local function action(k)
  local id=r.NamedCommandLookup("_REAMIER_"..k)
  if id>0 then r.Main_OnCommand(id,0) end
end
local function command(op) return r.ReaMier_ProjectCommand(op,"",0,0) end
local function dock(side)
  for i=0,15 do if r.DockGetPosition(i)==side then return 1+256*i end end
  return 0
end
-- Shared by the dockable gfx scripts. Store only the panel's own placement.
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
  if not r.DockGetPosition then return 1 end
  local side=(role=="timeline" or role=="log") and 2 or ((role=="project")~=(mode=="Compositing") and 1 or 3)
  local preferred=dock(side)
  if preferred~=0 then return preferred end
  for i=0,15 do if attached(i) then return 1+256*i end end
  return 1
end
local function panel(role,title,width,height)
  local mode,epoch,last
  local function save()
    if not mode or not gfx.dock or get(prefix(mode).."epoch")~=epoch then return end
    local state=gfx.dock(-1)
    if state and state>=0 and state~=last and (state&1==0 or attached(state>>8)) then
      put(prefix(mode)..role,tostring(state),true)
      last=state
    end
  end
  local function sync()
    local nextMode=get("mode")
    if nextMode=="" then nextMode="Video" end
    if nextMode=="Audio" and role~="timeline" then return false end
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
  return r.ReaMier_ReadCommandLog and mode~="Audio" and
    not (slot and slot>=1 and slot<=3) and get("running.log")=="" and get(prefix(mode).."log.hidden")==""
end
local function rows(data,names)
  local tabs={}
  for i,pin,id in data:gmatch("(%d+)\t([01])\t([^\n]+)\n") do
    local project=r.EnumProjects(tonumber(i),"")
    if project then
      tabs[#tabs+1]={project=project,id=id,pin=pin=="1",
        name=id=="@root" and "Root" or names[id] or id}
    end
  end
  return tabs
end
if ...=="test" then return {rows=rows,dock=dock,docked=docked,panel=panel,showLogInWorkspace=showLogInWorkspace} end
if get("running")=="1" then return end
local coverage,readPalette
if r.ReaMier_GetNativeViewerCoverage or r.ReaMier_GetBridgePreviewCoverage then
  local loadTheme,loadCoverage=loadfile(dir.."ui_theme_tokens.lua"),loadfile(dir.."timeline_coverage.lua")
  if loadTheme and loadCoverage then coverage,readPalette=loadCoverage(),loadTheme().read end
end
local syncTimeline,saveTimeline=panel("timeline","ReaMier Timeline",880,
  coverage and (r.ReaMier_GetBridgePreviewCoverage and 76 or 64) or 42)
local gfx,refreshScale=scaling.new(gfx,r,false)
local coverageRow=coverage and coverage.panel(r,gfx,readPalette)
refreshScale()
gfx.setfont(1,"Arial",15)
put("running","1")
r.atexit(function()
  put("running","")
  saveTimeline()
  gfx.quit()
end)
local mode,down,drag,lastRoot,refresh=nil,false,nil,nil,0
local names,order,offset={},{},0
local modes={"Audio","Video","Compositing"}
local layoutEpoch
local function change(nextMode)
  mode=nextMode
  layoutEpoch=get(prefix(mode).."epoch")
  local slot=tonumber(get(mode..".slot"))
  if slot and slot>=1 and slot<=3 then r.Main_OnCommand(40453+slot,0)
  else
    local mixer=r.GetToggleCommandState(40078)
    if mode=="Audio" and mixer==0 or mode~="Audio" and mixer==1 then r.Main_OnCommand(40078,0) end
  end
  if mode~="Audio" then
    if get("project")=="" then action("PROJECT_PANEL") end
    if get("controls")=="" then action("SHOW_EFFECTS") end
    local place=gfx.dock(-1)
    put("timelineDocker",tostring(place&1~=0 and place>>8 or -1))
    action("SHOW_VIEWER")
    -- A custom native Window Set remains authoritative. Do not inject a log
    -- into it, or reopen a panel the user explicitly closed in this mode.
    if showLogInWorkspace(mode,slot) then action("SHOW_COMMAND_LOG") end
  end
end
local function selectTab(tab,close)
  if r.ReaMier_ProjectRoot(0)~=r.ReaMier_ProjectRoot(tab.project) then return end
  local err=command("sync")
  if err~="" then r.ShowMessageBox(err,"ReaMier",0) return end
  r.SelectProjectInstance(tab.project)
  if close and tab.id~="@root" and r.EnumProjects(-1,"")==tab.project then
    r.Main_OnCommand(40860,0)
  end
end
local function loop()
  local key=gfx.getchar()
  if key<0 then return end
  local nextMode=get("mode")
  if nextMode=="" then nextMode="Video" put("mode",nextMode) end
  syncTimeline()
  if mode~=nextMode or layoutEpoch~=get(prefix(nextMode).."epoch") then change(nextMode) end
  if refreshScale() then drag=nil down=gfx.mouse_cap&1~=0 end
  local root=r.ReaMier_ProjectRoot(0)
  local active=r.EnumProjects(-1,"")
  if root~=lastRoot then order={} offset=0 refresh=0 lastRoot=root end
  local now=r.time_precise()
  if root and mode~="Audio" and now>=refresh then
    names={}
    for id,name in command("list"):gmatch("([^\t\n]+)\t[^\t]+\t%d+\t([^\n]*)\n") do
      names[id]=name~="" and name or id
    end
    refresh=now+1
  end
  local tabs=root and mode~="Audio" and rows(command("tabs"),names) or {}
  local pinned
  for i,t in ipairs(tabs) do
    if t.pin then pinned=t.name end
    if not order[t.id] then order[t.id]=10000+i end
  end
  table.sort(tabs,function(a,b) return order[a.id]<order[b.id] end)
  for i,t in ipairs(tabs) do order[t.id]=i end
  gfx.set(.095,.10,.12) gfx.rect(0,0,gfx.w,gfx.h,1)
  local left=gfx.mouse_cap&1~=0
  local click=left and not down
  local x,y=4,coverageRow and coverageRow(mode~="Audio" and active or nil,now) or 4
  local function button(label,on)
    local w=gfx.measurestr(label)+18
    if x+w>gfx.w and x>4 then x=4 y=y+30 end
    local hover=gfx.mouse_x>=x and gfx.mouse_x<x+w and gfx.mouse_y>=y and gfx.mouse_y<y+27
    if on then gfx.set(.15,.36,.56) elseif hover then gfx.set(.28,.31,.36) else gfx.set(.17,.18,.21) end
    gfx.rect(x,y,w,27,1)
    gfx.set(.95,.96,.99) gfx.x=x+9 gfx.y=y+5 gfx.drawstr(label)
    x=x+w+3
    return hover
  end
  for _,m in ipairs(modes) do
    if button(m,m==mode) and click then action(m:upper()) end
  end
  if button("Layout",false) and click then
    gfx.x=gfx.mouse_x gfx.y=gfx.mouse_y
    local n=gfx.showmenu("Built-in|Window set 01|Window set 02|Window set 03|Dock or float|Reset Workspace|UI scale...")
    if n==7 then action("UI_SCALE")
    elseif n==6 then action("RESET_WORKSPACE")
    elseif n==5 then gfx.dock(gfx.dock(-1)~1)
    elseif n>0 then put(mode..".slot",tostring(n-1),true) change(mode) end
  end
  if mode~="Audio" then
    if button("+ Video Track",false) and click then action("CREATE_VIDEO_TRACK") end
    if button("Viewer",false) and click then action("VIEWER") end
    if button("RAM Preview",false) and click then action("RAM_PREVIEW") end
    if button("Dock/Float",false) and click then action("DOCK_VIEWER") end
    if button(pinned and "Unlock: "..pinned or "Lock viewer",pinned~=nil) and click then action("LOCK_VIEWER") end
    if button("Parent",false) and click and active~=root then action("APPLY_COMPOSITION") end
    if key==9 then
      gfx.x=5 gfx.y=30
      local labels={}
      for i,t in ipairs(tabs) do labels[i]=t.name:gsub("[|<>#!]"," ") end
      local n=gfx.showmenu(table.concat(labels,"|"))
      if tabs[n] then selectTab(tabs[n]) end
    end
    if gfx.mouse_wheel~=0 then
      offset=offset+(gfx.mouse_wheel<0 and 1 or -1)
      gfx.mouse_wheel=0
    end
    offset=math.max(0,math.min(offset,#tabs-1))
    for i,t in ipairs(tabs) do
      if i>offset then
        if button(t.name,t.project==active) then
          if click then drag=i end
          if down and not left and drag and tabs[drag] then
            if drag==i then selectTab(t)
            else
              table.insert(tabs,i,table.remove(tabs,drag))
              for j,u in ipairs(tabs) do order[u.id]=j end
              break
            end
          end
        end
        if t.id~="@root" and button("×",false) and click then selectTab(t,true) break end
      end
    end
  end
  if not left then drag=nil end
  down=left
  gfx.update()
  r.defer(loop)
end
loop()
