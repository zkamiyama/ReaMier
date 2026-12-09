-- SPDX-License-Identifier: Unlicense
-- Real-host tests. They do not certify GUI embedding, video callback scheduling,
-- native compositing, or render correctness. See mock bridge tests separately.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local report = {run_id = run_id, passed = false, checks = {}, observations = {},
                reaper_version = reaper.GetAppVersion(), ui_interaction_verified = false}

local function check(condition, name)
  if not condition then error(name, 2) end
  report.checks[#report.checks + 1] = name
end
local function near(a, b) return math.abs(a - b) < 1e-7 end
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
  for key in pairs(value) do
    count = count + 1
    if type(key) ~= 'number' then array = false end
  end
  local parts = {}
  if array then
    for i = 1, count do parts[#parts + 1] = json(value[i]) end
    return '[' .. table.concat(parts, ',') .. ']'
  end
  local keys = {}; for key in pairs(value) do keys[#keys + 1] = key end; table.sort(keys)
  for _, key in ipairs(keys) do parts[#parts + 1] = quote(key) .. ':' .. json(value[key]) end
  return '{' .. table.concat(parts, ',') .. '}'
end
local function track_fx_by_guid(track, guid)
  for i = 0, reaper.TrackFX_GetCount(track) - 1 do
    if reaper.TrackFX_GetFXGUID(track, i) == guid then return i end
  end
  return -1
end
local function take_fx_by_guid(take, guid)
  for i = 0, reaper.TakeFX_GetCount(take) - 1 do
    if reaper.TakeFX_GetFXGUID(take, i) == guid then return i end
  end
  return -1
end
local function track_add(track, name)
  local fx = reaper.TrackFX_AddByName(track, "JS: " .. name, false, -1)
  check(fx >= 0, "Track FX loads: " .. name)
  return fx
end
local function take_add(take, name)
  local fx = reaper.TakeFX_AddByName(take, "JS: " .. name, -1)
  check(fx >= 0, "Take FX loads: " .. name)
  return fx
end
local function fill_envelope(envelope)
  check(envelope ~= nil, "Parameter envelope can be created")
  reaper.DeleteEnvelopePointRange(envelope, -1000000, 1000000)
  reaper.InsertEnvelopePoint(envelope, 0, .2, 0, 0, false, true)
  reaper.InsertEnvelopePoint(envelope, 1, .8, 0, 0, false, true)
  reaper.Envelope_SortPoints(envelope)
end
local function inspect_envelope(envelope)
  local points = {}
  if envelope then
    for i = 0, reaper.CountEnvelopePoints(envelope) - 1 do
      local ok, time, value, shape = reaper.GetEnvelopePoint(envelope, i)
      if ok then points[#points + 1] = {time = time, value = value, shape = shape} end
    end
  end
  return points
end
local function envelope_preserved(envelope, name)
  local points = inspect_envelope(envelope)
  check(#points == 2 and near(points[1].time, 0) and near(points[1].value, .2)
      and near(points[2].time, 1) and near(points[2].value, .8), name)
end
local function inspect_take(take)
  local _, guid = reaper.GetSetMediaItemTakeInfo_String(take, "GUID", "", false)
  local info = {take_guid = guid, effects = {}}
  for i = 0, reaper.TakeFX_GetCount(take) - 1 do
    local _, name = reaper.TakeFX_GetFXName(take, i, "")
    local _, ident = reaper.TakeFX_GetNamedConfigParm(take, i, "fx_ident")
    info.effects[#info.effects + 1] = {guid = reaper.TakeFX_GetFXGUID(take, i), name = name,
      ident = ident, first_value = reaper.TakeFX_GetParam(take, i, 0),
      envelope = inspect_envelope(reaper.TakeFX_GetEnvelope(take, i, 0, false))}
  end
  return info
end

local function test()
  reaper.Audio_Quit()
  local audio_open, audio_mode = reaper.GetAudioDeviceInfo("MODE", "")
  report.observations.audio_device_open = audio_open
  report.observations.audio_device_mode = audio_mode
  check(not audio_open, "Audio device is closed for idle parameter persistence tests")
  if os.getenv("REAMIER_TEST_REQUIRE_EXTENSION") == "1" then
    check(reaper.APIExists("ReaMier_GetVersion"), "ReaMier extension exposes version API")
    report.observations.extension_version = reaper.ReaMier_GetVersion()
    check(reaper.NamedCommandLookup("_REAMIER_CREATE_VIDEO_TRACK") > 0,
          "ReaMier Create Video Track action is registered")
  end
  -- The runner owns a separate persistent resource directory and a new project.
  reaper.Main_OnCommand(40001, 0)
  reaper.InsertTrackAtIndex(0, false)
  local track = reaper.GetTrack(0, 0)
  reaper.GetSetMediaTrackInfo_String(track, "P_NAME", "Parameter identity test", true)
  local gate = reaper.TrackFX_AddByName(track, "CLAP: ReaMier Native Audio Gate", false, -1)
  check(gate >= 0, "CLAP is discovered in resource UserPlugins/FX without CLAP_PATH")
  local _, gate_ident = reaper.TrackFX_GetNamedConfigParm(track, gate, "fx_ident")
  check(gate_ident == "org.reamier.audio-gate.v1", "Audio gate has the expected immutable descriptor")
  local _, gate_inputs, gate_outputs = reaper.TrackFX_GetIOSize(track, gate)
  check(gate_inputs == 64 and gate_outputs == 64, "Host sees all 64 audio gate input/output pins")
  reaper.TrackFX_Delete(track, gate)
  local opacity = track_add(track, "ReaMier Opacity")
  local brightness = track_add(track, "ReaMier Brightness")
  local transform = track_add(track, "ReaMier Transform")
  local schemas = {
    {fx = opacity, id = "ReaMier/opacity_v1.jsfx", names = {"Opacity"}, mins = {0}, maxs = {1}},
    {fx = brightness, id = "ReaMier/brightness_v1.jsfx", names = {"Gain"}, mins = {0}, maxs = {4}},
    {fx = transform, id = "ReaMier/transform_v1.jsfx", names = {"Position X (px)", "Position Y (px)",
      "Scale X", "Scale Y", "Rotation (degrees)"}, mins = {-16384, -16384, .01, .01, -3600},
      maxs = {16384, 16384, 16, 16, 3600}}}
  report.observations.schemas = {}
  for _, schema in ipairs(schemas) do
    local ok, ident = reaper.TrackFX_GetNamedConfigParm(track, schema.fx, "fx_ident")
    check(ok and ident:find(schema.id, 1, true) ~= nil, "Descriptor ID is visible: " .. schema.id)
    local visible = {id = ident, native_parameter_count = reaper.TrackFX_GetNumParams(track, schema.fx), params = {}}
    for i, expected_name in ipairs(schema.names) do
      local found, name = reaper.TrackFX_GetParamName(track, schema.fx, i - 1, "")
      local current, minimum, maximum = reaper.TrackFX_GetParam(track, schema.fx, i - 1)
      local identified, param_id = reaper.TrackFX_GetParamIdent(track, schema.fx, i - 1, "")
      check(found and name == expected_name, "Parameter name remains fixed: " .. expected_name)
      check(near(minimum, schema.mins[i]) and near(maximum, schema.maxs[i]), "Parameter range: " .. expected_name)
      check(identified, "Host exposes parameter identifier: " .. expected_name)
      visible.params[#visible.params + 1] = {name = name, id = param_id, value = current,
                                           minimum = minimum, maximum = maximum}
    end
    report.observations.schemas[#report.observations.schemas + 1] = visible
  end
  local opacity_guid = reaper.TrackFX_GetFXGUID(track, opacity)
  local brightness_guid = reaper.TrackFX_GetFXGUID(track, brightness)
  check(opacity_guid ~= brightness_guid, "Separate effect instances have separate FX GUIDs")
  reaper.TrackFX_SetParam(track, brightness, 0, 2.5)
  reaper.TrackFX_SetParam(track, transform, 0, 123.5)
  report.observations.brightness_after_set = reaper.TrackFX_GetParam(track, brightness, 0)
  check(near(report.observations.brightness_after_set, 2.5), "Track slider changes immediately without audio processing")
  fill_envelope(reaper.GetFXEnvelope(track, opacity, 0, true))
  reaper.TrackFX_CopyToTrack(track, opacity, track, 3, true)
  opacity = track_fx_by_guid(track, opacity_guid)
  check(opacity == 2, "Moving a Track FX preserves its GUID at the new index")
  envelope_preserved(reaper.GetFXEnvelope(track, opacity, 0, false), "Track FX move preserves envelope points")
  reaper.Undo_BeginBlock2(0)
  check(reaper.TrackFX_Delete(track, opacity), "Track effect can be deleted")
  reaper.Undo_EndBlock2(0, "ReaMier test delete effect", -1)
  check(track_fx_by_guid(track, opacity_guid) == -1, "Deleted FX GUID is absent")
  check(reaper.Undo_DoUndo2(0) ~= 0, "Undo deletion succeeds")
  track = reaper.GetTrack(0, 0)
  opacity = track_fx_by_guid(track, opacity_guid)
  check(opacity >= 0, "Undo restores original FX identity")
  envelope_preserved(reaper.GetFXEnvelope(track, opacity, 0, false), "Undo restores the original envelope")
  check(reaper.Undo_DoRedo2(0) ~= 0, "Redo deletion succeeds")
  track = reaper.GetTrack(0, 0)
  check(track_fx_by_guid(track, opacity_guid) == -1, "Redo removes the same FX identity")
  check(reaper.Undo_DoUndo2(0) ~= 0, "Undo makes original effect available again")
  track = reaper.GetTrack(0, 0)
  local fresh = track_add(track, "ReaMier Opacity")
  check(reaper.TrackFX_GetFXGUID(track, fresh) ~= opacity_guid, "New effect never reuses deleted effect GUID")
  check(reaper.GetFXEnvelope(track, fresh, 0, false) == nil, "New effect does not inherit the old envelope")

  local item = reaper.AddMediaItemToTrack(track)
  reaper.SetMediaItemInfo_Value(item, "D_POSITION", 10)
  reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 4)
  local take = reaper.AddTakeToMediaItem(item)
  local take_opacity = take_add(take, "ReaMier Opacity")
  local take_brightness = take_add(take, "ReaMier Brightness")
  check(reaper.TakeFX_SetParam(take, take_brightness, 0, 1.75), "Take slider change is accepted by host API")
  report.observations.take_value_before_processing = reaper.TakeFX_GetParam(take, take_brightness, 0)
  report.observations.take_normalized_before_processing = reaper.TakeFX_GetParamNormalized(take, take_brightness, 0)
  report.observations.take_idle_parameter_delivery = near(report.observations.take_value_before_processing, 1.75)
  report.observations.take_has_media_file = false
  check(report.observations.take_idle_parameter_delivery, "Sourceless idle Take slider changes immediately")
  check(near(report.observations.take_normalized_before_processing, .4375), "Idle Take normalized slider value is current")
  -- Save directly after the setter/readback, with no defer, playback or flush.
  reaper.Main_SaveProjectEx(0, project_path, 8)
  reaper.Main_openProject(project_path)
  track = reaper.GetTrack(0, 0)
  item = reaper.GetTrackMediaItem(track, 0)
  take = reaper.GetActiveTake(item)
  check(near(reaper.TakeFX_GetParam(take, take_brightness, 0), 1.75), "Immediate save/reopen preserves an unprocessed Take slider")
  local take_guid = reaper.TakeFX_GetFXGUID(take, take_opacity)
  fill_envelope(reaper.TakeFX_GetEnvelope(take, take_opacity, 0, true))
  reaper.TakeFX_CopyToTake(take, take_opacity, take, 2, true)
  take_opacity = take_fx_by_guid(take, take_guid)
  check(take_opacity == 1, "Moving a Take FX preserves its GUID")
  envelope_preserved(reaper.TakeFX_GetEnvelope(take, take_opacity, 0, false), "Take FX move preserves envelope points")
  report.observations.take_before_split = inspect_take(take)
  local right = reaper.SplitMediaItem(item, 12)
  check(right ~= nil, "Native split returns the right item")
  local right_take = reaper.GetActiveTake(right)
  check(reaper.TakeFX_GetCount(right_take) == 2, "Native split retains both Take FX")
  report.observations.take_left_after_split = inspect_take(reaper.GetActiveTake(item))
  report.observations.take_right_after_split = inspect_take(right_take)
  -- Record host preference-dependent GUID/envelope behavior rather than assuming
  -- splitting is the same as creating a wholly new effect instance.
  reaper.SelectAllMediaItems(0, false)
  reaper.SetMediaItemSelected(right, true)
  local before_items = reaper.CountTrackMediaItems(track)
  reaper.Main_OnCommand(41295, 0) -- Item: Duplicate items.
  check(reaper.CountTrackMediaItems(track) == before_items + 1, "Native duplicate creates one item")
  local duplicate = reaper.GetSelectedMediaItem(0, 0)
  check(duplicate ~= nil and duplicate ~= right, "Native duplicate selects a distinct item")
  report.observations.take_duplicate = inspect_take(reaper.GetActiveTake(duplicate))

  local expected_track_guid = reaper.GetTrackGUID(track)
  reaper.Main_SaveProjectEx(0, project_path, 8)
  local file = io.open(project_path, "rb")
  check(file ~= nil, "Project is written to the unique test path")
  file:close()
  reaper.Main_openProject(project_path)
  track = reaper.GetTrack(0, 0)
  check(reaper.GetTrackGUID(track) == expected_track_guid, "Save/reopen preserves track identity")
  opacity = track_fx_by_guid(track, opacity_guid)
  brightness = track_fx_by_guid(track, brightness_guid)
  check(opacity >= 0 and brightness >= 0, "Save/reopen preserves FX GUIDs")
  check(near(reaper.TrackFX_GetParam(track, brightness, 0), 2.5), "Native JSFX state restores the plain brightness value")
  envelope_preserved(reaper.GetFXEnvelope(track, opacity, 0, false), "Save/reopen restores original automation binding")
  report.passed = true
end

local function finish()
  local temporary = report_path .. ".tmp"
  local file = assert(io.open(temporary, "wb"))
  file:write(json(report), "\n"); file:close()
  assert(os.rename(temporary, report_path))
  -- Save the scratch project so exit cannot block on an unsaved-project prompt.
  reaper.Main_SaveProjectEx(0, project_path, 8)
  reaper.Main_OnCommand(40004, 0)
end
local task = coroutine.create(test)
local function step()
  local ok, err = coroutine.resume(task)
  if not ok then
    report.error = debug.traceback(task, tostring(err))
    finish()
  elseif coroutine.status(task) == 'dead' then finish()
  else reaper.defer(step) end
end
step()
