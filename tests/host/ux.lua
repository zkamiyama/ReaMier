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
local tint=assert(fx.pointByPlugin["ReaMier/tint_v1.jsfx"])
assert(tint.name=="Tint" and #tint.values==7 and tint.values[7].initial==1)
local swizzle=assert(fx.pointByPlugin["ReaMier/channel_swizzle_v1.jsfx"])
assert(swizzle.values[2].initial==1 and swizzle.values[2].choices[5]=="Luminance")
assert(fx.enumValue(swizzle.values[2],1.5)==2 and fx.enumValue(tint.values[7],.25)==.25)
assert(not fx.pointByPlugin["ReaMier/unregistered_v1.jsfx"])
local matte=assert(fx.pointByPlugin["ReaMier/matte_morphology_v1.jsfx"])
assert(#matte.values==3 and matte.values[2].choices[2]=="Contract" and matte.values[3].initial==1)
local mosaic=assert(fx.pointByPlugin["ReaMier/mosaic_v1.jsfx"])
assert(#mosaic.values==2 and mosaic.values[1].discrete and mosaic.values[1].initial==8)

assert(p.pathKey("a/b.mov")=="a/b.mov")
assert(not p.canMoveAll(data,{id=true},"id"))
local function frame()
  local fn=assert(loadfile("tools/effect_controls.lua"))
  local noop=function() end
  gfx={init=noop,setfont=noop,set=noop,rect=noop,drawstr=noop,update=noop,getchar=function() return 0 end,
    w=500,h=600,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0}
  reaper.SetExtState=function(section,key,v,persist) assert(section=="ReaMier.UI" and key=="controls" and v=="1" and not persist) end
  reaper.GetExtState=function() return "" end
  reaper.atexit=noop
  reaper.defer=noop
  reaper.GetSelectedMediaItem=function() return item end
  reaper.GetMediaItemTrack=function() return {} end
  reaper.GetSetMediaTrackInfo_String=function(_,k) return true,k:find("kind") and "video" or "" end
  reaper.GetSetMediaItemTakeInfo_String=function() return true,"" end
  reaper.GetTakeName=function() return "素材" end
  reaper.GetMediaItemTakeInfo_Value=function() return 1 end
  reaper.GetCursorPosition=function() return 3 end
  reaper.TakeFX_GetCount=function() return 1 end
  reaper.TakeFX_GetFXName=function() return true,"JS: ReaMier Transform" end
  reaper.TakeFX_GetFXGUID=function() return "guid" end
  reaper.TakeFX_GetEnabled=function() return true end
  reaper.TakeFX_GetNumParams=function() return 5 end
  reaper.TakeFX_GetParamName=function() return true,"Parameter" end
  reaper.TakeFX_GetParam=function() return 0,-1,1 end
  reaper.TakeFX_GetEnvelope=function(_,_,_,create) assert(not create) end
  fn()
end
frame()
assert(p.previewType("素材.JPEG")=="image")
assert(p.previewType("clip.mov")=="video")
assert(p.previewType("audio.wav")=="audio")

reaper.EnumProjects=function(i) if i<3 then return i+100 end end
reaper.DockGetPosition=function(i) return i==3 and 2 or -1 end
local w=assert(loadfile("tools/workspace.lua"))("test")
assert(w.dock(2)==769 and w.dock(3)==0)
local tabs=w.rows("0\t1\t@root\n2\t0\tkey\n9\t0\tclosed\n",{key="煙"})
assert(#tabs==2 and tabs[1].pin and tabs[1].name=="Root")
assert(not tabs[2].pin and tabs[2].name=="煙" and tabs[2].project==102)
local vars,fx,draw,exit={}, {},nil,nil
local function nop() end
reaper={GetExtState=function(s,k)return vars[k] or "" end,SetExtState=function(s,k,v) vars[k]=v end,
NamedCommandLookup=function(n)return ({_REAMIER_SHOW_EFFECTS=1,_REAMIER_PROJECT_PANEL=2,_REAMIER_AUDIO=3,_REAMIER_VIDEO=4,_REAMIER_COMPOSITING=5,_REAMIER_LOCK_VIEWER=6,_REAMIER_SHOW_VIEWER=7})[n] or 0 end,
GetToggleCommandState=function()return vars.mode=="Audio" and 0 or 1 end,
Main_OnCommand=function(id)fx[id]=(fx[id] or 0)+1 if id==3 then vars.mode="Audio" end end,
DockGetPosition=function(i)return i end,ReaMier_ProjectRoot=function()return 1 end,
EnumProjects=function(i)return i==-1 and 1 or i+1 end,time_precise=function()return 1 end,
ReaMier_ProjectCommand=function(op)return ({tabs="0\t0\t@root\n1\t1\tk\n",list="k\t10\t1\tTest\n",sync=""})[op] end,
atexit=function(f) exit=f end,defer=function(f)draw=f end}
gfx={mouse_x=10,mouse_y=5,mouse_cap=0,mouse_wheel=0,w=1400,init=nop,setfont=nop,set=nop,rect=nop,drawstr=nop,getchar=function()return 0 end,measurestr=function(s)return #s*8 end,dock=function()return 513 end,quit=nop,update=nop}
dofile("tools/workspace.lua")
assert(fx[7]==1 and fx[1]==1 and fx[2]==1 and vars.mode=="Video")
gfx.mouse_cap=1 draw()
gfx.mouse_cap=0 draw()
assert(fx[7]==1 and vars.mode=="Audio" and fx[40078]==2)
vars.mode="Compositing" vars["Compositing.slot"]="2" draw()
assert(fx[40455]==1 and fx[7]==2)
exit()
assert(vars.running=="")

local controls=assert(loadfile("tools/effect_controls.lua"))("test")
local catalog=assert(loadfile("tools/point_effects.lua"))()
local menu,index=controls.catalogMenu(catalog,"")
assert(#index==#catalog and menu:find(">Transform",1,true))
local _,filtered=controls.catalogMenu(catalog,"lens")
assert(#filtered==2 and filtered[1].name=="Lens" and filtered[2].name=="Lens Flare")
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
