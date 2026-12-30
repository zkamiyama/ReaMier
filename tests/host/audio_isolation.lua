-- Actual Master PCM renders: Video routing must not alter the Sound mix.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local output_dir = project_path:match("^(.*)[/\\][^/\\]+$")
local media_path = assert(os.getenv("REAMIER_AV_FIXTURE"))
local report = {run_id = run_id, passed = false, cases = {}, checks = {},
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
  -- The runner reads only after REAPER exits. Windows rename cannot
  -- replace a previous progress report in the same run directory.
  local file = assert(io.open(report_path, "wb"))
  assert(file:write(json(report), "\n"))
  assert(file:close())
end
local function check(value, name)
  assert(value, name)
  report.checks[#report.checks + 1] = name
end
local function new_track(name, media, video)
  local index = reaper.CountTracks(0)
  reaper.InsertTrackAtIndex(index, false)
  local track = reaper.GetTrack(0, index)
  reaper.GetSetMediaTrackInfo_String(track, "P_NAME", name, true)
  if video then reaper.GetSetMediaTrackInfo_String(track, "P_EXT:ReaMier.kind", "video", true) end
  if media then
    local item = reaper.AddMediaItemToTrack(track)
    reaper.SetMediaItemInfo_Value(item, "D_POSITION", 0)
    reaper.SetMediaItemInfo_Value(item, "D_LENGTH", 2)
    local take = reaper.AddTakeToMediaItem(item)
    reaper.SetMediaItemTake_Source(take, assert(reaper.PCM_Source_CreateFromFile(media)))
  end
  return track
end
local function prepare()
  check(reaper.ReaMier_PrepareProject(0), "Prepare succeeds: " .. reaper.ReaMier_GetLastError(0))
end
local function gate_index(track)
  for index = 0, reaper.TrackFX_GetCount(track) - 1 do
    local _, ident = reaper.TrackFX_GetNamedConfigParm(track, index, "fx_ident")
    if ident == "org.reamier.audio-gate.v1" then return index end
  end
  error("Native Audio Gate is missing")
end
local function check_isolation(track, with_send)
  check(reaper.GetMediaTrackInfo_Value(track, "B_MAINSEND") == 0, "Video main send is disabled")
  check(reaper.GetMediaTrackInfo_Value(track, "I_RECMON") == 0, "Video input monitoring is disabled")
  check(reaper.GetMediaTrackInfo_Value(track, "I_RECARM") == 0, "Video recording is disarmed")
  check(reaper.GetMediaTrackInfo_Value(track, "I_FXEN") == 1, "Video FX chain is enabled")
  local gate = gate_index(track)
  check(gate == reaper.TrackFX_GetCount(track) - 1, "Audio Gate is last in the native FX chain")
  check(reaper.TrackFX_GetEnabled(track, gate), "Audio Gate is enabled")
  check(not reaper.TrackFX_GetOffline(track, gate), "Audio Gate is online")
  local _, inputs, outputs = reaper.TrackFX_GetIOSize(track, gate)
  check(inputs == 64 and outputs == 64, "Audio Gate exposes all 64 input/output pins")
  for pin = 0, 63 do
    local expected_low = pin < 32 and (1 << pin) or 0
    local expected_high = pin >= 32 and (1 << (pin - 32)) or 0
    for direction = 0, 1 do
      local low, high = reaper.TrackFX_GetPinMappings(track, gate, direction, pin)
      assert((low & 0xffffffff) == expected_low and (high & 0xffffffff) == expected_high,
             "Audio Gate pin mapping is not an identity map")
    end
  end
  check(true, "All 128 Audio Gate pin mappings are an identity map")
  if with_send then
    check(reaper.GetTrackSendInfo_Value(track, 0, 0, "I_SENDMODE") == 1, "Outgoing test send is pre-FX")
    check(reaper.GetTrackSendInfo_Value(track, 0, 0, "I_SRCCHAN") == -1, "Video pre-FX send audio is disabled")
  end
end
local function render(name)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT", "evaw", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FORMAT2", "", true)
  reaper.GetSetProjectInfo_String(0, "RENDER_FILE", output_dir, true)
  reaper.GetSetProjectInfo_String(0, "RENDER_PATTERN", name, true)
  for key, value in pairs({RENDER_SETTINGS = 0, RENDER_BOUNDSFLAG = 0,
      RENDER_STARTPOS = 0, RENDER_ENDPOS = 1, RENDER_CHANNELS = 2, RENDER_SRATE = 48000,
      RENDER_TAILFLAG = 0, RENDER_ADDTOPROJ = 0, RENDER_NORMALIZE = 0, RENDER_DITHER = 0}) do
    reaper.GetSetProjectInfo(0, key, value, true)
  end
  local _, targets = reaper.GetSetProjectInfo_String(0, "RENDER_TARGETS", "", false)
  local entry = {name = name, targets = targets}
  report.cases[#report.cases + 1] = entry
  reaper.Main_SaveProjectEx(0, output_dir .. "/" .. name .. ".rpp", 8)
  write_report()
  reaper.Main_OnCommand(41824, 0)
  entry.error = reaper.ReaMier_GetLastError(0)
  check(entry.error == "", "Native WAV render has no ReaMier error")
end
local function test()
  check(reaper.APIExists("ReaMier_SetVideoSize"), "Extension with native video profile support is loaded")
  report.extension_version = reaper.ReaMier_GetVersion()
  reaper.Main_OnCommand(40023, 0)
  check(reaper.ReaMier_SetVideoSize(0, 16, 16), "Native canvas is fixed")
  local sound = new_track("Sound A/V original", media_path, false)
  prepare()
  -- REAPER's first read of this MKV in a fresh profile differs by a
  -- sample even across two Sound-only renders. Keep that WAV as evidence,
  -- then require two identical Sound controls before adding any Video.
  render("sound_decoder_startup")
  report.decoder_startup=table.remove(report.cases)
  render("sound_baseline")
  render("sound_repeat")

  local video = new_track("Video same A/V original", media_path, true)
  prepare()
  check_isolation(video, false)
  render("video_original_added")

  local receiver = new_track("Sound pre-FX send receiver", nil, false)
  reaper.SetMediaTrackInfo_Value(video, "I_NCHAN", 64)
  local incoming = reaper.CreateTrackSend(sound, video)
  check(incoming >= 0, "Sound to Video receive exists")
  reaper.SetTrackSendInfo_Value(sound, 0, incoming, "I_DSTCHAN", 62)
  local outgoing = reaper.CreateTrackSend(video, receiver)
  check(outgoing == 0, "Video to Sound test send exists")
  reaper.SetTrackSendInfo_Value(video, 0, outgoing, "I_SENDMODE", 1)
  reaper.SetTrackSendInfo_Value(video, 0, outgoing, "I_SRCCHAN", 62)
  reaper.SetMediaTrackInfo_Value(video, "B_MAINSEND", 1)
  reaper.SetMediaTrackInfo_Value(video, "I_RECARM", 1)
  reaper.SetMediaTrackInfo_Value(video, "I_RECMON", 1)
  local gate = gate_index(video)
  reaper.TrackFX_SetEnabled(video, gate, false)
  reaper.TrackFX_SetOffline(video, gate, true)
  reaper.TrackFX_SetPinMappings(video, gate, 1, 63, 0, 0)
  check(reaper.TrackFX_AddByName(video, "JS: ReaMier Video Control", false, -1) > gate,
        "A native parameter FX was placed after the gate")
  reaper.SetMediaTrackInfo_Value(video, "I_FXEN", 0)
  prepare()
  check_isolation(video, true)
  check(reaper.GetTrackSendInfo_Value(sound, 0, incoming, "I_SRCCHAN") == 0,
        "The Sound track's send remains enabled")
  render("receive_pre_fx_send_repaired")

  reaper.SetMediaTrackInfo_Value(video, "I_SOLO", 1)
  prepare()
  check(reaper.GetMediaTrackInfo_Value(video, "I_SOLO") == 0, "Video native Solo is cleared")
  local _, solo = reaper.GetSetMediaTrackInfo_String(video, "P_EXT:ReaMier.solo", "", false)
  check(solo == "1", "Independent Video Solo is enabled")
  check_isolation(video, true)
  render("independent_video_solo")
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_CLEAR_VIDEO_SOLO"),0)
  local _, cleared = reaper.GetSetMediaTrackInfo_String(video,"P_EXT:ReaMier.solo","",false)
  check(cleared ~= "1", "Clear all solos restores the other Video tracks")
  for _, expected in ipairs({"0","1"}) do
    reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_TOGGLE_BACKGROUND"),0)
    local _, background = reaper.GetProjExtState(0,"ReaMier","native_background")
    check(background == expected, "Toggle background persists per project")
  end
  -- Compare the same stereo Master with the Sound track hidden by a
  -- composition, then with Root active and the Viewer pinned to that child.
  local root=reaper.EnumProjects(-1,"")
  reaper.SelectAllMediaItems(0,false)
  reaper.SetMediaItemSelected(assert(reaper.GetTrackMediaItem(video,0)),true)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_PRECOMPOSE"),0)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_OPEN_COMPOSITION"),0)
  local function query(op,id) return reaper.ReaMier_ProjectCommand(op,id or "",0,0) end
  local child=query("scope")
  check(child:match("^%{.-%}$") and root==reaper.EnumProjects(-1,"") and not reaper.EnumProjects(1,""),
        "A composition edits the same native RPP")
  check(reaper.GetMediaTrackInfo_Value(sound,"B_SHOWINTCP")==0,"Sound is hidden only in Arrange")
  prepare()
  render("composition_active")
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_LOCK_VIEWER"),0)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_APPLY_COMPOSITION"),0)
  check(query("scope")=="@root" and query("tabs"):find("\t1\t"..child.."\n",1,true),
        "Viewer stays on the composition when returning to Root")
  check(reaper.GetMediaTrackInfo_Value(sound,"B_SHOWINTCP")==1,"Root restores Sound visibility")
  prepare()
  render("composition_pinned")
  report.passed = true
end
local ok, err = xpcall(test, debug.traceback)
if not ok then report.error = err end
write_report()
reaper.Main_SaveProjectEx(0, project_path, 8)
reaper.Main_OnCommand(40004, 0)
