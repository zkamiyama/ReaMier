-- SPDX-License-Identifier: Unlicense
-- Independent native PCM output measures the Take envelope's time domain.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local audio_path = assert(os.getenv("REAMIER_TEST_AUDIO"))
local output_dir = assert(project_path:match("^(.*)[/\\][^/\\]+$"))
local copy_mode = os.getenv("REAMIER_TEST_TAKE_FX_COPY") or "default"
local reopen_split = os.getenv("REAMIER_TEST_REOPEN_SPLIT") == "1"
local block_probe = os.getenv("REAMIER_TEST_BLOCK_PROBE") == "1"
local original_relative_edges = nil
local report = {run_id = run_id, passed = false, cases = {},
  reaper_version = reaper.GetAppVersion(), take_fx_copy_preference = copy_mode,
  ui_interaction_verified = false, sample_rate = 48000, reopen_after_split = reopen_split,
  probe_mode = block_probe and "block" or "sample_accurate"}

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

local function create_probe()
  local path = reaper.GetResourcePath() .. "/Effects/ReaMier/take_envelope_probe.jsfx"
  local file = assert(io.open(path, "wb"))
  if block_probe then
    file:write([[desc:ReaMier Test Take Envelope Probe
slider1:0.5<0,1,0.000001>Amplitude
in_pin:left
in_pin:right
out_pin:left
out_pin:right
@init
ext_nodenorm=1;
ext_tail_size=-2;
@sample
spl0=slider1;
spl1=slider1;
]])
  else
  file:write([[
desc:ReaMier Test Take Envelope Probe
slider1:0.5<0,1,0.000001>Amplitude
in_pin:left
in_pin:right
out_pin:left
out_pin:right
@init
ext_nodenorm=1;
ext_tail_size=-2;
@block
sample_position=0;
amplitude=slider1;
next_position=slider_next_chg(1,next_amplitude);
increment=next_position>0 ? (next_amplitude-amplitude)/next_position : 0;
@sample
spl0=amplitude;
spl1=amplitude;
sample_position+=1;
next_position>0 && sample_position>=next_position ? (
  amplitude=next_amplitude;
  next_position=slider_next_chg(1,next_amplitude);
  increment=next_position>sample_position ? (next_amplitude-amplitude)/(next_position-sample_position) : 0;
) : amplitude+=increment;
]])
  end
  file:close()
  report.probe_path = path
  report.probe_reference = "https://www.reaper.fm/sdk/js/vars.php#slider_next_chg"
end

local function clear_fades(item)
  for _, key in ipairs({"D_FADEINLEN", "D_FADEOUTLEN", "D_FADEINLEN_AUTO", "D_FADEOUTLEN_AUTO"}) do
    reaper.SetMediaItemInfo_Value(item, key, 0)
  end
  reaper.SetMediaItemInfo_Value(item, "D_VOL", 1)
  reaper.SetMediaItemInfo_Value(item, "B_LOOPSRC", 0)
end
local function points(envelope)
  local result = {}
  if envelope then
    for i = 0, reaper.CountEnvelopePoints(envelope) - 1 do
      local ok, time, value, shape, tension = reaper.GetEnvelopePoint(envelope, i)
      assert(ok, "Cannot read envelope point")
      result[#result + 1] = {time = time, value = value, shape = shape, tension = tension}
    end
  end
  return result
end
local function take_info(item)
  local take = assert(reaper.GetActiveTake(item))
  local _, take_guid = reaper.GetSetMediaItemTakeInfo_String(take, "GUID", "", false)
  local _, item_guid = reaper.GetSetMediaItemInfo_String(item, "GUID", "", false)
  local count = reaper.TakeFX_GetCount(take)
  local envelope = count > 0 and reaper.TakeFX_GetEnvelope(take, 0, 0, false) or nil
  return {item_guid = item_guid, take_guid = take_guid, fx_count = count,
    fx_guid = count > 0 and reaper.TakeFX_GetFXGUID(take, 0) or "",
    item_start = reaper.GetMediaItemInfo_Value(item, "D_POSITION"),
    rate = reaper.GetMediaItemTakeInfo_Value(take, "D_PLAYRATE"),
    source_offset = reaper.GetMediaItemTakeInfo_Value(take, "D_STARTOFFS"),
    envelope_points = points(envelope)}, take, envelope
end

local function configure_render(name, sink)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", string.pack("<I4", sink), true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT2", "", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", output_dir, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  for key, value in pairs({RENDER_SETTINGS = 0, RENDER_BOUNDSFLAG = 0,
      RENDER_STARTPOS = 2, RENDER_ENDPOS = 3, RENDER_CHANNELS = 2, RENDER_SRATE = 48000,
      RENDER_TAILFLAG = 0, RENDER_ADDTOPROJ = 0, RENDER_NORMALIZE = 0, RENDER_DITHER = 0}) do
    reaper.GetSetProjectInfo(0, key, value, true)
  end
end
local function evaluate_case(name, phase, rate, offset, items, sink)
  local entry = {name = name .. "_" .. phase, phase = phase, rate = rate, original_source_offset = offset,
    render_start = 2, render_end = 3, probes = {}, takes = {}}
  for _, item in ipairs(items) do
    local info = take_info(item)
    entry.takes[#entry.takes + 1] = info
  end
  for _, project_time in ipairs({2.13, 2.27, 2.41, 2.63, 2.77, 2.91}) do
    local item = phase == "after" and project_time >= 2.5 and items[2] or items[1]
    local info, _, envelope = take_info(item)
    local local_time = project_time - info.item_start
    local probe = {project_time = project_time, item_start = info.item_start,
      rate = info.rate, source_offset = info.source_offset, fx_present = envelope ~= nil,
      arguments = {project = project_time, take_local = local_time,
        scaled_local = local_time * info.rate,
        scaled_local_plus_source_offset = local_time * info.rate + info.source_offset,
        take_local_plus_source_offset = local_time + info.source_offset}, predictions = {}}
    if envelope then
      local mode = reaper.GetEnvelopeScalingMode(envelope)
      for key, argument in pairs(probe.arguments) do
        local samples, value = reaper.Envelope_Evaluate(envelope, argument, 48000, 1)
        assert(samples and samples > 0 and value, "Envelope_Evaluate failed: " .. key)
        probe.predictions[key] = reaper.ScaleFromEnvelopeMode(mode, value)
      end
    end
    entry.probes[#entry.probes + 1] = probe
  end
  configure_render(entry.name, sink)
  local _, targets = reaper.GetSetProjectInfo_String(0, "RENDER_TARGETS", "", false)
  entry.targets = targets
  entry.project = output_dir .. "/" .. entry.name .. ".rpp"
  report.cases[#report.cases + 1] = entry
  reaper.Main_SaveProjectEx(0, entry.project, 8)
  write_report()
  reaper.Main_OnCommand(41824, 0)
end

local function one_case(rate, offset, sink)
  reaper.Main_OnCommand(40023, 0)
  reaper.InsertTrackAtIndex(0, false)
  local track = reaper.GetTrack(0, 0)
  reaper.GetSetMediaTrackInfo_String(track, "P_NAME", "Native Take time probe", true)
  reaper.SetMediaTrackInfo_Value(track, "D_VOL", 1)
  reaper.SetMediaTrackInfo_Value(track, "D_PAN", 0)
  local item = reaper.AddMediaItemToTrack(track)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 2)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 1)
  clear_fades(item)
  local take = reaper.AddTakeToMediaItem(item)
  assert(reaper.SetMediaItemTake_Source(take, assert(reaper.PCM_Source_CreateFromFile(audio_path))))
  reaper.SetMediaItemTakeInfo_Value(take, "D_PLAYRATE", rate)
  reaper.SetMediaItemTakeInfo_Value(take, "D_STARTOFFS", offset)
  reaper.SetMediaItemTakeInfo_Value(take, "D_VOL", 1)
  reaper.SetMediaItemTakeInfo_Value(take, "B_PPITCH", 0)
  local fx = reaper.TakeFX_AddByName(take, "JS: ReaMier/take_envelope_probe.jsfx", -1)
  assert(fx >= 0, "Native amplitude probe JSFX could not load")
  local envelope = assert(reaper.TakeFX_GetEnvelope(take, fx, 0, true))
  reaper.DeleteEnvelopePointRange(envelope, -100000, 100000)
  assert(reaper.InsertEnvelopePoint(envelope, 0, 0, 0, 0, false, true))
  assert(reaper.InsertEnvelopePoint(envelope, 1, 1, 0, 0, false, true))
  reaper.Envelope_SortPoints(envelope)
  reaper.GetSetEnvelopeInfo_String(envelope, "ACTIVE", "1", true)
  local name = ("rate_" .. tostring(rate) .. "_offset_" .. tostring(offset)):gsub("%.", "_")
  evaluate_case(name, "before", rate, offset, {item}, sink)
  local right = assert(reaper.SplitMediaItem(item, 2.5), "Native SplitMediaItem failed")
  clear_fades(item); clear_fades(right)
  reaper.UpdateItemInProject(item)
  reaper.UpdateItemInProject(right)
  reaper.UpdateArrange()
  reaper.UpdateTimeline()
  for _ = 1, 3 do coroutine.yield() end
  if reopen_split then
    local reload_path = output_dir .. "/" .. name .. "_split_reload.rpp"
    reaper.Main_SaveProjectEx(0, reload_path, 8)
    reaper.Main_openProject(reload_path)
    track = reaper.GetTrack(0, 0)
    item = reaper.GetTrackMediaItem(track, 0)
    right = reaper.GetTrackMediaItem(track, 1)
    assert(item and right, "Split items did not survive reload")
  end
  local copied = reaper.TakeFX_GetCount(reaper.GetActiveTake(right)) > 0
  if copy_mode == "off" then assert(not copied, "The requested split-copy-off preference did not take effect")
  else assert(copied, "Default/enabled native split did not retain Take FX") end
  evaluate_case(name, "after", rate, offset, {item, right}, sink)
end

local function test()
  create_probe()
  if reaper.APIExists("get_config_var_string") then
    local found, value = reaper.get_config_var_string("relativeedges")
    report.relativeedges_before = found and value or "unavailable"
    if copy_mode ~= "default" then
      assert(found and tonumber(value), "Native split-copy preference cannot be read")
      original_relative_edges = value
      local updated = copy_mode == "off" and (tonumber(value) | 8) or (tonumber(value) & ~8)
      assert(reaper.set_config_var_string("relativeedges", tostring(updated), 0) == 1,
             "Native split-copy preference cannot be set in memory")
      report.relativeedges_during = updated
    end
  else
    assert(copy_mode == "default", "This REAPER lacks the config-string API needed for a preference test")
  end
  report.render_action = reaper.kbd_getTextFromCmd(41824, 0)
  local sink = nil
  for index = 0, 128 do
    local format, description = reaper.PCM_Sink_Enum(index)
    if not format or format == 0 then break end
    if description:lower():find("wav", 1, true) then
      sink = format
      report.sink = {id = format, description = description, fourcc_hex = string.format("%08x", format)}
      break
    end
  end
  assert(sink, "Native WAV sink is unavailable")
  for _, rate in ipairs({1, 2, .5}) do
    for _, offset in ipairs({0, .5}) do one_case(rate, offset, sink) end
  end
  report.passed = true
end
local function finish()
  if original_relative_edges then
    report.preference_restored = reaper.set_config_var_string("relativeedges", original_relative_edges, 0) == 1
    if not report.preference_restored then report.passed = false; report.error = "Cannot restore split-copy preference" end
  end
  write_report()
  reaper.Main_SaveProjectEx(0, project_path, 8)
  reaper.Main_OnCommand(40004, 0)
end
local task = coroutine.create(test)
local function step()
  local ok, error_message = coroutine.resume(task)
  if not ok then
    report.error = debug.traceback(task, tostring(error_message)); finish()
  elseif coroutine.status(task) == "dead" then finish()
  else reaper.defer(step) end
end
step()
