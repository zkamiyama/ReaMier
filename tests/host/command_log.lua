-- Actual panel module and gfx deferred-loop behavior using a synthetic REAPER.
local dirname=debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])") or ""
local path=dirname.."../../tools/command_log.lua"
local colors,calls,copied,revision={},0,nil,0
local ext={}
local now=0
local function wire(n,level,kind,event,detail)
  return table.concat({n,n*9,level,kind,event,detail or ""},"\t").."\n"
end
local response=wire(1,"info","media","queued","asset=4")..
  wire(2,"warning","media","decode","reason=unsupported")..
  wire(4,"error","viewer","dropped","owner changed")
local host={
  GetExtState=function(section,key) return ext[section.."/"..key] or "" end,
  SetExtState=function(section,key,value) ext[section.."/"..key]=value end,
  DockGetPosition=function(i) return (i==0 and 2 or i==2 and 1 or -1) end,
  time_precise=function() return now end,
  ReaMier_ReadCommandLog=function(after) calls=calls+1 assert(after>=0) return response end,
  ReaMier_CopyCommandLogText=function(s) copied=s return true end,
  Undo_BeginBlock2=function() revision=revision+1 error("Must not touch project") end,
  defer=function(fn) _G.nextFrame=fn end,
  atexit=function(fn) _G.onExit=fn end,
}
local function nop() end
local text,keys,choice,drawn,dock={},0,0,0,nil
gfx={w=220,h=96,mouse_x=0,mouse_y=0,mouse_wheel=0,mouse_cap=0,
  init=function(_,_,_,d) dock=d end,dock=function(d) if d~=-1 then dock=d end return dock end,
  quit=nop,setfont=nop,set=function(r,g,b) colors[#colors+1]={r,g,b} end,rect=nop,line=nop,
  measurestr=function(s) return #s*6,12 end,
  drawstr=function(s) text[#text+1]=s end,update=function() drawn=drawn+1 end,
  getchar=function(flag) return flag and 7 or keys end,
  showmenu=function() return choice end}
reaper=host
local M=assert(loadfile(path))("test")
local state=M.new()
assert(M.feed(state,response)==3 and #state.rows==3 and state.last==4 and state.missing==1)
assert(M.feed(state,response)==0 and #state.rows==3 and state.last==4)
assert(M.feed(state,"999\t0\thmm\tbad\tbroken\t\n"..wire(5,"trace","media","select","ok"))==1 and state.last==5)
assert(M.feed(state,string.rep("x",65536))==0)
assert(#M.visible(state)==4)
state.level=3 assert(#M.visible(state)==2)
state.level=4 assert(#M.visible(state)==1)
state.level=1
for n=6,710 do M.feed(state,wire(n,"info","media","good",string.rep("a",250))) end
assert(#state.rows==384 and state.rows[1].seq==327 and state.last==710)
local copy=M.copy(state)
assert(#copy<=65535 and copy:find("710",1,true))
assert(not copy:find("326",1,true))
local t=M.start(true)
local function frame(at,x,y,c,k,w,menu)
  now,keys,choice=at,k or 0,menu or 0
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,gfx.mouse_wheel=x or 0,y or 0,c or 0,w or 0
  text={}
  local f=assert(_G.nextFrame) _G.nextFrame=nil f()
end
local function click(at,x,menu) frame(at,x,12,1,0,0,menu) frame(at+.001,x,12,0) end
assert(calls==1 and dock==1 and ext["ReaMier.UI/running.log"]=="1" and ext["ReaMier.UI/log"]=="1")
frame(.08) frame(.15) assert(calls==1)
frame(.20) assert(calls==2)
click(.21,67) -- Pause
response=wire(6,"info","render","done","asset=4")
frame(.61) assert(calls==2 and t.last==4 and t.paused)
click(.62,67) frame(.82) assert(not t.paused and calls>=3 and t.last==6)
click(.83,14,3) assert(t.level==3 and #M.visible(t)==2)
click(.84,120) assert(copied and copied:find("owner changed",1,true) and not copied:find("asset=4",1,true))
ext["ReaMier.Appearance/theme"]="1:light"
colors={}
frame(.90)
assert(colors[1] and math.abs(colors[1][1]-0xe8/255)<1e-9,"actual frame uses theme")
assert(revision==0 and drawn>8)
frame(1.0,0,0,0,-1)
assert(ext["ReaMier.UI/layout2.Video.log.hidden"]=="1")
_G.onExit()
assert(ext["ReaMier.UI/running.log"]=="" and ext["ReaMier.UI/log"]=="")
local ws=assert(loadfile(dirname.."../../tools/workspace.lua"))("test")
assert(ws.docked("log","Video")==1)
ext["ReaMier.UI/layout2.Video.log"]="513"
assert(ws.docked("log","Video")==513)
ext["ReaMier.UI/layout2.Video.log"]="0"
assert(ws.docked("log","Video")==0)
assert(not ws.showLogInWorkspace("Video",0),"explicitly closed workspace stays hidden")
assert(ws.showLogInWorkspace("Compositing",0))
assert(not ws.showLogInWorkspace("Compositing",2),"native saved window set is authoritative")
ext["ReaMier.UI/layout2.Compositing.default.log"]="-1"
assert(not ws.showLogInWorkspace("Compositing",0),"do not auto-show Log on Viewer-only dock")
assert(ws.docked("log","Compositing")==0,"explicit Log can still open floating")
ext["ReaMier.UI/layout2.Compositing.log"]="513"
assert(ws.docked("log","Compositing")==513,"saved Log takes precedence over fallback")
assert(ws.showLogInWorkspace("Compositing",0),"saved Log placement remains available")
ext["ReaMier.UI/layout2.Compositing.default.log"],ext["ReaMier.UI/layout2.Compositing.log"]=nil,nil
assert(not ws.showLogInWorkspace("Audio",0))
ext["ReaMier.UI/layout2.Video.log.hidden"]="" -- reset clears the prior closed preference
assert(ws.showLogInWorkspace("Video",0))
keys=0
M.start(true) -- explicit action can show it (including a manually chosen custom set)
ext["ReaMier.UI/Video.slot"]="2"
frame(1.25)
assert(not _G.nextFrame and ext["ReaMier.UI/layout2.Video.log.hidden"]=="","custom set switch exits but does not mark a user close")
_G.onExit()
print("Command Log: paced polling, strict sequence, bounds, pause, filter, copy, native layout flags, Studio theme and no project edits")
