local now,key,write,pick,seed=0,0,0,0,0
local folderName,lastWrite
local recorded,notices,rects,ink={},{},{},{}
local positions={}
local rgb=0
local profile,profileWrites,flags="",0,7
local session=""
local opens,nativeActions={},{}
local scope,scopeEpoch="@root","1"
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
 ReaMier_ProjectCommand=function(op,id)
   if op=="scope" then return scope end
   if op=="scopeepoch" then return scopeEpoch end
   if op=="open" then opens[#opens+1]=id end
   return ""
 end,
 GetExtState=function(section,key)
   if section=="ReaMier.Appearance" and key=="sessionPalette" then return session end
   return section=="ReaMier.Appearance" and key=="projectDensity" and profile or ""
 end,
 SetExtState=function(section,key,value,persist)
   assert(section=="ReaMier.Appearance" and key=="projectDensity" and persist==true)
   profile,profileWrites=value,profileWrites+1
 end,
 Main_OnCommand=function(id) nativeActions[#nativeActions+1]=id end,
 EnumProjExtState=function(_,_,i)
   local e=ext[i+1]; if e then return true,e[1],e[2] end return false
 end,
 CountMediaItems=function() return 0 end,
 file_exists=function(p) return p~="missing.mp4" end,
 time_precise=function() now=now+.02 return now end,
 GetProjectStateChangeCount=function() return 0 end,
 GetPlayStateEx=function() return 0 end,
 EnumProjects=function(i) if i<=0 then return 1 end end,
 genGuid=function() seed=seed+1 return "new"..seed end,
 SetProjExtState=function(_,_,id,value)
   write=write+1 lastWrite={id=id,value=value}
   local found
   for _,row in ipairs(ext) do if row[1]==id then row[2]=value found=true break end end
   if not found then ext[#ext+1]={id,value} end
 end, MarkProjectDirty=noop,
}
gfx={w=280,h=345,mouse_x=1,mouse_y=1,mouse_cap=0,mouse_wheel=0,
  set=function(r,g,b) rgb=math.floor(r*255+.5)*65536+math.floor(g*255+.5)*256+math.floor(b*255+.5) end,
  line=noop,triangle=noop,update=noop,quit=noop,dock=function() return 1 end,
  rect=function(x,y,w,h,fill)
    if fill==0 and w>20 then rects[#rects+1]={x,y,w,h} end
  end,
  drawstr=function(s) recorded[#recorded+1]=s ink[s]=rgb positions[s]={gfx.x,gfx.y} end,
  getchar=function(q) return q==65537 and flags or key end,
  showmenu=function(s) notices[#notices+1]=s local response=pick pick=0 return response end,
  getdropfile=function() return 0 end,
  loadimg=function() return -1 end,
}
local panel=assert(loadfile("tools/project_panel.lua"))("test")
local ui=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0},panel.UI)
local function draw(x,y,cap,press)
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=x or 1,y or 1,cap or 0
  key=press or 0
  recorded,rects,ink,positions={},{},{},{}
  assert(ui:draw())
end
local function finish(text)
  assert(ui.draft,"click did not open inline editing")
  if text then
    draw(0,0,0,1)
    if text=="" then draw(0,0,0,8) end
    for _,c in utf8.codes(text) do draw(0,0,0,c<128 and c or (117<<24)|c) end
  end
  draw(0,0,0,text and 13 or 27)
  assert(not ui.draft)
  draw()
end
local function visible(s)
  return table.concat(recorded,"|"):find(s,1,true)~=nil
end
for _,w in ipairs({48,70,127,128,200,267,268,280,319,320,408,479,480,960}) do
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
-- Project settings always target the project. Row settings target the clicked
-- composition definition, even with a different row or timeline scope active.
do
  local original,host,showmenu=ui,reaper.ReaMier_ProjectCommand,gfx.showmenu
  local targets={}
  reaper.ReaMier_ProjectCommand=function(op,id)
    if op=="settings" then targets[#targets+1]=id return "" end
    if op=="list" then return "comp-id\t2.5\t1\tOpening titles\n" end
    return host(op,id)
  end
  ui=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0},panel.UI)
  gfx.w=408
  draw()
  local settings=assert(positions.Settings,"Settings should be visible in the default Project panel")
  draw(settings[1],8)
  assert(visible("Bit depth") and visible("color space"))
  draw(settings[1],8,1) draw()
  assert(targets[1]=="" and not ui.draft)
  gfx.w=220
  local compact=panel.toolbar(gfx.w)
  pick=9
  draw(compact[#compact].x+4,8,1) draw()
  assert(targets[2]=="" and notices[#notices]:find("Project Settings...",1,true))
  scope,scopeEpoch="other","2"
  ui.selected="f"
  draw()
  local pos=assert(positions["Opening titles"])
  pick=8
  draw(pos[1]+2,pos[2]+2,2) draw()
  assert(notices[#notices]:find("Composition Settings...",1,true))
  assert(targets[3]=="comp-id" and ui.selected=="f" and scope=="other" and #opens==0)
  for _,id in ipairs({"f","far"}) do
    ui:context(ui.data.entries[id],1,1)
    assert(not notices[#notices]:find("Composition Settings...",1,true))
  end
  gfx.showmenu=function() scopeEpoch="3" return 8 end
  ui:context(ui.data.entries["comp-id"],1,1)
  gfx.showmenu=function() scopeEpoch="4" return 9 end
  ui:action("more",1,1)
  assert(#targets==3 and write==0,"A stale menu must not open settings in another scope")
  ui.selected="comp-id"
  flags=1
  draw(1,1,4,11)
  flags=7
  draw(1,1,12,11)
  ui:action("find",1,1)
  draw(1,1,4,11)
  assert(#targets==3 and ui.draft,"Ctrl+K must respect focus, other modifiers and text input")
  finish(nil)
  draw(1,1,4,11)
  assert(#targets==4 and targets[4]=="comp-id" and #opens==0,"Ctrl+K edits the selected definition")
  ui.selected="f"
  local lookup,run=reaper.NamedCommandLookup,reaper.Main_OnCommand
  local launched=false
  reaper.NamedCommandLookup=function(id) assert(id=="_REAMIER_COMP_SETTINGS") return 801 end
  reaper.Main_OnCommand=function(n) assert(n==801) launched=true end
  draw(1,1,4,11)
  assert(launched and #targets==4,"Ctrl+K follows the current edit scope without a composition row")
  reaper.NamedCommandLookup,reaper.Main_OnCommand=lookup,run
  ui,reaper.ReaMier_ProjectCommand,gfx.showmenu=original,host,showmenu
  scope,scopeEpoch,gfx.w="@root","1",280
end
draw()
assert(visible("Import") and visible("Find"))
session="2:3c3c3c3c3c3c757575"..string.rep("101010",13)..
  "ffffff000000cccccc"..string.rep("a0a0a0",6).."000000000005"
ui.selected="f"
draw(-1,-1)
assert(ink.Import==0xffffff and ink["編集素材"]==0 and write==0 and profileWrites==0)
session=""
ui.selected=nil
ui:go("f")
draw()
assert(visible("Root / 編集素材") and visible("素材 0001 ロングタイトル") and visible("Offline"))
assert(not visible("Seconds"))
gfx.h=35
draw(130,8,1)
finish("素材")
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
draw(85,103)
assert(visible("Search: 素材") and visible("Root / 編集素材"))
ui:setQuery("zzzz")
draw()
assert(visible("No matching assets."))
ui:setQuery("")
assert(ui.path=="f" and ui.selected=="off" and ui.multi.off and ui.scroll==1)
ui.scroll=0
draw(80,10,0,6)
finish("素材")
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
draw(72,104,1) -- clip is the second row
assert(ui.drag and ui.drag.id=="clip")
draw(75,88,1) -- folder is the first row
assert(visible("Move to Root / 編集素材 / 子フォルダー") and #rects==1 and write==0)
draw(75,88,0,27) -- cancel delivered together with the release
assert(write==0 and not ui.drag)
draw(75,104,1)
draw(75,88,1)
draw(75,88,0)
assert(write==1 and ui.data.entries.clip.parent=="g")
-- Dropping over Find is not a Root move.
draw(75,87,1)
draw(130,10,1)
draw(130,10,0)
assert(write==1 and ui.data.entries.g.parent=="f")
print("project panel: bounded toolbar, responsive rows, reversible search, guarded folder drop")

-- Folder-plus and context use different explicit targets even during global Find.
ui:go("")
folderName="Root bin"
draw(258,330,1)
finish(folderName)
draw(258,330,0)
assert(lastWrite.value=="F\t\t0\tRoot bin" and ui.selected==lastWrite.id and visible("Created in Root"))
assert(ink["Created in Root"]==0xb2bac6,"creation feedback is not an error")
ui:go("f")
folderName="Current bin"
draw(258,330,1)
finish(folderName)
draw(258,330,0)
assert(lastWrite.value=="F\tf\t0\tCurrent bin" and ui.selected==lastWrite.id)
ui:setQuery("子フォルダー")
folderName="Nested bin"
pick=7
draw(80,83,2)
finish(folderName)
draw(80,83,0)
assert(notices[#notices]:find("New folder inside",1,true))
assert(lastWrite.value=="F\tg\t0\tNested bin" and ui.path=="f" and ui.query=="子フォルダー")
ui:setQuery("")
local prior=write
folderName=nil
draw(258,330,1)
finish(folderName)
draw(258,330,0)
assert(write==prior,"cancel folder naming does not write")
folderName="   "
draw(258,330,1)
finish(folderName)
draw(258,330,0)
assert(write==prior and ink["Could not create folder"]==0xff9d9a,"invalid name remains an error")
-- The sort control and order button do not edit asset metadata.
pick=4
draw(27,63,1)
draw(27,63,0)
assert(ui.key=="duration" and visible("Sort: Duration"))
assert(notices[#notices]:find("Type|Label|Duration|Uses",1,true))
draw(139,63,1)
draw(139,63,0)
assert(ui.desc and visible("Desc"))
local function assets(order)
  local ids={}
  for _,e in ipairs(ui.data:rows("",order,true,"素材")) do ids[#ids+1]=e.id end
  return table.concat(ids,",")
end
assert(assets("duration"):match("^f,far"),"folders always precede media")
assert(write==prior)
assert(panel.assetType({path="A.PNG"})=="image")
assert(panel.assetType({path="A.mp4"})=="video")
assert(panel.assetType({path="A.wav"})=="audio")
assert(panel.assetType({path="unknown.asset"})=="Media")
assert(panel.assetType({folder=true})=="Folder" and panel.assetType({})=="Composition")
local signatures={}
local previousRect,previousLine=gfx.rect,gfx.line
for _,asset in ipairs({{path="a.PNG"},{path="a.mp4"},{path="a.wav"},{folder=true},{}}) do
  local ops={}
  gfx.rect=function(...) ops[#ops+1]="r:"..table.concat({...},",") end
  gfx.line=function(...) ops[#ops+1]="l:"..table.concat({...},",") end
  panel.typeIcon(asset,0,0)
  local signature=table.concat(ops,";")
  assert(#ops>=2 and not signatures[signature],panel.assetType(asset))
  signatures[signature]=true
end
gfx.rect,gfx.line=previousRect,previousLine
for _,w in ipairs({39,40,64,128,169,170,280,480}) do
  for _,h in ipairs({35,77,78,101,102,345}) do
    local b,c=panel.sortLayout(w,h)
    local d=panel.folderFooter(w,h)
    if b then assert(b.x+b.w<=w and b.y+b.h<=h) end
    if c then assert(b and b.x+b.w<=c.x and c.x+c.w<=w) end
    if d then assert(d.x+d.w<=w and d.y+d.h<=h and not(b and d.y<b.y+b.h)) end
  end
end
-- The preview footer must report the same real media kind as the glyph and sort,
-- without asking the conservative native thumbnail path to open other formats.
ui:go("f")
local attempts=0
gfx.loadimg=function() attempts=attempts+1 return -1 end
for i,asset in ipairs({{"layer.EXR","IMAGE"},{"plate.webp","IMAGE"},{"clip.m4a","AUDIO"},{"clip.opus","AUDIO"}}) do
  local id="preview"..i
  ui.data.entries[id]={id=id,name=id,path=asset[1],duration=1,uses=0,parent="f",label=0}
  ui.selected=id
  draw()
  assert(visible(asset[2]),"incorrect media footer for "..asset[1])
end
assert(attempts==0,"do not try to thumbnail formats outside the existing native allowlist")
ui.data.entries.preview5={id="preview5",name="preview5",path="plate.png",duration=1,uses=0,parent="f",label=0}
ui.selected="preview5"
draw()
draw()
assert(attempts==1 and visible("IMAGE"),"a PNG attempts native thumbnail once and can fall back to IMAGE")

-- Tree traversal and pointer tests use the actual project draw loop.
local function node(id,parent,name,folder)
  return {id=id,parent=parent,name=name,folder=folder,label=0,uses=0,duration=1,path=not folder and (id..".mp4") or nil}
end
ui:go("")
ui.key,ui.desc,ui.expanded,ui.nextRead="name",false,{},math.huge
ui.data=setmetatable({entries={
 f=node("f","","A folder",true),
 g=node("g","f","Nested",true),
 a=node("a","f","Y child"),
 b=node("b","g","Leaf B"),
 c=node("c","","M Root clip"),
 x=node("x","","Z other",true),
 y=node("y","x","Leaf Y")
}},panel)
local function tree(key,desc,query)
  local rows,depths=ui.data:visibleRows(ui.path,key or ui.key,desc or false,query or ui.query,ui.expanded)
  local ids={}
  for _,row in ipairs(rows) do ids[#ids+1]=row.id end
  return table.concat(ids,","),depths
end
local function click(x,y,mods)
  draw(x,y,1+(mods or 0))
  draw(x,y)
end
assert(tree()=="f,x,c")
local triangles={}
gfx.triangle=function(...) triangles[#triangles+1]=table.concat({...},",") end
draw()
local closed=triangles[1]
click(10,86)
assert(ui.expanded.f and not ui.expanded.g and tree()=="f,g,a,x,c")
assert(not ui.drag,"disclosure does not arm an asset drag")
triangles={}
draw()
assert(triangles[1]~=closed,"the opened disclosure sign uses a different native triangle")
local _,depth=tree()
assert(depth.f==0 and depth.g==1 and depth.a==1 and depth.x==0)
click(20,105) -- child disclosure at the next depth
assert(tree()=="f,g,b,a,x,c")
ui.selected,ui.multi="b",{b=true,x=true}
click(10,86)
assert(ui.selected=="f" and ui.multi.f and ui.multi.x and not ui.multi.b)
assert(tree()=="f,x,c")
click(10,86,4)
assert(ui.expanded.f and ui.expanded.g and ui.expanded.x and tree()=="f,g,b,a,x,y,c")
-- Sorted siblings do not dislodge expanded descendants from their folder.
assert(tree("name",true)=="x,y,f,g,b,a,c")
ui:setQuery("Leaf")
local filtered,flat=tree()
assert(filtered=="b,y" and next(flat)==nil)
triangles={}
draw(10,85)
assert(#triangles==0,"Find rows do not advertise disclosure")
ui:setQuery("")
assert(tree()=="f,g,b,a,x,y,c","Find kept expansion and folder context")
click(10,86,4)
assert(tree()=="f,x,c" and not ui.expanded.g and not ui.expanded.x)
-- Double click still drills into the folder. A disclosure has never moved assets.
draw(88,86,1) draw(88,86) draw(88,86,1) draw(88,86)
assert(ui.path=="f" and tree()=="g,a")
assert(write==prior)
for _,w in ipairs({0,32,80,128,280,480}) do
  for _,depth in ipairs({0,1,6,1000}) do
    local row=panel.treeRow(w,78,depth,true)
    assert(row.disclosure.x+row.disclosure.w<=row.swatch.x)
    assert(row.swatch.x+row.swatch.w<=row.icon.x)
    assert(row.icon.x+row.icon.w<=row.textX and row.textX<=w)
  end
end
-- Real Project frame loop: no project mutation, no modal Enter, no focus leak.
local up,down,home,last,left,right=30064,1685026670,1752132965,6647396,1818584692,1919379572
ui:go("")
ui.expanded,ui.rowsOwned={},true
ui.data.entries.f.name="A 素材"
ui.data.entries.g.name="子フォルダー"
ui.data.entries.b.name="日本語の素材"
for i=1,35 do
  local id=("tail%02d"):format(i)
  ui.data.entries[id]=node(id,"","ZZ "..id)
end
gfx.h=315
for _,width in ipairs({220,530}) do
  gfx.w=width
  local paths=ui.data.entries
  ui:go("")
  ui.rowsOwned=true
  ui.expanded={}
  draw(nil,nil,nil,home)
  assert(ui.selected=="f" and ui.scroll==0)
  for _,token in ipairs({right,right,right,right}) do draw(nil,nil,nil,token) end
  assert(ui.expanded.f and ui.expanded.g and not ui.expanded.x and ui.selected=="b")
  assert(visible("日本語の素材"))
  draw(nil,nil,nil,left)
  assert(ui.selected=="g" and ui.expanded.g)
  draw(nil,nil,nil,left)
  assert(ui.selected=="g" and not ui.expanded.g)
  draw(nil,nil,nil,left)
  assert(ui.selected=="f" and ui.expanded.f)
  draw(nil,nil,nil,left)
  assert(not ui.expanded.f and not ui.expanded.x)
  draw(nil,nil,nil,last)
  assert(ui.selected=="tail35" and ui.scroll>0 and visible("ZZ tail35"))
  draw(nil,nil,nil,up)
  assert(ui.selected=="tail34" and visible("ZZ tail34"))
  draw(nil,nil,4,home)
  assert(ui.selected=="tail34","Ctrl/Cmd-Home must not navigate rows")
  flags=5
  draw(nil,nil,nil,home)
  assert(ui.selected=="tail34","unfocused Project must not consume row keys")
  flags=7
  draw(nil,nil,nil,home)
  assert(ui.selected=="tail34","focus return alone does not rearm a former row")
  draw(nil,nil,nil,9)
  draw(nil,nil,nil,home)
  assert(ui.selected=="f" and ui.scroll==0)
  local priorOpens=#opens
  draw(nil,nil,nil,6)
  finish("素材")
  assert(ui.query=="素材" and ui.rowsOwned==false)
  draw(nil,nil,nil,13)
  assert(ui.path=="" and #opens==priorOpens,"modal Enter did not drill into previous selection")
  draw(nil,nil,nil,9)
  assert(ui.selected=="f")
  draw(nil,nil,nil,right)
  assert(not ui.expanded.f,"search rows are flat")
  draw(nil,nil,nil,27)
  assert(ui.query=="" and ui.selected=="f")
  draw(nil,nil,nil,13)
  assert(ui.path=="f","Enter drills into an existing folder")
  ui:go("")
  ui.rowsOwned=true
  paths.c.path=nil -- existing Composition activation branch
  draw(nil,nil,nil,home)
  draw(nil,nil,nil,down)
  draw(nil,nil,nil,down)
  assert(ui.selected=="c")
  draw(nil,nil,nil,13)
  assert(opens[#opens]=="c")
  ui.nextRead=math.huge -- keep this synthetic display snapshot in the fixture
  for _,token in ipairs({6579564,127}) do draw(nil,nil,nil,token) end
  assert(paths.c and write==prior,"Delete is never a Project edit shortcut")
  paths.c.path="c.mp4"
end
-- Change density from the actual toolbar overflow; only profile state is written.
gfx.w=280
ui:go("")
ui.expanded={}
draw()
local toolbar=panel.toolbar(gfx.w)
local more=toolbar[#toolbar]
local before=positions["A 素材"][2]
pick=8
click(more.x+4,8)
assert(profile=="1:comfortable" and profileWrites==1 and ui.pitch==26)
assert(positions["A 素材"][2]==before+4)
local compact=panel.treeRow(gfx.w,78,0,true,18)
local comfortable=panel.treeRow(gfx.w,78,0,true,26)
assert(compact.disclosure.h==18 and comfortable.disclosure.h==26 and compact.textX==comfortable.textX)
pick=8 click(more.x+4,8)
assert(profileWrites==1 and notices[#notices]:find("!Comfortable rows",1,true))
draw(nil,nil,nil,13)
assert(ui.path=="" and not ui.rowsOwned,"closing overflow must not activate a row")
draw(nil,nil,nil,9)
draw(nil,nil,nil,right) draw(nil,nil,nil,right) draw(nil,nil,nil,right) draw(nil,nil,nil,right)
assert(ui.selected=="b" and visible("日本語の素材"))
ui:setQuery("日本語")
ui:setQuery("")
assert(ui.selected=="b","clear Find preserves a visible expanded descendant")
draw(nil,nil,nil,last)
assert(visible("ZZ tail35"))
pick=7 click(more.x+4,8)
assert(profile=="1:compact" and profileWrites==2 and ui.pitch==18)
assert(ui.selected=="tail35" and visible("ZZ tail35"),"density switch keeps a visible keyboard anchor")
assert(write==prior and #nativeActions==0)
print("Project keyboard/Comfortable: 220/530 narrow/wide, sort/tree/Find/scroll, only profile density writes, safe scope and no Delete")

-- Iterative parent chains far deeper than a realistic UI must not lose rows.
local deep=setmetatable({entries={}},panel)
local all,parent={}, ""
for i=1,5000 do
  local id=tostring(i)
  deep.entries[id]=node(id,parent,id,true)
  all[id]=true
  parent=id
end
local allRows,allDepths=deep:visibleRows("","name",false,"",all)
assert(#allRows==5000 and allDepths["5000"]==4999)

-- Compare production Lua against cases emitted by the standalone Lean model.
if arg and arg[1] then
  local token={name=1,type=2,label=3,duration=4,uses=5,ascending=6,descending=7}
  local count=0
  for line in io.lines(arg[1]) do
    local a,b,c,d,e,f=line:match("^(%a+) (%d+) (%d+) ?(%d*) ?(%d*) ?(%d*)$")
    assert(a,("invalid oracle row: %s"):format(line))
    if a=="sound" then
      assert(panel.discoverSound(b=="1",c=="1",d=="1",e=="1")== (f=="1"),line)
    elseif a=="sort" then
      assert((token[panel.sortAction(tonumber(b))] or 0)==tonumber(c),line)
    elseif a=="disclosure" then
      assert(panel.folderExpansion(b=="1",c=="1",d=="1",e=="1")== (f=="1"),line)
    elseif a=="visible" then
      assert(panel.childVisible(b=="1",c=="1")== (d=="1"),line)
    else
      local clicked=tonumber(d)
      local row
      if clicked~=0 then row={id=tostring(clicked),folder=c=="1"} end
      assert(panel.folderTarget(b,row)==e,line)
    end
    count=count+1
  end
  assert(count==100)
end
print("project panel: dense row geometry, nested folder creation, stable asset kinds and checked sorting")


-- Scope changes do not imply a new ReaProject* or even a project revision.
scope,scopeEpoch="comp-a","2"
ui.drag,ui.click={id="clip",x=1,y=1},now
draw(1,1,1)
assert(not ui.drag and not ui.click,"scope switch must discard stale drags and double clicks")
local media={label=0,name="Clip",path="clip.mov",duration=4}
local rootTrack,compTrack,foreignTrack={owner=""},{owner=scope},{owner="comp-b"}
local tracks={rootTrack,foreignTrack,compTrack}
local added,undo={},0
reaper.GetSelectedTrack=function() return rootTrack end
reaper.CountTracks=function()return #tracks end
reaper.GetTrack=function(_,n)return tracks[n+1] end
reaper.GetSetMediaTrackInfo_String=function(track,k,v,set)
  if set then
    assert(track.new,"a track from another scope must not be reassigned")
    if k=="P_EXT:ReaMier.scope" then track.owner=v
    elseif k=="P_EXT:ReaMier.kind" then track.kind=v
    elseif k=="P_EXT:ReaMier.videoTint" then track.tint=v
    else assert(k=="P_NAME",k) end
    return true,v
  end
  if k=="P_EXT:ReaMier.kind" then return true,track.sound and "" or "video" end
  assert(k=="P_EXT:ReaMier.scope",k)
  return track.owner~="",track.owner
end
reaper.PCM_Source_CreateFromFile=function()return {} end
reaper.AddMediaItemToTrack=function(track)
  assert(not track.new or track.kind=="video" and track.owner==scope and track.send==0)
  local item={track=track}
  added[#added+1]=item
  return item
end
reaper.GetSetMediaItemInfo_String=function(item,key,value,set)
  assert(key=="P_EXT:ReaMier.composition")
  if not set then return item.owner~=nil,item.owner or "" end
  item.owner=value
  return true,value
end
reaper.AddTakeToMediaItem=function()return {} end
reaper.SetMediaItemTake_Source=function()return true end
reaper.GetSetMediaItemTakeInfo_String=noop
reaper.SetMediaItemInfo_Value=noop
local previousSelection={selected=true}
reaper.SelectAllMediaItems=function()error("bulk unselect creates an extra Undo point")end
reaper.GetSelectedMediaItem=function()return previousSelection end
reaper.CountSelectedMediaItems=function()return previousSelection.selected and 1 or 0 end
reaper.SetMediaItemSelected=function(item,selected)item.selected=selected end
reaper.UpdateArrange=noop
reaper.Undo_BeginBlock2=function() undo=undo+1 end
reaper.Undo_EndBlock2=noop
ui:insert(media,0,0,2)
assert(ui.status=="Insert sound in Root" and #added==0 and undo==0)
pick=1 ui:av(0,0)
assert(ui.status=="Edit sound in Root" and #added==0 and undo==0)
ui:insert(media,2,0)
assert(ui.status and #added==0 and undo==0,"must not drop into another composition")
ui:insert(media,0,0)
assert(not ui.status and #added==1 and added[1].track==compTrack and added[1].owner==scope and undo==1)
assert(not previousSelection.selected and added[1].selected,"select only the inserted footage")
scope,scopeEpoch="@root","3"
ui:insert(media,3,0)
assert(ui.status and #added==1 and undo==1,"must not drop Root footage into a composition track")
ui:insert(media,1,0)
assert(not ui.status and #added==2 and added[2].track==rootTrack and (added[2].owner or "")=="" and undo==2)
reaper.GetMediaItemTrack=function(item)return item.track end
local soundItem={track={sound=true}}
reaper.GetSelectedMediaItem=function(_,n)return n==0 and added[1] or soundItem end
reaper.CountSelectedMediaItems=function()return 2 end
pick=1 ui:av(0,0)
assert(ui.status and undo==2,"a hidden composition item must not be linked to Sound in Root")

-- A popup can stay open across a scope change.
local showmenu=gfx.showmenu
gfx.showmenu=function() scope,scopeEpoch="comp-c","4" return 2 end
ui:context(media,0,0)
assert(#added==2 and undo==2)
gfx.showmenu=showmenu

-- A new lane is owned and silent before footage is attached. Ownership
-- write failure must roll back both the new item and the new Video track.
local templateColor=0x40c0 -- unflagged native theme payload on REAPER 7.86
reaper.InsertTrackInProject=function(project,index,flags)
  assert(project==0 and index==#tracks and flags==0)
  tracks[#tracks+1]={new=true,color=templateColor}
end
reaper.ColorToNative=function(red,green,blue)
  assert(red==0xc8 and green==0x48 and blue==0x48)
  return red|(green<<8)|(blue<<16)
end
reaper.GetMediaTrackInfo_Value=function(track,key)
  assert(track.new and key=="I_CUSTOMCOLOR")
  return track.color
end
reaper.SetMediaTrackInfo_Value=function(track,key,val)
  assert(track.new)
  if key=="I_CUSTOMCOLOR" then track.color=val
  else assert(key=="B_MAINSEND") track.send=val end
  return true
end
reaper.TrackList_AdjustWindows=noop
reaper.DeleteTrack=function(track)
  assert(table.remove(tracks)==track and track.new)
end
reaper.DeleteTrackMediaItem=function(track,item)
  assert(table.remove(added)==item and item.track==track)
end
local owner=reaper.GetSetMediaItemInfo_String
reaper.GetSetMediaItemInfo_String=function()return false,"" end
ui:insert(media,0,0)
assert(ui.status and #tracks==3 and #added==2 and undo==3)
reaper.GetSetMediaItemInfo_String=owner
ui:insert(media,0,0)
assert(not ui.status and #tracks==4 and #added==3 and added[3].track==tracks[4] and added[3].owner==scope and undo==4)
assert(tracks[4].color==0x14848c8 and tracks[4].tint=="c84848","new Video lane lacks native tint ownership")
scope,scopeEpoch,templateColor="comp-d","5",0x123abcd
ui:insert(media,0,0)
assert(not ui.status and #tracks==5 and tracks[5].color==templateColor and not tracks[5].tint and undo==5,
       "an existing custom color should survive footage insertion")
print("Project scoped footage insertion and Root-only audio commands passed")

-- Native Sound media should be visible before any panel Import. Discovery
-- reads the existing sources without opening them again or touching the RPP.
do
  local sound,videoTrack={sound=true},{}
  local wav={path="Mix/音声.WAV",seconds=22}
  local section={parent=wav,path=wav.path,seconds=2}
  local missing={path="missing.flac",seconds=0}
  local silent={path="",seconds=3}
  local midi={path="Song.mid",quarter=true}
  local looping={path=""}
  looping.parent=looping
  local items={
    {track=videoTrack,pos=1,wav,{path="only-video.mov"}},
    {track=sound,pos=2,section,wav,{path="test.wav",seconds=16}},
    {track=sound,pos=7,wav,missing,silent,midi,looping},
    {track=sound,pos=9,{path="Other/音声.WAV",seconds=11}},
  }
  local scans,transport,background,revision=0,0,0,42
  reaper.CountMediaItems=function(root) assert(root==1) scans=scans+1 return #items end
  reaper.GetMediaItem=function(_,i) return items[i+1] end
  reaper.CountTakes=function(item) return #item end
  reaper.GetTake=function(item,k) return item[k+1] end
  reaper.GetMediaItemTake_Source=function(take) return take end
  reaper.GetMediaSourceParent=function(src) return src.parent end
  reaper.GetMediaSourceLength=function(src) return src.seconds or 0,src.quarter or false end
  reaper.GetMediaSourceFileName=function(src) return src.path end
  reaper.GetMediaItemInfo_Value=function(item,k) assert(k=="D_POSITION") return item.pos end
  reaper.file_exists=function(path) return not path:find("missing",1,true) end
  reaper.GetProjectStateChangeCount=function() return revision end
  reaper.EnumProjects=function(i) if i<=0 then return 1 elseif i==1 then return 2 end end
  reaper.GetPlayStateEx=function(p) return p==1 and transport or background end
  reaper.PCM_Source_CreateFromFile=function() error("discovery must use the existing source") end
  local writes,edits=write,undo
  local function find(data,path)
    local found
    for _,e in pairs(data.entries) do
      if e.path==path then assert(not found,"duplicate media row") found=e end
    end
    return found
  end
  ui=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0},panel.UI)
  gfx.w,gfx.h=560,480
  draw()
  local data=ui.data
  local e=assert(find(data,wav.path),"Sound files imported into Arrange must appear in Project")
  assert(e.name=="音声.WAV" and e.parent=="" and e.duration==22 and panel.assetType(e)=="audio")
  assert(e.uses==3 and table.concat(e.locations,",")=="1,2,7","one use per item, including earlier Video references")
  assert(visible(e.name) and visible("22.00"))
  assert(find(data,"Other/音声.WAV").duration==11,"different folders can share a filename")
  assert(find(data,missing.path).offline)
  assert(not find(data,"") and not find(data,midi.path) and not find(data,"only-video.mov"))
  assert(find(data,"test.wav")==data.entries.far and data.entries.far.name=="素材 0002 音声" and data.entries.far.uses==1)
  assert(not data:remove(e.id),"cannot remove referenced media")
  assert(write==writes and undo==edits)
  ui.selected,ui.multi=e.id,{[e.id]=true}
  revision=revision+1
  local before=scans
  for _,state in ipairs({1,5,4}) do transport,now=state,now+1 draw() end
  transport,background,now=0,1,now+1
  draw()
  assert(scans==before and write==writes,"no automatic rescans during playback or recording")
  background,now=0,now+1
  draw()
  assert(scans==before+1 and find(ui.data,wav.path).id==e.id and write==writes)
  now=now+1 draw()
  assert(scans==before+1,"unchanged projects use the previous index")
  local other=find(ui.data,"Other/音声.WAV")
  assert(ui.data:rename(e.id,"Narration") and ui.data:move(e.id,"f"))
  assert(ui.data:import(other.path,"g"),"explicit Import retains a discovered source")
  local stored=write
  items={}
  local after=panel.load(1)
  local saved=find(after,wav.path)
  assert(saved.name=="Narration" and saved.parent=="f" and saved.uses==0)
  assert(find(after,other.path).parent=="g")
  assert(not find(after,missing.path),"unregistered sources disappear with their last use")
  assert(write==stored and undo==edits)
  reaper.ReaMier_ProjectRoot=function() return 2 end
  transport,now=1,now+1
  draw()
  assert(not ui.data and not visible(e.name),"switching RPP while playing must not expose the previous panel")
end
print("Project native Sound files, sections, duplicate paths, transport deferral and explicit metadata passed")
