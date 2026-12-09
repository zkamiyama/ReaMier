-- SPDX-License-Identifier: Unlicense
-- Compare the native source timeline with the same item after moving to Video.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local output_dir = project_path:match("^(.*)[/\\][^/\\]+$")
local source_path = assert(os.getenv("REAMIER_TIME_ORIGIN_FIXTURE"))
local duration = assert(tonumber(os.getenv("REAMIER_TIME_ORIGIN_DURATION") or "1.5"))
local report = {run_id = run_id, passed = false, cases = {},
                render_duration = duration,
                reaper_version = reaper.GetAppVersion(), ui_interaction_verified = false}
local function quote(value)
  return '"' .. value:gsub('[%z\1-\31\\"]', function(char)
    if char == '"' then return '\\"' end
    if char == '\\' then return '\\\\' end
    return string.format('\\u%04x', string.byte(char))
  end) .. '"'
end
local function json(value)
  if type(value) == 'string' then return quote(value) end
  if type(value) == 'number' or type(value) == 'boolean' then return tostring(value) end
  if type(value) ~= 'table' then return 'null' end
  local array, count = true, 0
  for key in pairs(value) do count = count + 1; if type(key) ~= 'number' then array = false end end
  local parts = {}
  if array then
    for i = 1, count do parts[#parts + 1] = json(value[i]) end
    return '[' .. table.concat(parts, ',') .. ']'
  end
  local keys = {}; for key in pairs(value) do keys[#keys + 1] = key end; table.sort(keys)
  for _, key in ipairs(keys) do parts[#parts + 1] = quote(key) .. ':' .. json(value[key]) end
  return '{' .. table.concat(parts, ',') .. '}'
end
local function write_report()
  local file = assert(io.open(report_path .. ".tmp", "wb"))
  file:write(json(report), "\n"); file:close(); assert(os.rename(report_path .. ".tmp", report_path))
end
local function render(name)
  assert(reaper.ReaMier_PrepareProject(0), reaper.ReaMier_GetLastError(0))
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "PMFF", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT2", "", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", output_dir, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  for key, value in pairs({RENDER_SETTINGS = 0, RENDER_BOUNDSFLAG = 0,
      RENDER_STARTPOS = 0, RENDER_ENDPOS = duration, RENDER_CHANNELS = 2, RENDER_SRATE = 48000,
      RENDER_TAILFLAG = 0, RENDER_ADDTOPROJ = 0, RENDER_NORMALIZE = 0, RENDER_DITHER = 16}) do
    reaper.GetSetProjectInfo(0, key, value, true)
  end
  local _, targets = reaper.GetSetProjectInfo_String(0, "RENDER_TARGETS", "", false)
  local entry = {name = name, targets = targets}
  report.cases[#report.cases + 1] = entry
  reaper.Main_SaveProjectEx(0, output_dir .. "/" .. name .. ".rpp", 8)
  write_report()
  reaper.Main_OnCommand(41824, 0)
  entry.error = reaper.ReaMier_GetLastError(0)
  assert(entry.error == "", entry.error)
end
local function test()
  assert(reaper.APIExists("ReaMier_PrepareProject"), "ReaMier extension is missing")
  report.extension_version = reaper.ReaMier_GetVersion()
  reaper.Main_OnCommand(40023, 0)
  assert(reaper.ReaMier_SetVideoSize(0, 16, 16))
  report.project_fps = reaper.TimeMap_curFrameRate(0)
  assert(math.abs(report.project_fps - 30) < 1e-8, "This fixture requires a 30 fps project")
  reaper.InsertTrackAtIndex(0, false)
  local sound = reaper.GetTrack(0, 0)
  reaper.GetSetMediaTrackInfo_String(sound, "P_NAME", "Native Sound original", true)
  local item = reaper.AddMediaItemToTrack(sound)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", duration)
  reaper.SetMediaItemInfo_Value(item, "B_LOOPSRC", 0)
  reaper.SetMediaItemInfo_Value(item, "D_FADEINLEN", 0)
  reaper.SetMediaItemInfo_Value(item, "D_FADEOUTLEN", 0)
  local take = reaper.AddTakeToMediaItem(item)
  local source = assert(reaper.PCM_Source_CreateFromFile(source_path))
  reaper.SetMediaItemTake_Source(take, source)
  report.native_source_length = reaper.GetMediaSourceLength(source)
  report.take_offset = reaper.GetMediaItemTakeInfo_Value(take, "D_STARTOFFS")
  report.take_rate = reaper.GetMediaItemTakeInfo_Value(take, "D_PLAYRATE")
  render("native_sound")
  render("native_control")

  reaper.InsertTrackAtIndex(1, false)
  local video = reaper.GetTrack(0, 1)
  reaper.GetSetMediaTrackInfo_String(video, "P_NAME", "Same item moved to Video", true)
  reaper.GetSetMediaTrackInfo_String(video, "P_EXT:ReaMier.kind", "video", true)
  assert(reaper.MoveMediaItemToTrack(item, video))
  render("reamier_video")
  report.passed = true
end
local ok, err = xpcall(test, debug.traceback)
if not ok then report.error = err end
write_report()
reaper.Main_SaveProjectEx(0, project_path, 8)
reaper.Main_OnCommand(40004, 0)
