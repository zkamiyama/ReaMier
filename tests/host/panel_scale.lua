-- SPDX-License-Identifier: GPL-3.0-or-later
-- Run the real docked panel loops against the same simulated HiDPI display.
local path=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
local function zero() return 0 end
local function noop() end
local profile,draw,close,labels,action,font,initWidth
local function launch(file,w,h)
  profile,labels,action,font="1:125",{},nil,nil
  local ext,fonts={},{}
  reaper={
    GetExtState=function(section,key)
      if section=="ReaMier.Appearance" and key=="uiScale" then return profile end
      return ext[section.."/"..key] or ""
    end,
    SetExtState=function(section,key,value) ext[section.."/"..key]=value end,
    GetToggleCommandState=zero, GetProjectStateChangeCount=zero, time_precise=zero,
    NamedCommandLookup=function(key) return key=="_REAMIER_UI_SCALE" and 42 or 0 end,
    Main_OnCommand=function(id) action=id end,
    EnumProjects=function() return 1 end, ReaMier_ProjectRoot=function() return 1 end,
    ReaMier_ProjectCommand=function(op) return op=="list" and "c1\t10\t1\tSample\n" or "" end,
    GetSet_ArrangeView2=function() return 0,10 end,
    ReaMier_GetNativeViewerCoverage=function() return "N1 1:1 ready\nr\t10\t40\n" end,
    EnumProjExtState=function() return false end, CountMediaItems=zero,
    CountSelectedMediaItems=zero, CountSelectedTracks=zero,
    defer=function(fn) draw=fn end, atexit=function(fn) close=fn end,
  }
  gfx={w=w,h=h,mouse_x=-1,mouse_y=-1,mouse_wheel=0,mouse_cap=0,ext_retina=0,
    init=function(_,width)
      assert(gfx.ext_retina==1,"request HiDPI before creating "..file)
      initWidth=width
      gfx.ext_retina=2
    end,
    dock=function() return 1 end, quit=noop, update=noop, getdropfile=zero,
    getchar=function(flag) return flag and 7 or 0 end,
    set=noop, rect=noop, line=noop, circle=noop, triangle=noop,
    setfont=function(slot,_,size)
      fonts[slot]=size or fonts[slot]
      font=fonts[slot]
    end,
    measurestr=function(s) return #s*font/2,font end,
    drawstr=function(s) labels[s]={gfx.x,gfx.y,font} end,
    showmenu=function(menu)
      assert(menu:find("UI scale...",1,true))
      return 7
    end,
  }
  local module=assert(loadfile(path..file..".lua"))
  if file=="workspace" then module() else return module("test").start(true) end
end
local function frame(x,y,cap)
  labels={}
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=x or -1,y or -1,cap or 0
  draw()
end
launch("workspace",2400,150)
assert(initWidth==1100 and font==38 and labels.Audio[1]==32.5)
assert(labels["Viewer RAM: ready"][3]==25 and labels.Audio[3]==38)
local layout=assert(labels.Layout)
frame(layout[1]+1,layout[2]+1,1)
assert(action==42,"Layout dispatches the UI scale action at the painted position")
profile="1:100"
frame()
assert(font==30 and labels.Audio[1]==26 and labels["Viewer RAM: ready"][3]==20)
close()

local log=launch("command_log",840,360)
assert(font==30 and labels.Pause[1]==132.5)
frame(150,30,1)
assert(log.paused,"Pause follows the scaled button")
gfx.ext_retina=1
frame()
assert(font==15 and labels.Resume[1]==66.25)
close()

local project=launch("project_panel",1020,1200)
assert(font==33 and labels.Sample[1]==137.5)
frame(200,210,1)
assert(project.drag and project.drag.id=="c1")
profile="1:100"
frame(220,220,1)
assert(font==26 and not project.drag and not project.click,"no drag survives a scale change")
frame(1200,920,0)
close()

-- Effect Controls uses its own startup path and slim-dock adjustment.
local start=assert(loadfile(path.."effect_controls.lua"))
profile="1:125"
gfx.w,gfx.h=600,1200
start()
assert(font==31,"240 logical pixels fit the 270-unit slim layout")
gfx.w=720
frame()
assert(font==35 and labels["Select a Video item or track"])
close()
print("HiDPI and custom scale: Timeline, Command Log, Project and Effect Controls")
