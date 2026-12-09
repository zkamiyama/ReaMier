-- SPDX-License-Identifier: Unlicense
-- Run through run_decoder_capabilities.py in one persistent isolated resource.
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local video_path = assert(os.getenv("REAMIER_DECODER_VIDEO"))
local image_path = assert(os.getenv("REAMIER_DECODER_IMAGE"))
local expect_tools = os.getenv("REAMIER_DECODER_EXPECT_TOOLS") == "1"
local report = {run_id = assert(os.getenv("REAMIER_TEST_RUN_ID")), passed = false, checks = {},
                reaper_version = reaper.GetAppVersion(), ui_interaction_verified = false}
local function quote(text)
  return '"' .. text:gsub('[%z\1-\31\\"]', function(char)
    if char == '"' then return '\\"' end
    if char == '\\' then return '\\\\' end
    return string.format('\\u%04x', string.byte(char))
  end) .. '"'
end
local function json(value)
  if type(value) == 'string' then return quote(value) end
  if type(value) == 'number' or type(value) == 'boolean' then return tostring(value) end
  if type(value) ~= 'table' then return 'null' end
  if value.raw_json then return value.raw_json end
  local count, array = 0, true
  for key in pairs(value) do count = count + 1; if type(key) ~= 'number' then array = false end end
  local fields = {}
  if array then
    for i = 1, count do fields[#fields + 1] = json(value[i]) end
    return '[' .. table.concat(fields, ',') .. ']'
  end
  for key, item in pairs(value) do fields[#fields + 1] = quote(key) .. ':' .. json(item) end
  return '{' .. table.concat(fields, ',') .. '}'
end
local function check(value, message)
  assert(value, message)
  report.checks[#report.checks + 1] = message
end
local function test()
  check(reaper.APIExists("ReaMier_GetDecoderCapabilities") and reaper.APIExists("ReaMier_GetNativeMediaInfo"),
        "Decoder diagnostic APIs remain registered")
  report.capabilities = {raw_json = reaper.ReaMier_GetDecoderCapabilities()}
  reaper.Main_OnCommand(40023, 0)
  reaper.InsertTrackAtIndex(0, false)
  local sound = reaper.GetTrack(0, 0)
  reaper.SetOnlyTrackSelected(sound)
  local item = reaper.AddMediaItemToTrack(sound)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 2)
  reaper.SetMediaItemInfo_Value(item, "B_LOOPSRC", 0)
  local take = reaper.AddTakeToMediaItem(item)
  local source = assert(reaper.PCM_Source_CreateFromFile(video_path))
  reaper.SetMediaItemTake_Source(take, source)
  local count = reaper.CountTracks(0)
  local gain = reaper.GetMediaItemTakeInfo_Value(take, "D_VOL")
  local main_send = reaper.GetMediaTrackInfo_Value(sound, "B_MAINSEND")
  report.native_video = {raw_json = reaper.ReaMier_GetNativeMediaInfo(video_path)}
  report.native_image = {raw_json = reaper.ReaMier_GetNativeMediaInfo(image_path)}
  report.native_missing = {raw_json = reaper.ReaMier_GetNativeMediaInfo(video_path .. ".missing")}
  check(reaper.CountTracks(0) == count, "Native inspection does not create project tracks")
  check(reaper.GetMediaItemTake_Source(take) == source, "Native inspection leaves the Sound source pointer unchanged")
  check(reaper.GetMediaItemTakeInfo_Value(take, "D_VOL") == gain, "Native inspection preserves Sound gain")
  check(reaper.GetMediaTrackInfo_Value(sound, "B_MAINSEND") == main_send, "Native inspection preserves Sound routing")
  check(reaper.ReaMier_PrepareProject(0), "Sound-only project remains usable regardless of CLI availability")
  local mark_video = reaper.NamedCommandLookup("_REAMIER_MARK_VIDEO_TRACKS")
  local mark_sound = reaper.NamedCommandLookup("_REAMIER_MARK_SOUND_TRACKS")
  check(mark_video ~= 0 and mark_sound ~= 0, "Video/Sound mode actions remain registered")
  reaper.Main_OnCommand(mark_video, 0)
  local prepared = reaper.ReaMier_PrepareProject(0)
  report.video_prepare_error = reaper.ReaMier_GetLastError(0)
  check(prepared == expect_tools, "Video preparation follows the validated CLI availability")
  if not expect_tools then
    check(report.video_prepare_error ~= "", "Unavailable CLI produces a concrete preparation error")
  end
  reaper.Main_OnCommand(mark_sound, 0)
  check(reaper.ReaMier_PrepareProject(0), "Returning to Sound works without a CLI fallback")
  local restored = reaper.GetMediaItemTake_Source(take)
  local restored_name = reaper.GetMediaSourceFileName(restored, "")
  check(restored_name == video_path, "Returning to Sound restores the original native filename")
  check(reaper.GetMediaItemTakeInfo_Value(take, "D_VOL") == gain, "Returning to Sound preserves the original gain")
  check(reaper.GetMediaTrackInfo_Value(sound, "B_MAINSEND") == main_send, "Returning to Sound restores native routing")
  report.passed = true
end
local ok, error = xpcall(test, debug.traceback)
if not ok then report.error = error end
local output = assert(io.open(report_path .. ".tmp", "wb"))
output:write(json(report), "\n"); output:close(); assert(os.rename(report_path .. ".tmp", report_path))
reaper.Main_SaveProjectEx(0, project_path, 8)
reaper.Main_OnCommand(40004, 0)
