-- SPDX-License-Identifier: Unlicense
-- Native REAPER offline output, not just the extension's standalone frame API.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local output_dir = project_path:match("^(.*)[/\\][^/\\]+$")
local fixture_dir = assert(os.getenv("REAMIER_VIDEO_FIXTURES"))
local report = {run_id = run_id, passed = false, cases = {}, sinks = {},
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
  local temporary = report_path .. ".tmp"
  local file = assert(io.open(temporary, "wb"))
  file:write(json(report), "\n"); file:close(); assert(os.rename(temporary, report_path))
end
local function track(name, path, video, opacity)
  local index = reaper.CountTracks(0)
  reaper.InsertTrackAtIndex(index, false)
  local track = reaper.GetTrack(0, index)
  reaper.GetSetMediaTrackInfo_String(track, "P_NAME", name, true)
  if video then reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaMier.kind", "video", true) end
  local item = reaper.AddMediaItemToTrack(track)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 2)
  local take = reaper.AddTakeToMediaItem(item)
  local source = assert(reaper.PCM_Source_CreateFromFile(path), "Cannot open fixture: " .. path)
  reaper.SetMediaItemTake_Source(take, source)
  if opacity then
    local fx = reaper.TakeFX_AddByName(take, "JS: ReaMier Opacity", -1)
    assert(fx >= 0, "Opacity JSFX missing")
    assert(reaper.TakeFX_SetParam(take, fx, 0, opacity), "Cannot set opacity")
    assert(math.abs(reaper.TakeFX_GetParam(take, fx, 0) - opacity) < 1e-8, "Opacity is stale")
  end
  return track, take
end
local function settings(name, sink)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", string.pack("<I4", sink), true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT2", "", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", output_dir, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  for key, value in pairs({RENDER_SETTINGS = 0, RENDER_BOUNDSFLAG = 0,
      RENDER_STARTPOS = 0, RENDER_ENDPOS = 1, RENDER_CHANNELS = 2, RENDER_SRATE = 48000,
      RENDER_TAILFLAG = 0, RENDER_ADDTOPROJ = 0, RENDER_NORMALIZE = 0, RENDER_DITHER = 16}) do
    reaper.GetSetProjectInfo(0, key, value, true)
  end
end
local function native_stack()
  local green = track("Sound green", fixture_dir .. "/green.png", false)
  local processor = reaper.TrackFX_AddByName(green, "Video processor", false, -1)
  assert(processor >= 0, "Native Video Processor is unavailable")
  assert(reaper.TrackFX_SetPreset(green, processor, "Basic helpers: Track opacity/zoom/pan"),
         "Native track opacity preset is unavailable")
  local opacity, force_width, force_height = nil, nil, nil
  for index = 0, reaper.TrackFX_GetNumParams(green, processor) - 1 do
    local _, name = reaper.TrackFX_GetParamName(green, processor, index, "")
    if name:lower() == "opacity" then opacity = index end
    if name:lower() == "force width" then force_width = index end
    if name:lower() == "force height" then force_height = index end
  end
  assert(opacity, "Native opacity parameter was not found")
  assert(force_width and force_height, "Native canvas parameters were not found")
  reaper.TrackFX_SetParam(green, processor, opacity, .5)
  -- The project canvas below supplies the dimensions. Keep this native effect's
  -- own override disabled so the test exercises the native project settings.
  reaper.TrackFX_SetParam(green, processor, force_width, 0)
  reaper.TrackFX_SetParam(green, processor, force_height, 0)
  track("Sound red below green", fixture_dir .. "/red.png", false)
end
local function one_case(spec, sink)
  if not spec.reuse_native then reaper.Main_OnCommand(40023, 0) end
  local width, height = spec.width or 16, spec.height or 16
  assert(reaper.ReaMier_SetVideoSize(0, width, height), "Cannot set the native project canvas")
  reaper.SetProjExtState(0, "ReaMier", "native_background", spec.background == false and "0" or "1")
  if spec.video ~= false then track("Video blue", fixture_dir .. "/blue.mkv", true, spec.opacity) end
  if spec.sound then track("Sound red", fixture_dir .. "/red.png", false) end
  if spec.native_stack then native_stack() end
  assert(reaper.ReaMier_PrepareProject(0), "Prepare failed: " .. reaper.ReaMier_GetLastError(0))
  local master = reaper.GetMasterTrack(0)
  local bridge = reaper.TrackFX_AddByName(master, "CLAP: ReaMier Video Bridge", false, 0)
  assert((bridge >= 0) == (spec.video ~= false), "Unexpected Master Video Bridge presence")
  settings(spec.name, sink)
  local _, targets = reaper.GetSetProjectInfo_String(0, "RENDER_TARGETS", "", false)
  local _, format = reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "", false)
  local entry = {name = spec.name, expected_rgb = spec.rgb, targets = targets,
                 native_canvas = {width, height},
                 render_format = format, standalone = output_dir .. "/" .. spec.name .. ".rgba"}
  report.cases[#report.cases + 1] = entry
  assert(reaper.ReaMier_RenderFrame(0, .5, entry.standalone), "Standalone frame failed: " .. reaper.ReaMier_GetLastError(0))
  local saved_project = output_dir .. "/" .. spec.name .. ".rpp"
  reaper.Main_SaveProjectEx(0, saved_project, 8)
  local project_file = assert(io.open(saved_project, "rb"))
  local project_text = project_file:read("*a"); project_file:close()
  local saved_width, saved_height = project_text:match("\n%s*VIDEO_CONFIG%s+(%d+)%s+(%d+)")
  assert(tonumber(saved_width) == width and tonumber(saved_height) == height,
         "Native VIDEO_CONFIG canvas was not persisted in RPP")
  entry.native_canvas_persisted = true
  write_report() -- Preserve evidence even if native render aborts or blocks.
  reaper.Main_OnCommand(41824, 0)
  entry.error = reaper.ReaMier_GetLastError(0)
  assert(entry.error == "", "Video Bridge error: " .. entry.error)
  reaper.Main_SaveProjectEx(0, output_dir .. "/" .. spec.name .. ".rpp", 8)
end
local function test()
  assert(reaper.APIExists("ReaMier_PrepareProject"), "ReaMier extension is not loaded")
  assert(reaper.APIExists("ReaMier_SetVideoSize"), "Native project canvas API is not available")
  report.extension_version = reaper.ReaMier_GetVersion()
  report.new_project_action = reaper.kbd_getTextFromCmd(40023, 0)
  report.render_action = reaper.kbd_getTextFromCmd(41824, 0)
  assert(report.render_action:lower():find("render", 1, true), "Unexpected render action")
  local selected_sink = nil
  report.sink = os.getenv("REAMIER_NATIVE_SINK") or "gif"
  for index = 0, 128 do
    local sink, desc = reaper.PCM_Sink_Enum(index)
    if not sink or sink == 0 then break end
    report.sinks[#report.sinks + 1] = {id = sink, description = desc,
                                      fourcc_hex = string.format("%08x", sink)}
    if desc:lower():find(report.sink, 1, true) then selected_sink = sink end
  end
  assert(selected_sink, "Requested native video sink is unavailable; sink list retained in report")
  for _, spec in ipairs({
    {name = "video_only", opacity = 1, rgb = {0, 0, 255}},
    {name = "native_background", sound = true, opacity = 0, rgb = {255, 0, 0}},
    {name = "half_overlay", sound = true, opacity = .5, rgb = {127, 0, 128}},
    {name = "background_off", sound = true, opacity = .5, background = false, rgb = {0, 0, 128}},
    {name = "native_stack_baseline", video = false, native_stack = true, width = 1280, height = 720, rgb = {127, 127, 0}},
    {name = "native_stack_control", reuse_native = true, video = false, width = 1280, height = 720, rgb = {127, 127, 0}},
    {name = "native_stack_transparent", reuse_native = true, opacity = 0, width = 1280, height = 720, rgb = {127, 127, 0}},
    {name = "native_stack_half_overlay", reuse_native = true, opacity = .5, width = 1280, height = 720, rgb = {63, 63, 128}},
    {name = "small_native_background", sound = true, opacity = .5, width = 1280, height = 720, rgb = {127, 0, 128}}
  }) do one_case(spec, selected_sink) end
  report.passed = true
end
local ok, err = xpcall(test, debug.traceback)
if not ok then report.error = err end
write_report()
reaper.Main_SaveProjectEx(0, project_path, 8)
reaper.Main_OnCommand(40004, 0)
