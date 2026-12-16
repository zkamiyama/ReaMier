-- SPDX-License-Identifier: Unlicense
-- Native audio-only WAV source + explicit provenance to a different video.
-- The companion runner extracts audio at original-video t=1.0. This test uses
-- WAV offset .25 and rate 1.5, so video time is 1+.25+(project_time-2)*1.5.
local run_id=assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path=assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path=assert(os.getenv("REAMIER_TEST_PROJECT"))
local audio_path=assert(os.getenv("REAMIER_REFERENCE_AUDIO"))
local video_path=assert(os.getenv("REAMIER_REFERENCE_VIDEO"))
local report={run_id=run_id,passed=false,checks={},reaper_version=reaper.GetAppVersion(),
  source_origin=1,take_source_offset=.25,take_rate=1.5,item_position=2,
  ui_interaction_verified=false,file_picker_verified=false}
local function quote(value)
  return '"'..value:gsub('[%z\1-\31\\"]',function(c)
    if c=='"' then return '\\"' elseif c=='\\' then return '\\\\' end
    return string.format('\\u%04x',string.byte(c))
  end)..'"'
end
local function json(value)
  if type(value)=="string" then return quote(value)
  elseif type(value)=="boolean" or type(value)=="number" then return tostring(value)
  elseif type(value)~="table" then return "null" end
  local keys,array={},true
  for key in pairs(value) do keys[#keys+1]=key; if type(key)~="number" then array=false end end
  table.sort(keys)
  local fields={}
  for _,key in ipairs(keys) do fields[#fields+1]=(array and "" or quote(key)..":")..json(value[key]) end
  return (array and "[" or "{")..table.concat(fields,",")..(array and "]" or "}")
end
local function check(value,name)
  if not value then error(name,2) end
  report.checks[#report.checks+1]=name
end
local function near(a,b) return math.abs(a-b)<1e-9 end
local function item_id(item) local _,id=reaper.GetSetMediaItemInfo_String(item,"GUID","",false); return id end
local function find_item(id)
  for index=0,reaper.CountMediaItems(0)-1 do
    local item=reaper.GetMediaItem(0,index)
    if item_id(item)==id then return item end
  end
  error("Native item disappeared: "..id)
end
local function take_source(item)
  return reaper.GetMediaItemTake_Source(assert(reaper.GetActiveTake(item)))
end
local function source_path(item) return reaper.GetMediaSourceFileName(take_source(item),"") end
local function source_type(item) return reaper.GetMediaSourceType(take_source(item),"") end
local function prepare() check(reaper.ReaMier_PrepareProject(0),"Prepare: "..reaper.ReaMier_GetLastError(0)) end
local function frame(time)
  local path=project_path..".rgba"
  check(reaper.ReaMier_RenderFrame(0,time,path),"Read associated video frame at "..time..": "..reaper.ReaMier_GetLastError(0))
  local file=assert(io.open(path,"rb")); local value=file:read("*a"); file:close()
  check(#value==16*16*4,"Associated video uses the configured output dimensions")
  return value
end
local function reference(origin)
  return '{"schema":1,"path":'..quote(video_path)..',"source_origin":'..origin..'}'
end
local item_properties={"B_MUTE","D_VOL","D_FADEINLEN","D_FADEOUTLEN","D_FADEINLEN_AUTO","D_FADEOUTLEN_AUTO",
  "D_FADEINDIR_NEW","D_FADEOUTDIR_NEW","D_FADEINDIR2_NEW","D_FADEOUTDIR2_NEW","B_LOOPSRC"}
local take_properties={"D_STARTOFFS","D_PLAYRATE","D_VOL","D_PAN","D_PITCH","B_PPITCH"}
local function audio_state(item)
  local value={item={},take={},path=source_path(item),type=source_type(item)}
  for _,key in ipairs(item_properties) do value.item[key]=reaper.GetMediaItemInfo_Value(item,key) end
  for _,key in ipairs(take_properties) do value.take[key]=reaper.GetMediaItemTakeInfo_Value(reaper.GetActiveTake(item),key) end
  return value
end
local function check_audio_state(item,expected,label)
  check(source_type(item)==expected.type,label..": native source type restored")
  check(source_path(item)==expected.path,label..": original extracted WAV retained")
  for _,key in ipairs(item_properties) do
    check(near(reaper.GetMediaItemInfo_Value(item,key),expected.item[key]),label..": Item "..key)
  end
  for _,key in ipairs(take_properties) do
    check(near(reaper.GetMediaItemTakeInfo_Value(reaper.GetActiveTake(item),key),expected.take[key]),label..": Take "..key)
  end
end
local function add_audio_item(track,position)
  local item=reaper.AddMediaItemToTrack(track)
  reaper.SetMediaItemInfo_Value(item,"D_POSITION",position)
  reaper.SetMediaItemInfo_Value(item,"D_LENGTH",1)
  reaper.SetMediaItemInfo_Value(item,"B_LOOPSRC",0)
  local take=reaper.AddTakeToMediaItem(item)
  check(reaper.SetMediaItemTake_Source(take,assert(reaper.PCM_Source_CreateFromFile(audio_path))),"Native WAV source assigned")
  return item,take
end
local original_tab=reaper.EnumProjects(-1,"")
local function test()
  check(reaper.APIExists("ReaMier_PrepareProject"),"Extension loaded")
  reaper.Main_OnCommand(40023,0)
  reaper.SetProjExtState(0,"ReaMier","width","16")
  reaper.SetProjExtState(0,"ReaMier","height","16")
  for index,name in ipairs({"Original Sound","Associated Video"}) do
    reaper.InsertTrackAtIndex(index-1,false)
    reaper.GetSetMediaTrackInfo_String(reaper.GetTrack(0,index-1),"P_NAME",name,true)
  end
  local sound,video=reaper.GetTrack(0,0),reaper.GetTrack(0,1)
  local untouched=add_audio_item(sound,0)
  reaper.SetMediaItemInfo_Value(untouched,"D_VOL",.41)
  local untouched_id=item_id(untouched)
  local original_untouched=audio_state(untouched)
  local item,take=add_audio_item(sound,2)
  local id=item_id(item)
  for key,value in pairs({B_MUTE=1,D_VOL=.23,D_FADEINLEN=.1,D_FADEOUTLEN=.2,
    D_FADEINDIR_NEW=.4,D_FADEOUTDIR_NEW=-.25,D_FADEINDIR2_NEW=.15,D_FADEOUTDIR2_NEW=-.2}) do
    reaper.SetMediaItemInfo_Value(item,key,value)
  end
  for key,value in pairs({D_STARTOFFS=.25,D_PLAYRATE=1.5,D_VOL=.61,D_PAN=.15,D_PITCH=2,B_PPITCH=0}) do
    reaper.SetMediaItemTakeInfo_Value(take,key,value)
  end
  local original=audio_state(item)
  check(original.type~="REAMIER_VIDEO" and original.path==audio_path,"The associated source starts as a native audio-only WAV")
  check(reaper.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.video_reference",reference(1),true),
        "Explicit original-video provenance is stored on the native Take")
  reaper.SetOnlyTrackSelected(video)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_MARK_VIDEO_TRACKS"),0)
  reaper.Undo_BeginBlock2(0)
  check(reaper.MoveMediaItemToTrack(item,video),"Extracted WAV item moved to Video")
  prepare()
  reaper.Undo_EndBlock2(0,"Move extracted WAV to Video",-1)
  item=find_item(id); take=reaper.GetActiveTake(item)
  check(source_type(item)=="REAMIER_VIDEO" and source_path(item)==audio_path,"Video wraps the WAV while using the associated video separately")
  check(near(reaper.GetMediaSourceSampleRate(take_source(item)),0),"Wrapped WAV exposes no native audio sample rate")
  check(reaper.GetMediaItemInfo_Value(item,"B_MUTE")==0 and near(reaper.GetMediaItemInfo_Value(item,"D_VOL"),1),
        "Parked Sound mute and volume do not affect associated video opacity")
  local green=string.rep(string.char(0,255,0,255),16*16)
  local blue=string.rep(string.char(0,0,255,255),16*16)
  local red=string.rep(string.char(255,0,0,255),16*16)
  local expected={{time=2.0,pixels=green},{time=2.4,pixels=green},{time=2.6,pixels=blue},{time=2.9,pixels=blue}}
  for _,sample in ipairs(expected) do
    check(frame(sample.time)==sample.pixels,"Origin + WAV offset + playback rate selects the correct original frame at "..sample.time)
  end
  -- Non-visual items covering the same frames must not obscure a ready clip.
  local wav=add_audio_item(video,2)
  local midi=assert(reaper.CreateNewMIDIItemInProj(video,2,3,false))
  prepare()
  check(frame(2.4)==green and frame(2.6)==blue,"Unassociated WAV and MIDI leave video visible")
  local bad='{"schema":1,"path":'..quote(video_path..".missing")..',"source_origin":0}'
  reaper.GetSetMediaItemTakeInfo_String(reaper.GetActiveTake(wav),"P_EXT:ReaMier.video_reference",bad,true)
  check(not reaper.ReaMier_PrepareProject(0),"A missing explicit video reference must block export")
  check(reaper.ReaMier_GetLastError(0):find(".missing",1,true),"Preparation error names the missing path")
  check(frame(2.4)==green,"Missing video does not hide a ready clip during preview")
  reaper.SetMediaItemInfo_Value(wav,"B_MUTE",1)
  prepare()
  check(frame(2.4)==green,"Muted missing item no longer blocks export")
  reaper.SetMediaItemInfo_Value(wav,"B_MUTE",0)
  reaper.GetSetMediaItemTakeInfo_String(reaper.GetActiveTake(wav),"P_EXT:ReaMier.video_reference","{invalid",true)
  check(not reaper.ReaMier_PrepareProject(0),"Malformed association must block export")
  check(frame(2.4)==green,"Malformed reference must not invalidate the whole preview")
  reaper.SelectAllMediaItems(0,false)
  reaper.SetMediaItemSelected(wav,true)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_CLEAR_VIDEO_REFERENCE"),0)
  local _,cleared=reaper.GetSetMediaItemTakeInfo_String(reaper.GetActiveTake(wav),"P_EXT:ReaMier.video_reference","",false)
  check(cleared=="","Clear association removes malformed reference from selected Take")
  prepare()
  check(frame(2.4)==green,"Clear association leaves unselected references intact")
  check(not reaper.ReaMier_RenderFrame(0,2.4,project_path..".absent/file.rgba") and
        reaper.ReaMier_GetLastError(0):find("file.rgba",1,true),"File write errors identify the output path")
  reaper.DeleteTrackMediaItem(video,wav)
  reaper.DeleteTrackMediaItem(video,midi)
  check(reaper.SetTakeStretchMarker(take,-1,0,.25)>=0,"Start stretch marker")
  check(reaper.SetTakeStretchMarker(take,-1,1.5,1.25)>=0,"End stretch marker")
  prepare()
  check(frame(2.6)==green and frame(2.9)==blue,"Stretch markers change video time at non-unit playrate")
  reaper.SetMediaItemInfo_Value(item,"D_FADEINLEN",.8)
  reaper.SetMediaItemInfo_Value(item,"D_FADEINDIR_NEW",.5)
  prepare()
  local alpha=frame(2.4):byte(4)
  check(alpha>0 and alpha<255 and math.abs(alpha-128)>5,"Curved fade changes opacity")
  reaper.SetMediaItemInfo_Value(item,"D_FADEINLEN",0)
  reaper.DeleteTakeStretchMarkers(take,0,reaper.GetTakeNumStretchMarkers(take))
  check_audio_state(find_item(untouched_id),original_untouched,"Untouched Sound item before save")
  check(reaper.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.video_reference",reference(0),true),"Zero-origin control reference applied")
  prepare()
  check(frame(2.0)==red and frame(2.6)==green,"Zero-origin control proves the nonzero provenance offset changes the selected source frames")
  reaper.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.video_reference",reference(1),true)
  prepare()
  reaper.Main_SaveProjectEx(0,project_path,8)
  reaper.Main_openProject(project_path)
  prepare()
  item=find_item(id); take=reaper.GetActiveTake(item)
  local _,saved_reference=reaper.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.video_reference","",false)
  check(saved_reference==reference(1),"Nonzero original-video provenance survives RPP save/reopen")
  check(source_type(item)=="REAMIER_VIDEO" and source_path(item)==audio_path,"Nested native WAV source survives wrapper save/reopen")
  for _,sample in ipairs(expected) do check(frame(sample.time)==sample.pixels,"RPP reopen preserves associated-video frame "..sample.time) end
  check_audio_state(find_item(untouched_id),original_untouched,"Untouched Sound item after reopen")
  video=reaper.GetTrack(0,1)
  reaper.SetOnlyTrackSelected(video)
  reaper.Main_OnCommand(reaper.NamedCommandLookup("_REAMIER_MARK_SOUND_TRACKS"),0)
  prepare()
  item=find_item(id)
  check_audio_state(item,original,"Returning associated Video to Sound")
  check(near(reaper.GetMediaItemInfo_Value(item,"D_POSITION"),2) and near(reaper.GetMediaItemInfo_Value(item,"D_LENGTH"),1),
        "Sound return keeps the edited Item position and length")
  local _,returned_reference=reaper.GetSetMediaItemTakeInfo_String(reaper.GetActiveTake(item),"P_EXT:ReaMier.video_reference","",false)
  check(returned_reference==reference(1),"Sound return retains the explicit video association for later Video use")
  check_audio_state(find_item(untouched_id),original_untouched,"Untouched Sound item after Sound return")
  local function action(name)
    local cmd=reaper.NamedCommandLookup("_REAMIER_"..name)
    check(cmd>0,name.." registered")
    reaper.Main_OnCommand(cmd,0)
  end
  reaper.SelectAllMediaItems(0,false)
  reaper.GetSet_LoopTimeRange(true,false,5,7,false)
  action("CREATE_VIDEO_TRACK")
  action("CREATE_SOLID")
  local base=reaper.GetSelectedMediaItem(0,0)
  check(base and near(reaper.GetMediaItemInfo_Value(base,"D_LENGTH"),2),"Solid uses time selection")
  action("CREATE_ADJUSTMENT")
  local adj=reaper.GetSelectedMediaItem(0,0)
  check(adj and adj~=base,"Adjustment selected")
  action("ADD_BRIGHTNESS")
  local take=reaper.GetActiveTake(adj)
  check(reaper.TakeFX_SetParam(take,0,0,0),"Black adjustment")
  prepare()
  check(frame(6)==string.rep(string.char(0,0,0,255),256),"Adjustment affects solid")
  reaper.Undo_BeginBlock2(0)
  reaper.SetMediaItemInfo_Value(adj,"D_VOL",0.5)
  reaper.Undo_EndBlock2(0,"Mix adjustment",-1)
  prepare()
  check(frame(6):byte(1)==128,"Adjustment mix")
  action("TOGGLE_ADJUSTMENT")
  prepare()
  check(frame(6):byte(1)==255,"Bypass adjustment")
  check(reaper.Undo_DoUndo2(0)~=0,"Undo bypass")
  prepare()
  check(frame(6):byte(1)==128,"Undo restores adjustment")
  reaper.Main_SaveProject(0,false)
  reaper.Main_openProject("noprompt:"..project_path)
  prepare()
  check(frame(6):byte(1)==128,"RPP restores adjustment")
  reaper.SelectAllMediaItems(0,false)
  local function select_named(name)
    for i=0,reaper.CountMediaItems(0)-1 do
      local target=reaper.GetMediaItem(0,i)
      if reaper.GetTakeName(reaper.GetActiveTake(target))==name then
        reaper.SetMediaItemSelected(target,true)
        return target
      end
    end
    error("Missing "..name)
  end
  select_named("Solid")
  select_named("Adjustment")
  action("PRECOMPOSE")
  prepare()
  check(frame(6):byte(1)==128,"Pre-compose retains pixels")
  local comp=reaper.GetSelectedMediaItem(0,0)
  reaper.SetMediaItemInfo_Value(comp,"D_POSITION",8)
  prepare()
  check(frame(6):byte(4)==0 and frame(9):byte(1)==128,"Composition remaps time")
  reaper.SetMediaItemInfo_Value(comp,"D_POSITION",5)
  local parent_project=reaper.EnumProjects(-1,"")
  reaper.Main_OnCommand(41295,0)
  local unique=reaper.GetSelectedMediaItem(0,0)
  check(unique~=comp and unique~=nil,"Duplicate composition")
  local unique_id=item_id(unique)
  local original_id=item_id(comp)
  reaper.SetMediaItemInfo_Value(unique,"D_POSITION",9)
  action("MAKE_UNIQUE")
  prepare()
  check(frame(10):byte(1)==128,"Unique initially matches source")
  action("OPEN_COMPOSITION")
  check(reaper.EnumProjects(-1,"")~=parent_project,"Separate editing tab")
  prepare()
  check(frame(6):byte(1)==128,"Composition tab contains only members")
  local edit_tab=reaper.EnumProjects(-1,"")
  local editing=select_named("Adjustment")
  reaper.SetMediaItemInfo_Value(editing,"D_VOL",1)
  action("APPLY_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==parent_project,"Apply returns to parent")
  prepare()
  check(frame(10):byte(1)==0 and frame(6):byte(1)==128,"Only unique instance updated")
  reaper.SelectAllMediaItems(0,false)
  reaper.SetMediaItemSelected(find_item(unique_id),true)
  action("OPEN_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==edit_tab,"Reopen existing edit tab")
  reaper.SetMediaItemInfo_Value(editing,"D_VOL",0.25)
  action("APPLY_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==parent_project,"Repeat apply")
  prepare()
  check(frame(10):byte(1)==191 and frame(6):byte(1)==128,"Repeated edit preserves isolation")
  reaper.SelectAllMediaItems(0,false)
  comp=find_item(original_id)
  reaper.SetMediaItemSelected(comp,true)
  action("UNCOMPOSE")
  prepare()
  check(frame(6):byte(1)==128,"Uncompose restores layers")
  reaper.SelectAllMediaItems(0,false)
  select_named("Adjustment")
  action("PARENT_NULL")
  local controller=reaper.GetSelectedMediaItem(0,0)
  check(reaper.TakeFX_SetParam(reaper.GetActiveTake(controller),0,0,8),"Move parent")
  prepare()
  check(frame(6):byte(1)==255 and frame(6):byte(61)==128,"Null moves adjustment region")
  action("SELECT_CHILDREN")
  local moved=frame(6)
  action("CLEAR_PARENT_KEEP_WORLD")
  prepare()
  check(frame(6)==moved,"Keep world when detaching")
  reaper.SetMediaItemSelected(controller,true)
  action("SET_PARENT_KEEP_WORLD")
  prepare()
  check(frame(6)==moved,"Keep world when attaching")
  reaper.SetMediaItemSelected(controller,false)
  local env=reaper.TakeFX_GetEnvelope(reaper.GetActiveTake(controller),0,0,true)
  reaper.DeleteEnvelopePointRange(env,-100,100)
  reaper.InsertEnvelopePoint(env,0,0,0,0,false,true)
  reaper.InsertEnvelopePoint(env,2,16,0,0,false,true)
  reaper.Envelope_SortPoints(env)
  prepare()
  local early=frame(5.2)
  local late=frame(6.8)
  check(early~=late,"Parent envelope changes mask")
  moved=frame(6)
  action("BAKE_PARENT")
  prepare()
  check(frame(6)==moved,"Bake keeps world")
  check(reaper.TakeFX_SetParam(reaper.GetActiveTake(controller),0,0,0),"Reset parent")
  prepare()
  reaper.DeleteEnvelopePointRange(env,-100,100)
  prepare()
  check(frame(6)==moved and early==frame(5.2) and late==frame(6.8),"Baked child independent")
  action("RESET_PARENT_OFFSET")
  action("CLEAR_PARENT")
  prepare()
  check(frame(6):byte(1)==128,"Clear parent")
  local adjusted=reaper.GetSelectedMediaItem(0,0)
  action("ADD_MASK_TRANSFORM")
  local masktake=reaper.GetActiveTake(adjusted)
  check(reaper.TakeFX_GetCount(masktake)==2,"Mask has separate Transform")
  check(reaper.TakeFX_SetParam(masktake,0,0,8),"Translate mask")
  prepare()
  check(frame(6):byte(1)==255 and frame(6):byte(61)==128,"Moving mask preserves FX")
  reaper.TakeFX_CopyToTake(masktake,1,masktake,0,true)
  prepare()
  check(frame(6):byte(1)==255 and frame(6):byte(61)==128,"Mask survives FX reorder")
  reaper.SetMediaItemInfo_Value(adjusted,"B_MUTE",1)
  prepare()
  check(frame(6):byte(61)==255,"Muted adjustment")
  reaper.SetMediaItemInfo_Value(adjusted,"B_MUTE",0)
  reaper.SetMediaItemInfo_Value(adjusted,"D_FADEINLEN",2)
  prepare()
  local before=frame(6.5)
  check(math.abs(before:byte(61)-159)<=1,"Fade blends filtered result")
  local right=reaper.SplitMediaItem(adjusted,6)
  check(right~=nil,"Native split")
  prepare()
  check(frame(6.5)==before,"Split preserves mask, FX and fade phase")
  reaper.SetMediaItemInfo_Value(right,"D_POSITION",8)
  prepare()
  check(frame(6.5):byte(61)==255,"Moving split removes effect at old time")
  reaper.SelectAllMediaItems(0,false)
  reaper.SetMediaItemSelected(find_item(unique_id),true)
  action("PRECOMPOSE")
  prepare()
  check(frame(10):byte(1)==191,"Nested reference before tab")
  local before_nested=reaper.CountMediaItems(0)
  action("OPEN_COMPOSITION")
  prepare()
  check(frame(10):byte(1)==191,"Nested content survives tab cloning")
  action("APPLY_COMPOSITION")
  prepare()
  check(reaper.EnumProjects(-1,"")==parent_project and frame(10):byte(1)==191,"Nested apply")
  check(reaper.CountMediaItems(0)==before_nested,"Nested apply must not leak old members")
  report.passed=true
end
local ok,err=xpcall(test,debug.traceback)
if not ok then report.error=err end
local file=assert(io.open(report_path,"wb")); file:write(json(report),"\n"); file:close()
for i=0,4 do
  local tab=reaper.EnumProjects(i,"")
  if tab and tab~=original_tab then reaper.Main_SaveProjectEx(tab,project_path..".tab"..i..".rpp",8) end
end
reaper.SelectProjectInstance(original_tab)
reaper.Main_SaveProjectEx(0,project_path,8)
reaper.Main_OnCommand(40004,0)
