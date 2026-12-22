local now,key,write=0,0,0
local recorded,notices,rects={},{},{}
local ext={
 {"f","F\t\t0\t編集素材"},
 {"g","F\tf\t0\t子フォルダー"},
 {"off","M\tf\t3\t12\tmissing.mp4\t素材 0001 ロングタイトル"},
 {"clip","M\tf\t1\t5\ttest.mp4\ttest-local"},
 {"far","M\t\t3\t16\ttest.wav\t素材 0002 音声"},
}
local function noop() end
reaper={
 ReaMier_ProjectRoot=function() return 1 end,
 ReaMier_ProjectCommand=function() return "" end,
 EnumProjExtState=function(_,_,i)
   local e=ext[i+1]; if e then return true,e[1],e[2] end return false
 end,
 CountMediaItems=function() return 0 end,
 file_exists=function(p) return p~="missing.mp4" end,
 time_precise=function() now=now+.02 return now end,
 GetProjectStateChangeCount=function() return 0 end,
 EnumProjects=function() return 1 end,
 GetUserInputs=function(_,_,_,value) return true,value~="" and "" or "素材" end,
 SetProjExtState=function() write=write+1 end, MarkProjectDirty=noop,
}
gfx={w=280,h=345,mouse_x=1,mouse_y=1,mouse_cap=0,mouse_wheel=0,
  set=noop,line=noop,update=noop,quit=noop,dock=function() return 1 end,
  rect=function(x,y,w,h,fill)
    if fill==0 and w>20 then rects[#rects+1]={x,y,w,h} end
  end,
  drawstr=function(s) recorded[#recorded+1]=s end,
  getchar=function() return key end,
  showmenu=function(s) notices[#notices+1]=s return 0 end,
  getdropfile=function() return 0 end,
  loadimg=function() return -1 end,
}
local panel=assert(loadfile("tools/project_panel.lua"))("test")
local ui=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0},panel.UI)
local function draw(x,y,cap,press)
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=x or 1,y or 1,cap or 0
  key=press or 0
  recorded,rects={},{}
  assert(ui:draw())
end
local function visible(s)
  return table.concat(recorded,"|"):find(s,1,true)~=nil
end
for _,w in ipairs({48,70,127,128,200,267,268,280,479,480,960}) do
  local prior=0
  local toolbar=panel.toolbar(w)
  assert(#toolbar>0 and toolbar[#toolbar].id=="more")
  for _,b in ipairs(toolbar) do
    assert(b.x>=prior and b.x+b.w<=w-4)
    assert(panel.buttonAt(toolbar,b.x,4)==b)
    assert(panel.buttonAt(toolbar,b.x+b.w,4)~=b)
    assert(not panel.buttonAt(toolbar,b.x,28))
    prior=b.x+b.w
  end
end
draw()
assert(visible("Import") and visible("Find"))
ui:go("f")
draw()
assert(visible("Root / 編集素材") and visible("素材 0001 ロングタイトル") and visible("Offline"))
assert(not visible("Seconds"))
gfx.h=35
draw(130,8,1)
assert(visible("Find") and not visible("Sort:") and ui.query=="素材")
draw(130,8,0)
gfx.h=18
draw(130,8,1)
assert(not visible("Find") and ui.query=="素材","hidden toolbar cannot receive click")
draw(130,8,0)
gfx.h=345
ui:setQuery("")
gfx.w=480
draw()
assert(visible("Seconds") and visible("12.00"))
gfx.w=280
ui.selected,ui.multi,ui.scroll="off",{off=true},1
ui:setQuery("素材")
assert(ui.query=="素材" and ui.scroll==0 and not ui.selected)
draw(85,108)
assert(visible("Search: 素材") and visible("Root / 編集素材"))
ui:setQuery("zzzz")
draw()
assert(visible("No matching assets."))
ui:setQuery("")
assert(ui.path=="f" and ui.selected=="off" and ui.multi.off and ui.scroll==1)
ui.scroll=0
draw(80,10,0,6)
assert(ui.query=="素材")
draw(nil,nil,nil,27)
assert(ui.query=="" and ui.selected=="off")
ui:setQuery("test")
ui.data.entries.off=nil
ui:setQuery("")
assert(not ui.selected and not ui.multi.off)
assert(write==0,"layout, search and keyboard must not write")
-- Stable row hit rectangles and a move preview that cannot commit until mouse up.
ui:go("f")
draw(72,110,1) -- clip is the second row
assert(ui.drag and ui.drag.id=="clip")
draw(75,88,1) -- folder is the first row
assert(visible("Move to Root / 編集素材 / 子フォルダー") and #rects==1 and write==0)
draw(75,88,0,27) -- cancel delivered together with the release
assert(write==0 and not ui.drag)
draw(75,110,1)
draw(75,88,1)
draw(75,88,0)
assert(write==1 and ui.data.entries.clip.parent=="g")
-- Dropping over Find is not a Root move.
draw(75,87,1)
draw(130,10,1)
draw(130,10,0)
assert(write==1 and ui.data.entries.g.parent=="f")
print("project panel: bounded toolbar, responsive rows, reversible search, guarded folder drop")
