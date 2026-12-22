local take={path="video.mov"}
local item={take,take}
reaper={
 ReaMier_ProjectCommand=function() return "" end,
 EnumProjExtState=function(_,_,i) if i==0 then return true,"id","M\t\t0\t5\tvideo.mov\tClip" end end,
 CountMediaItems=function() return 1 end, GetMediaItem=function() return item end,
 CountTakes=function(i) return #i end, GetTake=function(i,n) return i[n+1] end,
 GetMediaItemTake_Source=function(t) return t end,
 GetMediaSourceParent=function() end, GetMediaSourceFileName=function(s) return s.path end,
 file_exists=function() return true end, GetActiveTake=function(i) return i[1] end,
 GetMediaItemInfo_Value=function() return 3 end
}
local p=assert(loadfile("tools/project_panel.lua"))("test")
local data=p.load(1)
assert(data.entries.id.uses==1,"count each item only once across takes")
assert(not data:remove("id"),"cannot remove used footage")
local fx=assert(loadfile("tools/effect_controls.lua"))("test")
assert(fx.clamp(3,0,1)==1)
assert(fx.clamp(-2,-3,4)==-2)
for rate=1,4 do
 for cursor=-10,10 do
  assert(fx.projectTime(fx.localTime(cursor,3,rate),3,rate)==cursor)
 end
end
assert(p.nextGroup({0,1,3})==2)
assert(p.nextGroup({})==1)
assert(p.syncOffset(12,2,1,11,1,1)==0)
assert(p.syncOffset(12,2,2,11,1,1)==1)
assert(fx.defaults("Transform",2)==1)
assert(fx.defaults("Transform",4)==0)
assert(fx.defaults("Opacity",0)==1)
assert(fx.defaults("Brightness",0)==1)
local tint=assert(fx.pointByPlugin["reamier.tint"])
assert(tint.name=="Tint" and #tint.values==7 and tint.values[7].initial==1)
local swizzle=assert(fx.pointByPlugin["reamier.channel_swizzle"])
assert(swizzle.values[2].initial==1 and swizzle.values[2].choices[5]=="Luminance")
assert(fx.enumValue(swizzle.values[2],1.5)==2 and fx.enumValue(tint.values[7],.25)==.25)
assert(not fx.pointByPlugin["reamier.unregistered"])
local matte=assert(fx.pointByPlugin["reamier.matte_morphology"])
assert(#matte.values==3 and matte.values[2].choices[2]=="Contract" and matte.values[3].initial==1)
local mosaic=assert(fx.pointByPlugin["reamier.mosaic"])
assert(#mosaic.values==2 and mosaic.values[1].discrete and mosaic.values[1].initial==8)

assert(p.pathKey("a/b.mov")=="a/b.mov")
assert(not p.canMoveAll(data,{id=true},"id"))
local function frame()
  local fn=assert(loadfile("tools/effect_controls.lua"))
  local noop=function() end
  gfx={init=noop,setfont=noop,set=noop,rect=noop,drawstr=noop,line=noop,circle=noop,triangle=noop,update=noop,getchar=function() return 0 end,
    w=500,h=600,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0}
  reaper.SetExtState=function(section,key,v,persist) assert(section=="ReaMier.UI" and key=="controls" and v=="1" and not persist) end
  reaper.GetExtState=function() return "" end
  reaper.atexit=noop
  reaper.defer=noop
  local frameTrack={}
  reaper.EnumProjects=function() return 0 end
  reaper.CountSelectedMediaItems=function() return 1 end
  reaper.CountSelectedTracks=function() return 0 end
  reaper.GetSelectedMediaItem=function() return item end
  reaper.GetMediaItemTrack=function() return frameTrack end
  reaper.GetTrackGUID=function() return "retime-track" end
  reaper.GetSetMediaItemInfo_String=function() return true,"retime-item" end
  reaper.GetSetMediaTrackInfo_String=function(_,k) return true,k:find("kind") and "video" or "" end
  reaper.GetSetMediaItemTakeInfo_String=function() return true,"" end
  reaper.GetTakeName=function() return "素材" end
  reaper.GetMediaItemTakeInfo_Value=function() return 1 end
  reaper.GetCursorPosition=function() return 3 end
  reaper.TakeFX_GetCount=function() return 1 end
  local remapId,reads="guid",0
  reaper.GetSetMediaItemTakeInfo_String=function(_,k)
    return true,k=="GUID" and "retime-take" or k=="P_EXT:ReaMier.timeRemap" and remapId or ""
  end
  reaper.TakeFX_GetFXName=function() return true,"User renamed this control" end
  reaper.TakeFX_GetNamedConfigParm=function() return true,"ReaMier/video_control_v1.jsfx" end
  reaper.TakeFX_GetFXGUID=function() return "guid" end
  reaper.TakeFX_GetEnabled=function() return true end
  reaper.TakeFX_GetNumParams=function() return 5 end
  reaper.TakeFX_GetParamName=function() return true,"Parameter" end
  reaper.TakeFX_GetParam=function(_,_,slot)
    assert(slot==1,"Time Remap must read seconds")
    reads=reads+1
    return 0,0,86400
  end
  reaper.TakeFX_GetEnvelope=function(_,_,slot,create) assert(slot==1 and not create) end
  fn()
  assert(reads==1)
  remapId="another-guid"
  fn()
  assert(reads==1,"published values cannot become Time Remap")
  local data="RM1 E abc reamier.opacity 1"
  local before,after,draw,proxy
  reaper.GetSetMediaItemTakeInfo_String=function(_,k,v,write)
    if k=="GUID" then return true,"take" end
    if k=="P_EXT:ReaMier.timeRemap" or k=="P_EXT:ReaMier.layer" or k=="P_EXT:ReaMier.effectLabels" then return true,"" end
    assert(k=="P_EXT:ReaMier.videoStack")
    if write then data=v end
    return true,data
  end
  reaper.EnumProjects=function() return 0 end
  reaper.UpdateItemInProject=noop
  reaper.UpdateArrange=noop
  reaper.MarkProjectDirty=noop
  reaper.Undo_BeginBlock2=function() before=data end
  reaper.Undo_EndBlock2=function() after=data end
  reaper.defer=function(f) draw=f end
  reaper.ShowMessageBox=function(m,_,flags) if flags==4 then return 6 end error(m) end
  reaper.TakeFX_GetCount=function() return proxy and 1 or 0 end
  reaper.TakeFX_AddByName=function(_,name) assert(name=="ReaMier/video_control_v1.jsfx") proxy=name return 0 end
  reaper.TakeFX_GetNamedConfigParm=function() return true,proxy end
  reaper.TakeFX_GetFXName=function() return true,"JS: ReaMier Video Control" end
  reaper.TakeFX_SetNamedConfigParm=noop
  reaper.TakeFX_SetParam=function() return true end
  reaper.TakeFX_EndParamEdit=noop
  reaper.TakeFX_GetEnvelope=function() return {} end
  reaper.TakeFX_Delete=function() proxy=nil return true end
  reaper.DeleteEnvelopePointRange=noop
  reaper.InsertEnvelopePoint=function(_,t,v) assert(t==0 and v==1) return true end
  reaper.Envelope_SortPoints=noop
  fn()
  -- Direct scalar key/bridge/undo behavior is now exercised with a native
  -- envelope facade in effect_controls_interaction.lua, not internal points.
  local ext,button={},nil
  reaper.SetExtState=function(_,k,v) ext[k]=v end
  reaper.GetExtState=function(_,k)return ext[k] or "" end
  reaper.genGuid=function()return "token" end
  gfx.drawstr=function(text)if text=="View" then button={gfx.x,gfx.y} end end
  data="RM1 E center reamier.vignette 1"
  draw()
  assert(button)
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=button[1],button[2],1
  draw()
  gfx.mouse_cap=0
  draw()
  assert(ext.guide:match("^token "))
  ext.commit="token 0.25 0.75"
  draw()
  assert(after:find("center_x 0.25") and after:find("center_y 0.75"))
  assert(before=="RM1 E center reamier.vignette 1")
  ext.commit="stale 0.5 0.5"
  draw()
  assert(data==after and data:find("center_x 0.25"))
  data="RM1 E line reamier.beam 1"
  button=nil
  draw()
  assert(button)
  gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=button[1],button[2],1
  draw()
  gfx.mouse_cap=0
  draw()
  assert(ext.guide:match("^token take|line %S+ %S+ %S+ %S+$"))
  ext.commit="token 0.125 0.875 3"
  local original=data
  draw()
  assert(data==original)
  ext.commit="token 0.125 0.875 2"
  draw()
  assert(data:find("start_x 0.125") and data:find("start_y 0.875"))
end
frame()
assert(p.previewType("素材.JPEG")=="image")
assert(p.previewType("clip.mov")=="video")
assert(p.previewType("audio.wav")=="audio")

reaper.EnumProjects=function(i) if i<3 then return i+100 end end
reaper.DockGetPosition=function(i) return i==3 and 2 or -1 end
local w=assert(loadfile("tools/workspace.lua"))("test")
assert(w.dock(2)==769 and w.dock(3)==0)
assert(w.docked("project","Video")==769,"missing side must fall back to attached docker")
reaper.DockGetPosition=function(i) return i==0 and 0 or i==3 and 2 or -1 end
assert(w.docked("timeline","Audio")==769,"Audio keeps its existing top Timeline fallback")
assert(w.docked("timeline","Video")==1,"Video prefers the native bottom footer")
local tabs=w.rows("0\t1\t@root\n2\t0\tkey\n9\t0\tclosed\n",{key="煙"})
assert(#tabs==2 and tabs[1].pin and tabs[1].name=="Root")
assert(not tabs[2].pin and tabs[2].name=="煙" and tabs[2].project==102)
local vars,fx,draw,exit={}, {},nil,nil
local function nop() end
reaper={GetExtState=function(s,k)return vars[k] or "" end,SetExtState=function(s,k,v) vars[k]=v end,
NamedCommandLookup=function(n)return ({_REAMIER_SHOW_EFFECTS=1,_REAMIER_PROJECT_PANEL=2,_REAMIER_AUDIO=3,_REAMIER_VIDEO=4,_REAMIER_COMPOSITING=5,_REAMIER_LOCK_VIEWER=6,_REAMIER_SHOW_VIEWER=7,_REAMIER_CREATE_VIDEO_TRACK=8})[n] or 0 end,
GetToggleCommandState=function()return vars.mode=="Audio" and 0 or 1 end,
Main_OnCommand=function(id)fx[id]=(fx[id] or 0)+1 if id==3 then vars.mode="Audio" end end,
DockGetPosition=function(i)return i end,ReaMier_ProjectRoot=function()return 1 end,
EnumProjects=function(i)return i==-1 and 1 or i+1 end,time_precise=function()return 1 end,
ReaMier_ProjectCommand=function(op)return ({tabs="0\t0\t@root\n1\t1\tk\n",list="k\t10\t1\tTest\n",sync=""})[op] end,
atexit=function(f) exit=f end,defer=function(f)draw=f end}
local videoButton
gfx={mouse_x=10,mouse_y=5,mouse_cap=0,mouse_wheel=0,w=1400,init=nop,setfont=nop,set=nop,rect=nop,
drawstr=function(label) if label=="+ Video Track" then videoButton={gfx.x+2,gfx.y+2} end end,getchar=function()return 0 end,measurestr=function(s)return #s*8 end,dock=function()return 513 end,quit=nop,update=nop}
dofile("tools/workspace.lua")
assert(fx[7]==1 and fx[1]==1 and fx[2]==1 and vars.mode=="Video")
assert(videoButton and not fx[8],"entering Video workspace must not create a track")
gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap=videoButton[1],videoButton[2],1
draw() draw()
gfx.mouse_cap=0 draw()
assert(fx[8]==1,"Video Track button must dispatch once per press")
gfx.mouse_x,gfx.mouse_y=10,5
gfx.mouse_cap=1 draw()
gfx.mouse_cap=0 draw()
assert(fx[7]==1 and vars.mode=="Audio" and fx[40078]==2)
vars.mode="Compositing" vars["Compositing.slot"]="2" draw()
assert(fx[40455]==1 and fx[7]==2)
exit()
assert(vars.running=="")
-- Exercise the actual gfx controllers, including a reset racing the old exit callback.
do
  local layout=assert(loadfile("tools/workspace.lua"))("test")
  local position
  gfx.init=function(_,_,_,v) position=v end
  gfx.dock=function(v) if v>=0 then position=v end return position end
  vars.mode="Video"
  for _,role in ipairs({"project","controls","timeline"}) do
    local a="layout2.Video."
    local b="layout2.Compositing."
    vars[a.."default."..role]="1"
    vars[b.."default."..role]="3"
    vars[b..role]="" -- fresh mode for this case; earlier gfx mock always reported docker 2
    vars[a..role]="1025" -- floating docker must never win over an attached one
    local sync,save=layout.panel(role,"test",100,100)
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
  end
end


local controls=assert(loadfile("tools/effect_controls.lua"))("test")
local catalog=assert(loadfile("tools/point_effects.lua"))()
local takeCatalog=controls.effectCatalog(catalog,"",true)
local trackCatalog=controls.effectCatalog(catalog,"",false)
assert(#takeCatalog==#catalog+4 and #trackCatalog==#catalog+3 and catalog[183].name=="Rolling Shutter")
local filtered=controls.effectCatalog(catalog,"lens",false)
assert(#filtered==3 and filtered[3].name=="Lens Reveal" and filtered[1].name=="Lens" and filtered[2].name=="Lens Flare")
local samples={}
for i=1,256 do samples[i]=math.sin(2*math.pi*8*(i-1)/256) end
local bands=controls.analyze(samples,true)
assert(bands[4]>.9 and bands[1]<.01 and bands[8]<.01)
local wave=controls.analyze(samples,false)
assert(#wave==8 and wave[1]>.9)

local stack=assert(loadfile("tools/video_stack.lua"))()
local def={plugin="test",values={{key="gain",initial=1,low=0,high=4}}}
local entry=stack.new(def,"guid")
local c=entry.params.gain
stack.put(c,2,3)
stack.put(c,0,1)
assert(stack.eval(c,1)==2)
local saved=stack.encode({entry})
stack.put(c,2,2)
assert(#c.keys==2 and stack.eval(c,1)==1.5)
local restored=stack.decode(saved,{test=def})
assert(stack.encode(restored)==saved and stack.eval(restored[1].params.gain,1)==2)
assert(not pcall(stack.decode,saved.." E guid test 1",{test=def}))
assert(not pcall(stack.decode,"RM2",{test=def}))

local editor=assert(loadfile("tools/effect_controls.lua"))("test")
local mode={keys={{1,5},{4,1}}}
assert(stack.eval(mode,3,true)==5)
assert(stack.eval(mode,4,true)==1)
assert(stack.eval(mode,3,false)>1 and stack.eval(mode,3,false)<5)
assert(editor.curvePoints(.9,.2,.7)[2]==.2)
assert(editor.rampValue(0,.8,1,.25,.25)==.8)
assert(editor.rampValue(0,.8,1,.25,.125)==.4)
local host={
  CountTracks=function()return 4 end,
  GetTrack=function(_,i)return i end,
  GetSetMediaTrackInfo_String=function(i)return true,i%2==0 and "audio" or "video" end,
  GetTrackName=function(i)return true,i==1 and ">A|B" or "Sky" end
}
local maps=editor.mapMenu(host,512)
assert(#maps==3 and maps[2]=="1  >A B" and maps[3]=="2  Sky")
assert(#editor.mapMenu(host,1)==2)
assert(editor.rgb({{key="a_r"},{key="a_g"},{key="a_b"}},1))
assert(not editor.rgb({{key="a_r"},{key="b_g"},{key="a_b"}},1))
for _,def in ipairs(catalog) do
  for _,d in ipairs(def.values) do
    assert(d.kind and d.hold==(d.kind=="toggle" or d.kind=="enum" or d.kind=="track"))
  end
end
local md={plugin="test",values={{key="map_track",kind="track",initial=0}}}
local ms=stack.decode("RM1 E a test 1 P map_track 1 - 0 R chosen",{test=md})
assert(ms[1].params.map_track.target=="chosen")
assert(stack.encode(ms)=="RM1 E a test 1 P map_track 1 - 0 R chosen")
assert(not pcall(stack.decode,"RM1 E a test 1 P map_track 1 - 0 R chosen R b",{test=md}))
local ramp=editor.pointByPlugin["reamier.gradient_map"]
local custom=stack.new(ramp,"m")
custom.stops={{id="a",x=0,r=0,g=0,b=0},{id="b",x=1000000,r=1,g=1,b=1}}
local payload=stack.encode({custom})
assert(stack.decode(payload,{[ramp.plugin]=ramp})[1].stops[2].id=="b")
assert(not pcall(stack.decode,payload.." K c 1000000 1 0 0",{[ramp.plugin]=ramp}))
local serial=0
local points=editor.makeStops("Curves",function(n)return ({.1,.5,.75})[n+1] end,
  function() serial=serial+1 return tostring(serial) end)
assert(#points==5 and points[5].x==1000000)
local function near(a,b,tol) assert(math.abs(a-b)<(tol or 1e-9),a.." vs "..b) end
assert(points[1].auto and points[4].auto and not points[5].auto)
-- At x=1/8, the first segment's secant is .4 and its next tangent is capped at .6.
near(editor.sampleStops(points,125000),.04375)
local tones=editor.curvePoints(.15,.5,.85)
near(editor.toneValue(tones,.125),.0675)
near(editor.toneValue(tones,.375),.3075)
for j=0,4 do near(editor.toneValue(tones,j/4),tones[j+1]) end
for _,values in ipairs({tones,editor.curvePoints(.25,.5,.75),editor.curvePoints(.1,.1,.9),
                        editor.curvePoints(.9,.3,.2),editor.curvePoints(0,0,0)}) do
  local prev=-1
  for j=0,4096 do
    local x=j/4096
    local y=editor.toneValue(values,x)
    assert(prev<=y+1e-12 and y>=-1e-12 and y<=1+1e-12)
    if values[2]==.25 and values[3]==.5 then near(y,x) end
    prev=y
  end
  for _,x in ipairs({.25,.5,.75}) do
    local h=1e-7
    local y=editor.toneValue(values,x)
    near((y-editor.toneValue(values,x-h))/h,(editor.toneValue(values,x+h)-y)/h,1e-5)
  end
end
local def=editor.pointByPlugin["reamier.curves"]
local curveDefs={[def.plugin]=def,[ramp.plugin]=ramp}
local authored=stack.new(def,"smooth")
authored.stops=points
local baked=stack.encode({authored})
assert(baked:match(" J "))
local savedPoints=stack.decode(baked,curveDefs)[1].stops
near(editor.sampleStops(savedPoints,125000),.04375)
points[1].auto=nil
near(editor.sampleStops(points,125000),.05) -- legacy and deliberately selected Linear
points[1].outgoing,points[1].incoming=0,1000000
near(editor.sampleStops(points,62500),.015625) -- legacy Smooth/ease
assert(not pcall(stack.decode,baked:gsub(" J "," J J ",1),curveDefs))
assert(not pcall(stack.decode,baked:gsub("reamier.curves","reamier.gradient_map"),curveDefs))
assert(not pcall(stack.decode,baked:gsub(" J "," J Q 0 1000000 ",1),curveDefs))
local turning={{x=0,r=0,g=1,b=.2,auto=true},{x=200000,r=.9,g=.3,b=.2,auto=true},
               {x=1000000,r=.4,g=.6,b=.9}}
for j=1,2 do
  local a,b=turning[j],turning[j+1]
  for n=0,50 do
    local rgb={editor.sampleStops(turning,a.x+(b.x-a.x)*n/50)}
    for i,key in ipairs({"r","g","b"}) do
      assert(rgb[i]>=math.min(a[key],b[key])-1e-12 and rgb[i]<=math.max(a[key],b[key])+1e-12)
    end
  end
end
-- Graph must paint a real sampled curve, not just update the shader.
local segments={}
gfx={mouse_x=-1,mouse_y=-1,set=function() end,rect=function() end,circle=function() end,
     line=function(x0,y0,x1,y1) segments[#segments+1]={x0,y0,x1,y1} end}
editor.graph("Curves",0,0,128,function(n) return ({.15,.5,.85})[n+1] end,nil,false)
local sample
for _,l in ipairs(segments) do if l[3]==16 and l[1]<l[3] then sample=l[4] end end
assert(sample,"No sampled stroke between control vertices")
near(1-sample/110,.0675)
-- Exercise explicit modes through the same menu callbacks used by the editor.
gfx.mouse_x,gfx.mouse_y=0,95
local function edit(_,cb) cb() end
for _,mode in ipairs({3,6,4}) do
  gfx.showmenu=function(menu) assert(menu:match("Auto curve")) return mode end
  editor.customGraph(points,true,0,0,100,100,true,edit)
  if mode==3 then near(editor.sampleStops(points,125000),.05)
  elseif mode==6 then near(editor.sampleStops(points,125000),.04375)
  else near(editor.sampleStops(points,62500),.015625) end
end
gfx=nil
assert(editor.sampleStops(points,1000000)==1)
for _,def in pairs(editor.pointByPlugin) do
  assert(not def.layoutError,def.layoutError)
  assert(not def.viewer.channel_x and not def.viewer.radius_x)
end
for _,rgb in ipairs({{1,0,0},{0,0,0},{1,1,1},{.2,.8,.4},{.8,.25,.4},{.3,.1,3}}) do
  local result={editor.fromHSV(editor.toHSV(table.unpack(rgb)))}
  for i=1,3 do assert(math.abs(rgb[i]-result[i])<1e-8) end
end
local meshDef=editor.pointByPlugin["reamier.mesh_warp"]
local meshDefs={[meshDef.plugin]=meshDef}
local record="RM1 E grid "..meshDef.plugin.." 1 M 2 2 2 0 0 0 0 0 0 1 -1"
local mesh=stack.decode(record,meshDefs)
assert(stack.decode(stack.encode(mesh),meshDefs)[1].grid[8]==-1)
assert(not pcall(stack.decode,record:gsub("M 2","M 65"),meshDefs))
assert(not pcall(stack.decode,record:gsub("1 %-1","1 -2"),meshDefs))
local gridUI=assert(loadfile("tools/grid_editor.lua"))()
local resized=gridUI.resize(mesh[1].grid,5,3)
assert(#resized==30 and resized[29]==1 and resized[30]==-1)
assert(resized[15]==.25 and resized[16]==-.25)
assert(not pcall(gridUI.resize,resized,1,2))
local sdk=assert(loadfile("tools/effect_ui.lua"))()
local beam=assert(editor.pointByPlugin["reamier.beam"])
assert(beam.viewer.start_x=="start_y" and beam.viewer.end_x=="end_y")
assert(ramp.ui.editor=="map")
assert(not sdk.evaluate("return os.execute('false')",beam,"ui"))
assert(not sdk.evaluate("while true do end",beam,"ui"))
assert(not sdk.evaluate("point('unknown','start_y')",beam,"viewer"))
assert(not sdk.evaluate("point('start_y','start_y')",beam,"viewer"))
assert(not sdk.evaluate("group('Bad','unknown')",beam,"ui"))
assert(sdk.evaluate("point('start_x','start_y')",beam,"viewer").start_x=="start_y")
local profile="RM1 E effect "..beam.plugin.." 1 L a 0 0 0 0 0 1 L b 1000000 1 1 1 1 0"
local profiles={[beam.plugin]=beam}
local savedProfile=stack.decode(profile,profiles)
assert(savedProfile[1].stops[2].opacity==0)
assert(stack.decode(stack.encode(savedProfile),profiles)[1].stops[1].size==0)
assert(not pcall(stack.decode,profile:gsub("1 0$","1 3"),profiles))
local echo=editor.pointByPlugin["reamier.echo"]
local weights="RM1 E fx "..echo.plugin.." 1 W 3 1 0 0.5"
local echoDefs={[echo.plugin]=echo}
local w=stack.decode(weights,echoDefs)
assert(stack.decode(stack.encode(w),echoDefs)[1].weights[3]==.5)
assert(not pcall(stack.decode,weights:gsub("W 3","W 257"),echoDefs))
assert(not pcall(stack.decode,weights:gsub("0.5$","-1"),echoDefs))
local chain="RM1 E one "..beam.plugin.." 1 E two "..echo.plugin.." 1 U one"
local defs={[beam.plugin]=beam,[echo.plugin]=echo}
local stages=stack.decode(chain,defs)
assert(stages[2].upstream=="one")
assert(stack.decode(stack.encode(stages),defs)[2].upstream=="one")
assert(not pcall(stack.encode,{stages[2],stages[1]}))
assert(not pcall(stack.decode,chain:gsub("U one","U two"),defs))
local external=stack.decode(chain:gsub("U one","U @node:track|stage"),defs)
assert(stack.decode(stack.encode(external),defs)[2].upstream=="@node:track|stage")
local wheels=assert(loadfile("tools/color_wheel.lua"))()
local dx,dy,lum=wheels.position(.7,.1,.3)
local r1,g1,b1=wheels.rgb(dx,dy,lum)
assert(math.abs(r1-.7)<1e-9 and math.abs(g1-.1)<1e-9 and math.abs(b1-.3)<1e-9)
assert(math.abs(wheels.angle(720,0,-1)-630)<1e-8)
assert(math.abs(wheels.angle(-350,1,0)+360)<1e-8)
assert(editor.pointByPlugin["reamier.cdl"].ui.wheels[2].index==4)
assert(not sdk.evaluate("wheel('Tint','start_x')",beam,"ui"))
local audio=editor.pointByPlugin["reamier.audio_display"]
local audioDefs={[audio.plugin]=audio}
local audioText="RM1 E audio "..audio.plugin.." 1 A guid 128 P band_127 0 - 1 0 0.5"
local audioStack=stack.decode(audioText,audioDefs)
assert(#audioStack[1].def.values==134 and #audio.values==14)
assert(stack.decode(stack.encode(audioStack),audioDefs)[1].params.band_127.keys[1][2]==.5)
assert(not pcall(stack.decode,audioText:gsub("128","129"),audioDefs))
local spectrum=editor.analyze(samples,true,128)
assert(#spectrum==128 and spectrum[8]>.99 and spectrum[19]<.01)
assert(#editor.analyze(samples,false,32)==32)
assert(sdk.evaluate("overlay('alpha')",beam,"viewer").overlay==1)
assert(not sdk.evaluate("overlay('readback')",beam,"viewer"))
local wipe=editor.pointByPlugin["reamier.gradient_wipe"]
local wipeText="RM1 E wipe "..wipe.plugin.." 1 P map_track 1 - 0 R dest P gradient_track 2 - 0 G gradient"
local wipeDefs={[wipe.plugin]=wipe}
local decoded=stack.decode(wipeText,wipeDefs)
assert(stack.decode(stack.encode(decoded),wipeDefs)[1].params.gradient_track.target=="gradient")
assert(decoded[1].params.map_track.target=="dest")
assert(editor.rgb(editor.pointByPlugin["reamier.fill"].values,1))
assert(editor.rgb(editor.pointByPlugin["reamier.color_replace"].values,4))
assert(editor.pointByPlugin["reamier.channel_mixer"].ui.editor=="matrix")
local flare=editor.pointByPlugin["reamier.lens_flare"]
local flareDefs={[flare.plugin]=flare}
local ghostText="RM1 E flare "..flare.plugin.." 1 F one -1 0.1 0.5 0 1 0"
local ghosts=stack.decode(ghostText,flareDefs)
assert(stack.decode(stack.encode(ghosts),flareDefs)[1].ghosts[1].axis==-1)
assert(not pcall(stack.decode,ghostText.." F one 2 0.1 0.1 0 1 1",flareDefs))
local dynamic=stack.new(ramp,"keys")
dynamic.stops={{id="first",x=0,r=0,g=0,b=0},{id="last",x=1000000,r=1,g=1,b=1}}
stack.toggleShape(dynamic,0)
dynamic.stops[1].r=1
stack.toggleShape(dynamic,2)
local mid=stack.decode(stack.encode({dynamic}),{[ramp.plugin]=ramp},1)[1]
assert(mid.stops[1].r==.5)
mid.stops[1].id="changed"
stack.toggleShape(mid,1)
local held=stack.decode(stack.encode({mid}),{[ramp.plugin]=ramp},.75)[1]
assert(held.stops[1].r==0 and held.stops[1].id=="first")
local defs={[ramp.plugin]=ramp}
held.stops[1].r=.25
stack.updateShape(held,.75)
assert(#held.frames==4)
assert(stack.decode(stack.encode({held}),defs,.75)[1].stops[1].r==.25)
stack.toggleShape(held,.75)
assert(held.stops[1].r==0)
held.stops=nil
stack.updateShape(held,.75)
assert(not held.frames)
assert(not pcall(stack.decode,"RM1 E x "..ramp.plugin.." 1 T 0 T~0~K",defs))
local bez={{x=0,r=0,g=0,b=0,id="a",outgoing=0,incoming=1000000},{x=1000000,r=1,g=1,b=1,id="b"}}
assert(editor.sampleStops(bez,250000)==.15625)
held.stops=bez
assert(stack.decode(stack.encode({held}),defs)[1].stops[1].incoming==1000000)
assert(sdk.evaluate("overlay('histogram')",beam,"viewer").overlay==4)
local picked,space=editor.sampledRGB("acescg -0.5 3 1.25")
assert(space=="acescg" and picked[1]==-.5 and picked[2]==3 and picked[3]==1.25)
assert(not editor.sampledRGB("srgb 1 0 1e500") and not editor.sampledRGB("bad 1 1 1"))
local mock={
  CountTracks=function() return 4 end, GetTrack=function(_,n)return n end,
  GetParentTrack=function(t)return t==3 and 10 or 0 end,
  GetMediaTrackInfo_Value=function()return 0 end,
  GetTrackName=function(t)return true,"Video "..t end,
  GetSetMediaTrackInfo_String=function(t,key)
    if key=="P_EXT:ReaMier.kind" then return true,"video" end
    return true,chain
  end,
  GetTrackGUID=function(n)return "owner"..n end,CountTrackMediaItems=function()return 0 end
}
local names,refs=editor.siblingStages(mock,1,{[beam.plugin]=beam,[echo.plugin]=echo})
assert(#names==2 and refs[1]=="@node:owner2|one" and refs[2]=="@node:owner2|two")
local shape=editor.pointByPlugin["reamier.shape_fill"]
local poly=stack.new(shape,"poly")
poly.path={{id="a",0,0,0,0,0,1},{id="b",1,0,0,1,0,0},{id="c",1,1,0,0,0,0}}
stack.toggleShape(poly,0)
stack.splitSegment(poly.path,1,"mid")
assert(#poly.path==4 and poly.path[2][1]==.5 and poly.path[2][2]==.75)
stack.updateShape(poly,2)
local function readPath(t) return stack.decode(stack.encode({poly}),{[shape.plugin]=shape},t)[1].path end
assert(#readPath(1)==3 and readPath(2)[2].id=="mid")
local pairsUI=sdk.evaluate("group('端点','start_x')\npad('start_x','start_y')",beam,"ui")
assert(pairsUI and pairsUI.groups.start_x=="端点" and pairsUI.pads[1].x==1)
assert(not sdk.evaluate("pad('start_x','start_x')",beam,"ui"))
assert(not sdk.evaluate("pad('start_x','missing')",beam,"ui"))
local custom={plugin=beam.plugin,values=beam.values}
sdk.attach("tools/",custom,"profiles/",function(path)
  if path=="profiles/effects/beam/ui.lua" then return "group('Test','start_x')" end
  if path=="profiles/effects/beam/viewer.lua" then return "invalid()" end
  if path=="tools/effects/beam/viewer.lua" then return "point('start_x','start_y')" end
end)
assert(custom.layoutError and custom.viewer.start_x=="start_y" and custom.ui.groups.start_x=="Test")
local readout=editor.pointByPlugin["reamier.readout"]
local title=stack.new(readout,"label")
title.caption={text="日本語 A",font="Yu Gothic",w=2,h=1,mask="007f"}
local textDefs={[readout.plugin]=readout}
local persisted=stack.encode({title})
local restored=stack.decode(persisted,textDefs)[1].caption
assert(restored.text=="日本語 A" and restored.font=="Yu Gothic" and restored.mask=="007f")
assert(not pcall(stack.decode,persisted:gsub("007f","ff"),textDefs))
local temp={dest=-1,x=3,y=4,mode=0,setfont=function()end,measurestr=function()return 2,1 end,
  setimgdim=function()end,getimgdim=function()return 6,5 end,
  set=function()end,rect=function()end,drawstr=function()end,getpixel=function()return 1,1,1 end}
assert(editor.captionMask(temp,"日本語","Yu Gothic").mask==string.rep("ff",30))
assert(temp.dest==-1 and temp.x==3 and temp.y==4)
temp.getpixel=function()error("mock") end
assert(not pcall(editor.captionMask,temp,"title","Arial") and temp.dest==-1)

-- Drive the actual deferred Effect Controls panel instead of testing a second UI model.
local function numericPanel()
  local preview=""
  local nop=function() end
  local take,item,track,project={},{},{},{}
  local revision,writeCount,undoCount,cursor=0,0,0,0
  local data=""
  local draw,key
  gfx={init=nop,setfont=nop,set=nop,rect=nop,circle=nop,line=nop,triangle=nop,drawstr=nop,update=nop,getchar=function() local k=key or 0 key=nil return k end,
    w=500,h=600,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0}
  reaper={GetExtState=function() return "" end,SetExtState=function(_,k,v) if k=="scrub" then preview=v end end,atexit=nop,
    defer=function(f) draw=f end,GetSelectedMediaItem=function() return item end,
    CountSelectedMediaItems=function() return 1 end,CountSelectedTracks=function() return 0 end,
    GetTrackGUID=function() return "number-track" end,GetMediaItemTrack=function() return track end,GetActiveTake=function() return take end,
    GetSetMediaTrackInfo_String=function(_,k) return true,k:find("kind") and "video" or "" end,
    GetSetMediaItemTakeInfo_String=function(_,k,s,write)
      if k=="P_EXT:ReaMier.timeRemap" or k=="P_EXT:ReaMier.layer" or k=="P_EXT:ReaMier.effectLabels" then return true,"" end
      if k=="GUID" then return true,"take1" end
      assert(k=="P_EXT:ReaMier.videoStack")
      if write then data=s writeCount=writeCount+1 revision=revision+1 end
      return true,data
    end,
    GetSetMediaItemInfo_String=function()return true,"clip1" end,GetTakeName=function() return "Clip" end,GetMediaItemInfo_Value=function(_,k) return k=="D_LENGTH" and 10 or 0 end,
    GetMediaItemTakeInfo_Value=function() return 1 end,GetCursorPosition=function() return cursor end,
    TakeFX_GetCount=function() return 0 end,
    EnumProjects=function() return project end,GetProjectStateChangeCount=function() return revision end,
    UpdateItemInProject=nop,UpdateArrange=nop,MarkProjectDirty=nop,genGuid=function() return "fx1" end,
    Undo_BeginBlock2=function() undoCount=undoCount+1 end,Undo_EndBlock2=nop,
    GetUserInputs=function() error("numeric editing opened a modal dialog") end,
    ShowMessageBox=function(text) error(text) end}
  local function input(x,y,cap,k)
    gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x,y,cap,k
    draw()
  end
  dofile("tools/effect_controls.lua")
  assert(data=="" and undoCount==0)
  -- Default Position X row; click starts an inline edit, not a real effect or Undo.
  input(390,110,1) input(410,110,1)
  assert(preview:find("reamier.transform translate_x") and data=="" and undoCount==0)
  input(410,110,1,27) input(410,110,0)
  assert(preview=="" and data=="")
  input(390,110,1) input(390,110,0)
  input(390,110,0,52) input(390,110,0,50) -- 42
  assert(data=="" and undoCount==0)
  input(390,110,0,13)
  assert(data:find("translate_x 42") and writeCount==1 and undoCount==1)
  -- Find this now-materialized Position X value row via its rendered text.
  local numericRow
  gfx.drawstr=function(s) if s=="42" then numericRow=gfx.y end end
  input(420,0,0)
  assert(numericRow)
  input(340,numericRow,1) input(340,numericRow,0)
  input(340,numericRow,0,57) input(340,numericRow,0,27)
  assert(data:find("translate_x 42") and writeCount==1 and undoCount==1)
  input(340,numericRow,1) input(360,numericRow,1) input(370,numericRow,1)
  assert(writeCount==1 and undoCount==1)
  assert(preview:find("fx1 reamier.transform translate_x"))
  input(370,numericRow,0)
  assert(preview=="")
  assert(writeCount==2 and undoCount==2 and not data:find("translate_x 42"))
  -- A target/revision change mid-gesture must not edit another saved state.
  input(340,numericRow,1) input(350,numericRow,1)
  revision=revision+1
  input(350,numericRow,0)
  assert(writeCount==2 and undoCount==2)
end
numericPanel()
