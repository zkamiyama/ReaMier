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
