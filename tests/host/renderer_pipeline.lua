-- SPDX-License-Identifier: Unlicense
-- Actual native editing, source ownership, automation and RPP round-trip gates.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local fixture = assert(os.getenv("REAMIER_PIPELINE_VIDEO"))
local copy_off = os.getenv("REAMIER_PIPELINE_COPY_OFF") == "1"
local bezier = os.getenv("REAMIER_PIPELINE_BEZIER") == "1"
local dense = os.getenv("REAMIER_PIPELINE_DENSE") == "1"
local original_split_preference
local report = {run_id = run_id, passed = false, checks = {}, reaper_version = reaper.GetAppVersion()}
local function check(value, name)
  if not value then error(name, 2) end
  report.checks[#report.checks + 1] = name
end
local function near(a, b) return math.abs(a-b) < 1e-7 end
local function quote(s)
  return '"' .. s:gsub('[%z\1-\31\\"]', function(c)
    if c == '"' then return '\\"' elseif c == '\\' then return '\\\\' end
    return string.format('\\u%04x', string.byte(c))
  end) .. '"'
end
local function item_guid(item) local _, id = reaper.GetSetMediaItemInfo_String(item, "GUID", "", false); return id end
local function find_item(id)
  for i = 0, reaper.CountMediaItems(0) - 1 do
    local item = reaper.GetMediaItem(0, i)
    if item_guid(item) == id then return item end
  end
  error("Item disappeared: " .. id)
end
local function source_type(item)
  local take = reaper.GetActiveTake(item)
  return reaper.GetMediaSourceType(reaper.GetMediaItemTake_Source(take), "")
end
local function prepare()
  check(reaper.ReaMier_PrepareProject(0), "Prepare: " .. reaper.ReaMier_GetLastError(0))
end
local function frame(time)
  local path = project_path .. ".rgba"
  check(reaper.ReaMier_RenderFrame(0, time, path), "Frame: " .. reaper.ReaMier_GetLastError(0))
  local file = assert(io.open(path, "rb")); local data = file:read("*a"); file:close()
  check(#data == 16*16*4, "Native configured output dimensions are used")
  return data
end
local function add_item(track)
  local item = reaper.AddMediaItemToTrack(track)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 2)
  local take = reaper.AddTakeToMediaItem(item)
  reaper.SetMediaItemTake_Source(take, assert(reaper.PCM_Source_CreateFromFile(fixture)))
  return item
end
local function test()
  check(reaper.APIExists("ReaMier_PrepareProject"), "Extension loaded")
  if os.getenv("REAMIER_PIPELINE_COPY_OFF") then
    local found,value=reaper.get_config_var_string("relativeedges")
    check(found and tonumber(value), "Native split-copy preference is readable")
    original_split_preference=value
    local updated=copy_off and (tonumber(value)|8) or (tonumber(value)&~8)
    check(reaper.set_config_var_string("relativeedges",tostring(updated),0)==1,
          "Native split-copy preference "..(copy_off and "disabled" or "enabled").." for this test")
  end
  reaper.Main_OnCommand(40023, 0)
  reaper.SetProjExtState(0, "ReaMier", "width", "16")
  reaper.SetProjExtState(0, "ReaMier", "height", "16")
  for i, name in ipairs({"Sound", "Video", "Send receiver"}) do
    reaper.InsertTrackAtIndex(i-1, false)
    reaper.GetSetMediaTrackInfo_String(reaper.GetTrack(0, i-1), "P_NAME", name, true)
  end
  local sound, video, receiver = reaper.GetTrack(0, 0), reaper.GetTrack(0, 1), reaper.GetTrack(0, 2)
  local original = add_item(sound)
  local original_id = item_guid(original)
  local item = add_item(sound)
  local id = item_guid(item)
  reaper.SetMediaItemInfo_Value(item, "B_MUTE", 1)
  reaper.SetMediaItemInfo_Value(item, "D_VOL", .23)
  reaper.SetMediaItemInfo_Value(item, "D_FADEINLEN", .1)
  reaper.SetMediaItemInfo_Value(item, "D_FADEOUTLEN", .2)
  local send = reaper.CreateTrackSend(video, receiver)
  reaper.SetTrackSendInfo_Value(video, 0, send, "I_SENDMODE", 1)
  reaper.SetOnlyTrackSelected(video)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_MARK_VIDEO_TRACKS"), 0)
  check(reaper.GetMediaTrackInfo_Value(video, "B_MAINSEND") == 0, "Video parent audio send disabled")
  check(reaper.GetTrackSendInfo_Value(video, 0, send, "I_SRCCHAN") == -1, "Pre-FX audio send disabled independently of the gate")
  reaper.Undo_BeginBlock2(0)
  reaper.MoveMediaItemToTrack(item, video)
  reaper.Undo_EndBlock2(0, "Move Sound item to Video", -1)
  prepare()
  item = find_item(id)
  check(source_type(item) == "REAMIER_VIDEO", "Moved item uses silent Video source")
  check(source_type(find_item(original_id)) ~= "REAMIER_VIDEO", "Another item sharing the original media remains native Sound")
  check(reaper.GetMediaItemInfo_Value(item, "B_MUTE") == 0 and near(reaper.GetMediaItemInfo_Value(item, "D_VOL"), 1), "Sound mute and gain do not govern the visual item")
  check(near(reaper.GetMediaItemInfo_Value(item, "D_FADEINLEN"), 0), "Audio fade is parked on conversion")
  check(frame(.5):sub(1,4) == string.char(0,0,255,255), "Video renderer decodes expected blue opaque frame")
  check(reaper.Undo_CanUndo2(0) == "Move Sound item to Video", "Reconciliation adds no second Undo operation")
  check(reaper.Undo_DoUndo2(0) ~= 0, "One Undo returns item to Sound")
  prepare(); item = find_item(id)
  check(reaper.GetMediaItemTrack(item) == reaper.GetTrack(0,0) and source_type(item) ~= "REAMIER_VIDEO", "Undo restores track and native source")
  check(near(reaper.GetMediaItemInfo_Value(item, "D_VOL"), .23) and reaper.GetMediaItemInfo_Value(item, "B_MUTE") == 1, "Undo restores original Sound state")
  check(reaper.Undo_DoRedo2(0) ~= 0, "One Redo returns item to Video")
  prepare(); item = find_item(id)
  check(source_type(item) == "REAMIER_VIDEO", "Redo re-establishes the silent source")
  local take = reaper.GetActiveTake(item)
  local fx = reaper.TakeFX_AddByName(take, "JS: ReaMier Opacity", -1)
  check(fx >= 0, "Video Take parameter bridge loads")
  local envelope = reaper.TakeFX_GetEnvelope(take, fx, 0, true)
  reaper.DeleteEnvelopePointRange(envelope, -1000, 1000)
  reaper.InsertEnvelopePoint(envelope, 0, .2, bezier and 5 or 0, bezier and .63 or 0, false, true)
  reaper.InsertEnvelopePoint(envelope, 2, .8, 0, 0, false, true)
  if dense then
    reaper.DeleteEnvelopePointRange(envelope,-1000,1000)
    for point=0,2048 do
      reaper.InsertEnvelopePoint(envelope,point/1024,.5+.3*math.sin(point*.137),5,.63,false,true)
    end
  end
  reaper.Envelope_SortPoints(envelope)
  local brightness=reaper.TakeFX_AddByName(take,"JS: ReaMier Brightness",-1)
  check(brightness>=0 and reaper.TakeFX_SetParam(take,brightness,0,.5), "Static Video FX exists independently of a curve")
  prepare()
  if dense then
    local _,saved=reaper.GetSetMediaItemInfo_String(item,"P_EXT:ReaMier.take_fx_state","",false)
    check(#saved>65536,"Dense native curve inheritance state exceeds a fixed 64 KiB string buffer")
  end
  local frames = {}; for i=0,19 do frames[i] = frame(i/10) end
  local _,expected_alpha=reaper.Envelope_Evaluate(envelope,.5,48000,1)
  check(math.abs(frames[5]:byte(4) - expected_alpha*255) <= 1, "Take envelope drives frame alpha at project time")
  reaper.Undo_BeginBlock2(0)
  prepare()
  local right = reaper.SplitMediaItem(item, 1)
  check(right ~= nil, "Native Split succeeds")
  if copy_off then check(reaper.TakeFX_GetCount(reaper.GetActiveTake(right))==0, "Native split-copy-off removes child FX before reconciliation") end
  -- Direct scripting keeps inheritance within the same native edit transaction.
  -- Standard Split actions are wrapped by the extension's command hook.
  prepare()
  reaper.Undo_EndBlock2(0, "Split Video", -1)
  prepare()
  check(reaper.TakeFX_GetCount(reaper.GetActiveTake(right))==2, "Split retains both static and automated Video FX")
  for i=0,19 do check(frame(i/10) == frames[i], "Split preserves complete rendered frame " .. i) end
  check(reaper.Undo_CanUndo2(0) == "Split Video", "Split reconciliation preserves single native Undo: "..(reaper.Undo_CanUndo2(0) or "nil"))
  reaper.Undo_DoUndo2(0)
  local redo_before = reaper.Undo_CanRedo2(0) or "nil"
  local _, chunk_before = reaper.GetTrackStateChunk(reaper.GetTrack(0,1), "", false)
  prepare()
  local _, chunk_after = reaper.GetTrackStateChunk(reaper.GetTrack(0,1), "", false)
  local log = assert(io.open(project_path .. ".before-prepare.txt", "wb")); log:write(chunk_before); log:close()
  log = assert(io.open(project_path .. ".after-prepare.txt", "wb")); log:write(chunk_after); log:close()
  check(reaper.Undo_CanRedo2(0) == redo_before, "Preparation preserves Redo: was " .. redo_before .. ", now " .. (reaper.Undo_CanRedo2(0) or "nil"))
  check(reaper.CountTrackMediaItems(reaper.GetTrack(0,1)) == 1, "One Undo removes the split")
  local redo_result = reaper.Undo_DoRedo2(0)
  check(redo_result ~= 0, "Redo Split native operation succeeds")
  check(reaper.CountTrackMediaItems(reaper.GetTrack(0,1)) == 2, "Redo Split restores children before reconciliation, got " .. reaper.CountTrackMediaItems(reaper.GetTrack(0,1)))
  prepare()
  check(reaper.CountTrackMediaItems(reaper.GetTrack(0,1)) == 2, "One Redo restores split children")
  reaper.Main_SaveProjectEx(0, project_path, 8)
  reaper.Main_openProject(project_path); prepare()
  for i=0,19 do check(frame(i/10) == frames[i], "RPP reopen preserves frame " .. i) end
  local child=reaper.GetTrackMediaItem(reaper.GetTrack(0,1),1)
  reaper.Undo_BeginBlock2(0)
  check(reaper.TakeFX_Delete(reaper.GetActiveTake(child),0), "Explicit child FX deletion succeeds")
  reaper.Undo_EndBlock2(0,"Delete child Video FX",-1)
  prepare()
  child=reaper.GetTrackMediaItem(reaper.GetTrack(0,1),1)
  check(reaper.TakeFX_GetCount(reaper.GetActiveTake(child))==1, "An intentionally deleted child FX is not resurrected")
  check(reaper.Undo_DoUndo2(0)~=0,"Native Undo restores explicitly deleted FX")
  prepare()
  for i=0,19 do check(frame(i/10)==frames[i],"Undo FX deletion restores rendered frame "..i) end
  -- A normal Split action must refresh a curve edited since the last capture;
  -- no Prepare call or timer turn is allowed between this edit and the action.
  child=reaper.GetTrackMediaItem(reaper.GetTrack(0,1),1)
  local child_envelope=assert(reaper.TakeFX_GetEnvelope(reaper.GetActiveTake(child),0,0,false))
  local last_point=reaper.CountEnvelopePoints(child_envelope)-1
  local valid,point_time,_,point_shape,point_tension,point_selected=reaper.GetEnvelopePoint(child_envelope,last_point)
  check(valid and reaper.SetEnvelopePoint(child_envelope,last_point,point_time,.95,point_shape,point_tension,point_selected,false),
        "Curve updated immediately before the standard Split action")
  local expected={}
  for _,time in ipairs({1.1,1.4,1.6,1.9}) do
    local _,value=reaper.Envelope_Evaluate(child_envelope,time-1,48000,1)
    expected[#expected+1]={time=time,alpha=value*255}
  end
  reaper.SelectAllMediaItems(0,false)
  reaper.SetMediaItemSelected(child,true)
  reaper.SetEditCurPos(1.5,false,false)
  reaper.Main_OnCommand(40012,0)
  check(reaper.CountTrackMediaItems(reaper.GetTrack(0,1))==3,"Standard Split action produces both children")
  check(reaper.Undo_CanUndo2(0)==reaper.kbd_getTextFromCmd(40012,0),"Standard Split action has one native Undo label")
  prepare()
  for _,sample in ipairs(expected) do
    check(math.abs(frame(sample.time):byte(4)-sample.alpha)<=1,
          "Standard Split refreshes and preserves the latest curve at "..sample.time)
  end
  check(reaper.Undo_DoUndo2(0)~=0,"One Undo reverses the standard Split action")
  prepare()
  check(reaper.CountTrackMediaItems(reaper.GetTrack(0,1))==2,"Standard Split Undo removes exactly its new child")
  video = reaper.GetTrack(0,1)
  reaper.SetOnlyTrackSelected(video)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_MARK_SOUND_TRACKS"), 0)
  prepare()
  check(reaper.GetMediaTrackInfo_Value(video, "B_MAINSEND") == 1, "Returning to Sound restores parent send")
  check(reaper.GetTrackSendInfo_Value(video, 0, 0, "I_SRCCHAN") == 0, "Returning to Sound restores pre-FX send channels")
  check(source_type(find_item(id)) ~= "REAMIER_VIDEO", "Returning to Sound restores original source after split/save/reopen")
  report.passed = true
end
local ok, err = xpcall(test, debug.traceback)
if original_split_preference then
  local restored=reaper.set_config_var_string("relativeedges",original_split_preference,0)==1
  if not restored then report.passed=false; ok=false; err="Native split-copy preference could not be restored" end
end
local entries = {}; for _, name in ipairs(report.checks) do entries[#entries+1] = quote(name) end
local file = assert(io.open(report_path, "wb"))
file:write('{"run_id":',quote(run_id),',"passed":',tostring(report.passed),',"reaper_version":',quote(report.reaper_version),
  ',"copy_off":',tostring(copy_off),',"bezier":',tostring(bezier),',"dense":',tostring(dense),
  ',"standard_split_action":40012,"ui_interaction_verified":false,"checks":[',table.concat(entries,','),'],"error":',quote(ok and "" or err),'}\n'); file:close()
reaper.Main_SaveProjectEx(0, project_path, 8)
reaper.Main_OnCommand(40004, 0)
