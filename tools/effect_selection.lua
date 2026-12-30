-- SPDX-License-Identifier: GPL-3.0-or-later
-- Polling can tell that a selection was added, not the order of multiple
-- additions within one poll. Preserve survivors; append in host order.
local M={}
function M.reconcile(previous,observed)
  local present={}
  for _,id in ipairs(observed) do
    if present[id] then return nil end
    present[id]=true
  end
  local out={}
  for _,id in ipairs(previous) do
    if present[id] then out[#out+1]=id present[id]=false end
  end
  for _,id in ipairs(observed) do
    if present[id] then out[#out+1]=id end
  end
  return out
end
function M.priority(items,tracks)
  if items[1] then return "item",items[1] end
  if tracks[1] then return "track",tracks[1] end
end
local function sameList(a,b)
  if #a~=#b then return false end
  for i,id in ipairs(a) do if b[i]~=id then return false end end
  return true
end
local function sameOwner(a,b)
  return a and b and a.project==b.project and a.scopeEpoch==b.scopeEpoch
    and a.item==b.item and a.take==b.take and a.track==b.track
    and a.itemID==b.itemID and a.takeID==b.takeID and a.trackID==b.trackID and a.reason==b.reason
end
local function checked(r,project,p,kind)
  assert(p and (not r.ValidatePtr2 or r.ValidatePtr2(project,p,kind)), "Selection owner no longer exists")
  return p
end
local function identity(id)
  assert(type(id)=="string" and #id>0,"Invalid selected owner GUID")
  return id
end
local function read(r,project)
  assert(project,"No current project")
  local items,tracks,itemById,trackById={}, {}, {}, {}
  local itemCount,trackCount=r.CountSelectedMediaItems(project),r.CountSelectedTracks(project)
  for n=0,itemCount-1 do
    local item=checked(r,project,r.GetSelectedMediaItem(project,n),"MediaItem*")
    local ok,guid=r.GetSetMediaItemInfo_String(item,"GUID","",false)
    assert(ok)
    local id=identity(guid)
    assert(not itemById[id],"Ambiguous selected item GUID")
    items[#items+1],itemById[id]=id,item
  end
  for n=0,trackCount-1 do
    local track=checked(r,project,r.GetSelectedTrack(project,n),"MediaTrack*")
    local id=identity(r.GetTrackGUID(track))
    assert(not trackById[id],"Ambiguous selected track GUID")
    tracks[#tracks+1],trackById[id]=id,track
  end
  return items,tracks,itemById,trackById,itemCount,trackCount
end
local function capture(r,project,state)
  local itemIDs,trackIDs,items,tracks,ni,nt=read(r,project)
  -- Leaving and returning to a composition may preserve every native pointer
  -- and the project revision. A gesture still belongs to the original visit.
  local command=r.ReaMier_ProjectCommand
  local scopeEpoch=command and command("scopeepoch","",0,0)
  local sameScope=project==state.project and state.owner and scopeEpoch==state.owner.scopeEpoch
  local scope=sameScope and state.owner.scope or command and command("scope","",0,0)
  local orderedItems=M.reconcile(sameScope and state.items or {},itemIDs)
  local orderedTracks=M.reconcile(sameScope and state.tracks or {},trackIDs)
  local kind,key=M.priority(orderedItems,orderedTracks)
  local f={project=project,scopeEpoch=scopeEpoch,scope=scope,
    items=orderedItems,tracks=orderedTracks,itemID=kind=="item" and key or nil}
  if kind=="item" then
    -- Ranking belongs to the item, never its active take. A selected
    -- unsupported item must not redirect an edit to a younger owner.
    f.item=items[f.itemID]
    f.track=checked(r,project,r.GetMediaItemTrack(f.item),"MediaTrack*")
    f.take=r.GetActiveTake(f.item)
    if f.take then
      checked(r,project,f.take,"MediaItem_Take*")
      local ok,id=r.GetSetMediaItemTakeInfo_String(f.take,"GUID","",false)
      assert(ok)
      f.takeID=identity(id)
    else
      f.reason="First selected item has no active take"
    end
  elseif kind=="track" then f.track=tracks[key]
  else f.reason="Select a Video item or track" end
  if f.track then
    f.trackID=identity(r.GetTrackGUID(f.track))
    local _,kind=r.GetSetMediaTrackInfo_String(f.track,"P_EXT:ReaMier.kind","",false)
    if kind~="video" then f.reason=f.item and "First selected item is not on a Video track" or "First selected track is not a Video track" end
    if not f.reason and scope and scope~="" then
      local _,owner
      if f.item then _,owner=r.GetSetMediaItemInfo_String(f.item,"P_EXT:ReaMier.composition","",false)
      else _,owner=r.GetSetMediaTrackInfo_String(f.track,"P_EXT:ReaMier.scope","",false) end
      if (owner or "")~=(scope=="@root" and "" or scope) then
        f.reason="Select a Video item or track in the active composition"
      end
    end
  end
  assert(r.EnumProjects(-1,"")==project and r.CountSelectedMediaItems(project)==ni and r.CountSelectedTracks(project)==nt,
    "Selection changed while being read")
  if not f.reason then f.target=f.take or f.track end
  f.revision=r.GetProjectStateChangeCount and r.GetProjectStateChangeCount(project)
  return f
end
function M.new() return {epoch=0,ownerEpoch=0,items={},tracks={}} end
function M.reset(state)
  state.epoch,state.ownerEpoch=state.epoch+1,state.ownerEpoch+1
  state.project,state.owner,state.items,state.tracks=nil,nil,{},{}
end
function M.poll(r,state)
  local project=r.EnumProjects(-1,"")
  local ok,f=pcall(capture,r,project,state)
  if not ok then
    if state.owner or state.project~=project then M.reset(state) end
    return {reason="Selection unavailable. Select a Video item or track.",epoch=state.epoch,ownerEpoch=state.ownerEpoch}
  end
  local same=sameOwner(state.owner,f)
  if not same then state.ownerEpoch=state.ownerEpoch+1 end
  if not same or not sameList(state.items,f.items) or not sameList(state.tracks,f.tracks) then state.epoch=state.epoch+1 end
  f.ownerEpoch,f.epoch=state.ownerEpoch,state.epoch
  state.project,state.owner,state.items,state.tracks=project,f,f.items,f.tracks
  return f
end
function M.current(expected,live)
  return expected.target and live.target and expected.target==live.target and expected.project==live.project
    and expected.scopeEpoch==live.scopeEpoch and expected.epoch==live.epoch and expected.revision==live.revision
end
return M
