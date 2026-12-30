-- SPDX-License-Identifier: GPL-3.0-or-later
-- Launched only by viewer_disk_reaper.py, in a disposable REAPER profile.
local r=reaper
local function norm(s) return (s or ""):gsub("\\","/"):gsub("/+$",""):lower() end
local root=r.GetResourcePath()
local phase=os.getenv("REAMIER_DISK_TEST_PHASE")
if norm(root)~=norm(os.getenv("REAMIER_DISK_TEST_ROOT")) or
   not norm(root):find("/reamier-disk-",1,true) or
   not ({setup=true,cold=true,warm=true,edited=true,missing=true,custom=true})[phase] then return end
local function write(file,text)
  local f=assert(io.open(root.."/"..file,"w"))
  f:write(text,"\n")
  f:close()
end
local fixture=root.."/viewer.rpp"
local project,track,started,ready,last
local function own(expected)
  local p,path=r.EnumProjects(-1,"")
  assert(p and not r.EnumProjects(1,"") and r.GetPlayStateEx(p)==0,"unexpected tab or transport")
  assert(norm(path)==norm(expected),"unexpected project "..path)
  if track then
    assert(p==project and r.CountTracks(p)==1 and r.GetTrack(p,0)==track,"fixture changed")
  end
  return p
end
local function action(name)
  local id=r.NamedCommandLookup("_REAMIER_"..name)
  assert(id>0,name)
  r.Main_OnCommand(id,0)
end
local function finish(result)
  local path=phase=="setup" and "" or fixture
  own(path)
  if phase=="setup" or r.IsProjectDirty(project)~=0 then
    path=phase=="setup" and fixture or root.."/"..phase..".rpp"
    r.Main_SaveProjectEx(project,path,8)
    own(path)
  end
  assert(r.IsProjectDirty(project)==0,"save failed")
  write("result.json",result)
  r.Main_OnCommand(40004,0)
end
local function begin()
  project=own("")
  assert(r.CountTracks(project)==0 and r.IsProjectDirty(project)==0,"test needs empty tab")
  assert(r.ReaMier_GetRenderDiagnostics,"extension not loaded")
  write("progress.txt",r.GetAppVersion().." ReaMier "..r.ReaMier_GetVersion())
  if phase=="setup" then
    r.InsertTrackAtIndex(0,false)
    track=assert(r.GetTrack(project,0))
    assert(r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.kind","video",true))
    local item=assert(r.AddMediaItemToTrack(track))
    assert(r.SetMediaItemInfo_Value(item,"D_LENGTH",3))
    local take=assert(r.AddTakeToMediaItem(item))
    assert(r.SetMediaItemTake_Source(take,assert(r.PCM_Source_CreateFromFile(root.."/still.png"))))
    assert(r.ReaMier_SetVideoSize(project,640,360))
    r.UpdateArrange()
    finish("{}")
    return
  end
  -- Exercise the cache overlay with the composition row using the same ruler.
  r.SetExtState("ReaMier.UI","mode","Video",false)
  r.Main_openProject("noprompt:"..fixture)
  project=own(fixture)
  track=assert(r.GetTrack(project,0))
  local item=assert(r.GetTrackMediaItem(track,0))
  assert(r.GetMediaItemInfo_Value(item,"D_LENGTH")==3,"original fixture was overwritten")
  if phase=="edited" then
    assert(r.SetMediaItemInfo_Value(item,"D_VOL",0.4))
    assert(r.SetMediaItemInfo_Value(item,"D_LENGTH",1))
  end
  r.SetExtState("ReaMier.UI","mode","Video",false)
  r.SetExtState("ReaMier.UI","layout2.Video.floating","1",false)
  r.GetSet_ArrangeView2(project,true,0,0,0,6)
  r.GetSet_LoopTimeRange2(project,true,false,0,phase=="edited" and 1 or 3,false)
  r.SetEditCurPos(0,false,false)
  r.UpdateArrange()
  assert(r.ReaMier_PrepareProject(project),r.ReaMier_GetLastError(project))
  action("SHOW_VIEWER")
  started=r.time_precise()
  return true
end
local function step()
  if not started then return begin() end
  own(fixture)
  local info=r.ReaMier_GetRenderDiagnostics()
  local writes=assert(tonumber(info:match('"viewer_disk_writes"%s*:%s*(%d+)')),"missing writes")
  local hits=assert(tonumber(info:match('"viewer_disk_hits"%s*:%s*(%d+)')),"missing hits")
  local packet=r.ReaMier_GetNativeViewerCoverage(project,0,6,1000,"")
  local status=("hits=%d writes=%d %s"):format(hits,writes,packet)
  if last~=status then write("progress.txt",status) last=status end
  local now=r.time_precise()
  assert(now-started<45,"idle cache timeout "..r.ReaMier_GetLastError(project).." "..info)
  if phase~="warm" then assert(hits==0,"unexpected disk hit") end
  -- Wait for promotion into the ordinary Viewer RAM ranges, then give
  -- the host a chance to paint its native time ruler before closing.
  if hits+writes>0 and packet:find("r\t0\t",1,true) then
    ready=ready or now
    if now-ready>1.2 then
      action("VIEWER")
      finish(info)
      return
    end
  else
    ready=nil
  end
  return true
end
local function pump()
  local ok,again=pcall(step)
  if not ok then write("failure.txt",tostring(again))
  elseif again then r.defer(pump) end
end
pump()
