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
-- ADD_* creates a video-stack entry. Only native automation has a Take FX
-- receiver. Keep the IDs emitted by the action, including the mask binding.
local stack_key="P_EXT:ReaMier.videoStack"
local function stack(take)
  local ok,text=reaper.GetSetMediaItemTakeInfo_String(take,stack_key,"",false)
  assert(ok and text:match("^RM1 E "),"Missing video stack")
  return text
end
local function write_stack(take,text,label)
  check(reaper.GetSetMediaItemTakeInfo_String(take,stack_key,text,true) and stack(take)==text,label)
end
local function position_envelope(take,transform)
  local plugin="ReaMier/video_control_v1.jsfx"
  local index=reaper.TakeFX_AddByName(take,plugin,-1)
  check(index>=0 and select(2,reaper.TakeFX_GetNamedConfigParm(take,index,"fx_ident"))==plugin,
        "Native Video Control receiver on the parent take")
  local guid=assert(reaper.TakeFX_GetFXGUID(take,index))
  local env=assert(reaper.TakeFX_GetEnvelope(take,index,0,true))
  local mode=reaper.GetEnvelopeScalingMode(env)
  local function scaled(x) return reaper.ScaleToEnvelopeMode(mode,(x+16384)/32768) end
  -- REAPER may supply one initial point which cannot be deleted on its own.
  local count=reaper.CountEnvelopePoints(env)
  assert(count<=1)
  if count==1 then assert(reaper.SetEnvelopePoint(env,0,0,scaled(0),0,0,false,true))
  else assert(reaper.InsertEnvelopePoint(env,0,scaled(0),0,0,false,true)) end
  assert(reaper.InsertEnvelopePoint(env,2,scaled(16),0,0,false,true))
  reaper.Envelope_SortPoints(env)
  check(reaper.CountEnvelopePoints(env)==2,"Two linear native Position X keys")
  write_stack(take,transform.." P translate_x 8 "..guid.." 0","Bind parent Position X to its native envelope")
  return index
end
local function clear_selection()
  for i=reaper.CountSelectedMediaItems(0)-1,0,-1 do
    reaper.SetMediaItemSelected(reaper.GetSelectedMediaItem(0,i),false)
  end
end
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
local owns_project=false
local function single_test_project()
  local project,path=reaper.EnumProjects(-1,"")
  return project and not reaper.EnumProjects(1,"") and
    (path=="" or path:gsub("\\","/")==project_path:gsub("\\","/"))
end
local function test()
  check(single_test_project() and reaper.CountTracks(0)==0 and reaper.IsProjectDirty(0)==0,
        "Expected a single, fresh test project")
  owns_project=true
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
  clear_selection()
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
  clear_selection()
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
  local brightness=stack(take)
  check(brightness:match("^RM1 E %S+ reamier%.brightness 1$"),"Adjustment has a Brightness stack entry")
  write_stack(take,brightness.." P gain 0 - 0","Black adjustment")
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
  clear_selection()
  local function project(op,id,track,time)
    return reaper.ReaMier_ProjectCommand(op,id or "",track or 0,time or 0)
  end
  local function source(item)
    local _,s=reaper.GetSetMediaItemTakeInfo_String(reaper.GetActiveTake(item),"P_EXT:ReaMier.layer","",false)
    return assert(s:match('"source":"([^"]+)"'))
  end
  local function owner(item)
    local _,id=reaper.GetSetMediaItemInfo_String(item,"P_EXT:ReaMier.composition","",false)
    return id
  end
  local function select_named(name)
    local scope=project("scope")
    if scope=="@root" then scope="" end
    for i=0,reaper.CountMediaItems(0)-1 do
      local target=reaper.GetMediaItem(0,i)
      if owner(target)==scope and reaper.GetTakeName(reaper.GetActiveTake(target))==name then
        reaper.SetMediaItemSelected(target,true)
        return target
      end
    end
    error("Missing "..name.." in "..scope)
  end
  local function tab(id)
    local found
    for row in project("tablabels"):gmatch("[^\n]+") do
      local order,pin,key,name,token,active=row:match("^(%d+)\t([01])\t([^\t]+)\t([^\t]*)\t(%d+)\t([01])$")
      assert(order,"Invalid tab record: "..row)
      if key==id then
        assert(not found,"Duplicate composition tab: "..id)
        found={name=name,token=token,active=active=="1",pinned=pin=="1"}
      end
    end
    return found
  end
  local function switch(id)
    local result=project("switchtab",assert(tab(id)).token)
    check(result=="" and project("scope")==id and tab(id).active,"Switch to "..id.." "..result)
  end
  local function members(scope)
    local items={}
    for i=0,reaper.CountMediaItems(0)-1 do
      local item=reaper.GetMediaItem(0,i)
      if owner(item)==scope then
        local track=reaper.GetMediaItemTrack(item)
        local _,tag=reaper.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.scope","",false)
        assert(tag==scope,"Item and dedicated track scopes disagree")
        local visible=reaper.GetMediaTrackInfo_Value(track,"B_SHOWINTCP")~=0
        assert(visible==(project("scope")==scope),"Incorrect Arrange visibility for "..scope)
        items[#items+1]=item
      end
    end
    return items
  end
  local function edit(item,key,value,label)
    reaper.Undo_BeginBlock2(0)
    local changed=reaper.SetMediaItemInfo_Value(item,key,value)
    reaper.Undo_EndBlock2(0,label,-1)
    check(changed and reaper.Undo_CanUndo2(0)==label,label)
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
  local inner=source(find_item(unique_id))
  local total=reaper.CountMediaItems(0)
  local epoch=assert(tonumber(project("scopeepoch")))
  action("OPEN_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==parent_project and not reaper.EnumProjects(1,"") and
        project("scope")==inner and tab(inner).active and tonumber(project("scopeepoch"))>epoch,
        "Open unique definition in the same RPP")
  check(#members(inner)==2 and reaper.CountMediaItems(0)==total,"Opening shows members without cloning")
  prepare()
  check(frame(6):byte(1)==128 and frame(10):byte(1)==128,"Export still renders both Root instances")
  local editing=select_named("Adjustment")
  local editing_id=item_id(editing)
  edit(editing,"D_VOL",1,"Blacken unique adjustment")
  action("APPLY_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==parent_project and project("scope")=="@root","Apply returns to parent")
  prepare()
  check(frame(10):byte(1)==0 and frame(6):byte(1)==128,"Only unique instance updated")
  check(reaper.Undo_CanUndo2(0)=="Blacken unique adjustment" and reaper.Undo_DoUndo2(0)~=0,
        "Return to Root preserves the native undo step")
  prepare()
  check(frame(10):byte(1)==128 and frame(6):byte(1)==128,"Undo restores isolated pixels")
  check(reaper.Undo_CanRedo2(0)=="Blacken unique adjustment" and reaper.Undo_DoRedo2(0)~=0,"Redo unique edit")
  prepare()
  check(frame(10):byte(1)==0 and frame(6):byte(1)==128,"Redo restores isolated pixels")
  clear_selection()
  reaper.SetMediaItemSelected(find_item(unique_id),true)
  action("OPEN_COMPOSITION")
  check(tab(inner).active and item_id(select_named("Adjustment"))==editing_id and reaper.CountMediaItems(0)==total,
        "Reopen the same tab and edit the original native item")
  edit(find_item(editing_id),"D_VOL",0.25,"Mix unique adjustment")
  action("APPLY_COMPOSITION")
  check(reaper.EnumProjects(-1,"")==parent_project and project("scope")=="@root","Repeat apply")
  prepare()
  check(frame(10):byte(1)==191 and frame(6):byte(1)==128,"Repeated edit preserves isolation")
  clear_selection()
  comp=find_item(original_id)
  reaper.SetMediaItemSelected(comp,true)
  action("UNCOMPOSE")
  prepare()
  check(frame(6):byte(1)==128,"Uncompose restores layers")
  clear_selection()
  select_named("Adjustment")
  action("PARENT_NULL")
  local controller=reaper.GetSelectedMediaItem(0,0)
  local parent_take=reaper.GetActiveTake(controller)
  local transform=stack(parent_take)
  check(transform:match("^RM1 E %S+ reamier%.transform 1$"),"Null has a Transform stack entry")
  write_stack(parent_take,transform.." P translate_x 8 - 0","Move parent")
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
  local receiver=position_envelope(parent_take,transform)
  prepare()
  local early=frame(5.2)
  local late=frame(6.8)
  check(early~=late,"Parent envelope changes mask")
  moved=frame(6)
  action("BAKE_PARENT")
  prepare()
  check(frame(6)==moved,"Bake keeps world")
  write_stack(parent_take,transform.." P translate_x 0 - 0","Reset parent")
  check(reaper.TakeFX_Delete(parent_take,receiver),"Remove native parent envelope after baking")
  prepare()
  check(frame(6)==moved and early==frame(5.2) and late==frame(6.8),"Baked child independent")
  action("RESET_PARENT_OFFSET")
  action("CLEAR_PARENT")
  prepare()
  check(frame(6):byte(1)==128,"Clear parent")
  local adjusted=reaper.GetSelectedMediaItem(0,0)
  action("ADD_MASK_TRANSFORM")
  local masktake=reaper.GetActiveTake(adjusted)
  local effect,mask=stack(masktake):match("^(RM1 E %S+ reamier%.brightness 1 P gain 0 %- 0) (E %S+ reamier%.transform 1)$")
  local _,layer=reaper.GetSetMediaItemTakeInfo_String(masktake,"P_EXT:ReaMier.layer","",false)
  check(effect and mask and mask:match("^E (%S+)")==layer:match('"mask_fx":"([^"]+)"'),"Mask has separate Transform")
  mask=mask.." P translate_x 8 - 0"
  write_stack(masktake,effect.." "..mask,"Translate mask")
  prepare()
  check(frame(6):byte(1)==255 and frame(6):byte(61)==128,"Moving mask preserves FX")
  write_stack(masktake,"RM1 "..mask.." "..effect:sub(5),"Move mask before Brightness in video stack")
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
  clear_selection()
  reaper.SetMediaItemSelected(find_item(unique_id),true)
  action("PRECOMPOSE")
  prepare()
  check(frame(10):byte(1)==191,"Nested reference before tab")
  check(inner~=unique_id and source(find_item(unique_id))==inner,"Nested definition retains its distinct source ID")
  local outer=source(reaper.GetSelectedMediaItem(0,0))
  local before_nested=reaper.CountMediaItems(0)
  action("OPEN_COMPOSITION")
  prepare()
  check(project("scope")==outer and frame(10):byte(1)==191,"Nested content survives navigation")
  action("APPLY_COMPOSITION")
  prepare()
  check(reaper.EnumProjects(-1,"")==parent_project and project("scope")=="@root" and frame(10):byte(1)==191,"Nested apply")
  check(reaper.CountMediaItems(0)==before_nested,"Nested apply must not leak old members")
  check(reaper.ReaMier_ProjectRoot(0)==parent_project,"Root resolves itself")
  check(project("list"):find(inner,1,true),"Catalog contains nested source")
  check(project("insert",inner,0,14)=="","Insert a shared instance")
  local shared=reaper.GetSelectedMediaItem(0,0)
  check(source(shared)==inner and near(reaper.GetMediaItemInfo_Value(shared,"D_POSITION"),14),"Instance identity and placement")
  check(reaper.NamedCommandLookup("_REAMIER_PROJECT_PANEL")>0,"Project panel action registered")
  local Panel=assert(loadfile(reaper.GetResourcePath().."/UserPlugins/ReaMier/project_panel.lua"))("test")
  local panel=Panel.load(parent_project)
  local folder=assert(panel:folder("素材 01"))
  local sub=assert(panel:folder("Nested",folder))
  check(not panel:move(folder,sub),"Reject folder cycle")
  check(panel:move(inner,sub) and panel:move(outer,sub),"Drop into nested folder")
  check(panel:rename(inner,"合成 B") and panel:rename(outer,"合成 A"),"Unicode rename")
  check(panel:label(inner,4) and not panel:label(inner,17),"Label palette bounds")
  local sorted=panel:rows(sub,"name",false)
  check(#sorted==2 and sorted[1].id==outer and sorted[2].id==inner,"Sort by name")
  check(panel:rows(sub,"label",true)[1].id==inner,"Descending sort by label")
  check(not panel:remove(folder),"Non-empty folder protected")
  check(panel:move(outer,"") and panel:move(outer,sub),"Move back to Root")
  check(panel:rows(sub,"name",false,"合成 B")[1].id==inner,"Find composition")
  local media=assert(panel:import(video_path,folder))
  check(panel:import(video_path,folder)==media,"Duplicate file drop reuses footage")
  check(not panel:import(video_path..".missing",folder),"Reject missing footage")
  check(panel:label(media,2) and panel:rename(media,"素材.mp4"),"Label and rename footage")
  check(panel:move(media,sub),"Move imported footage")
  -- In a clean Windows profile the bottom docker can be just 44 pixels
  -- high. Test the real folder row before switching into the narrow dock.
  reaper.SetExtState("ReaMier.UI","layout2.Video.project","0",false)
  local active=Panel.start(false)
  check(active:draw() and gfx.w>32 and gfx.h>100,"Initialize and draw real project window")
  local entry=active.data.entries[media]
  local target=active:dropTarget(entry,active.data.entries[folder],2,Panel.toolbar(gfx.w),32,100)
  check(target and target.allowed and target.folder==folder,"Folder drop resolves the intended destination")
  active:drop(entry,target,32,100)
  check(active.data.entries[media].parent==folder,"Drop handler moves footage "..gfx.w.."x"..gfx.h.." "..tostring(active.status))
  active:insert(active.data.entries[media],0,19)
  check(not active.status and near(reaper.GetMediaItemInfo_Value(reaper.GetSelectedMediaItem(0,0),"D_POSITION"),19),"Insert footage at drop position")
  local root_footage_id=item_id(reaper.GetSelectedMediaItem(0,0))
  gfx.dock(1)
  check(gfx.dock(-1)&1==1,"Dock Project window")
  gfx.dock(0)
  gfx.quit()
  check(project("open",outer)=="","Open outer by id")
  local direct=members(outer)
  check(tab(outer).active and #direct==1 and #members(inner)==2,"Only direct members are visible")
  check(source(direct[1])==inner and item_id(direct[1])==unique_id,"Opening preserves shared ID and item GUID")
  check(project("open",inner)=="" and tab(inner).active and tab(inner).name=="合成 B","Reuse named tab across paths")
  check(reaper.ReaMier_ProjectRoot(0)==parent_project and reaper.EnumProjects(-1,"")==parent_project and
        not reaper.EnumProjects(1,""),"Nested editing keeps one RPP tab")
  local count=reaper.CountMediaItems(0)
  check(project("insert",inner):find("cycle") and project("insert",outer):find("cycle"),"Reject direct and indirect cycles")
  check(count==reaper.CountMediaItems(0),"Reject before mutation")
  edit(select_named("Adjustment"),"D_VOL",0.5,"Edit shared adjustment")
  reaper.Main_OnCommand(40026,0)
  check(project("scope")==inner and reaper.EnumProjects(-1,"")==parent_project,"Save keeps focus")
  check(reaper.IsProjectDirty(parent_project)==0,"Saving the composition saves the RPP")
  switch(outer)
  prepare()
  check(frame(10):byte(1)==128 and frame(15):byte(1)==128,"Shared edits visible in both Root paths before Apply")
  action("APPLY_COMPOSITION")
  prepare()
  check(frame(10):byte(1)==128 and frame(15):byte(1)==128,"Shared instance survives apply")
  if project("scope")~=outer then switch(outer) end
  clear_selection()
  reaper.SetMediaItemSelected(find_item(unique_id),true)
  action("PRECOMPOSE")
  local middle=source(reaper.GetSelectedMediaItem(0,0))
  check(middle~=inner and middle~=outer and project("list"):find(middle,1,true),"Nested definition immediately in RPP")
  check(reaper.CountMediaItems(0)==count+1 and #members(outer)==1 and #members(middle)==1 and
        source(members(outer)[1])==middle,"One new instance, no copied members")
  check(project("open",middle)=="" and tab(middle).active,"Open newly nested child")
  check(reaper.EnumProjects(-1,"")==parent_project and reaper.ReaMier_ProjectRoot(0)==parent_project,"Root survives extra nesting")
  check(project("insert",outer):find("cycle"),"Reject ancestor edge")
  local nested=members(middle)[1]
  check(item_id(nested)==unique_id and source(nested)==inner,"Nesting moves the original shared reference")
  check(project("pintab",tab(middle).token)=="" and tab(middle).pinned,"Pin Viewer to nested composition")
  edit(nested,"B_MUTE",1,"Mute nested instance")
  switch(inner)
  check(tab(middle).pinned and not tab(inner).pinned,"Viewer stays pinned while editing the inner composition")
  edit(select_named("Adjustment"),"D_VOL",0.25,"Change shared mix")
  reaper.Main_OnCommand(40026,0)
  check(reaper.IsProjectDirty(parent_project)==0 and project("scope")==inner,"One Save commits both edits")
  switch("@root")
  prepare()
  check(frame(10):byte(4)==0 and frame(15):byte(1)==191,"Root render includes both edits independently of the Viewer pin")
  switch(middle)
  edit(find_item(unique_id),"B_MUTE",0,"Unmute nested instance")
  reaper.Main_OnCommand(40026,0)
  check(project("scope")==middle and reaper.IsProjectDirty(parent_project)==0,"Deep save keeps focus")
  local retired=tab(middle).token
  check(project("closetab",retired)=="" and not tab(middle) and project("scope")~=middle and
        reaper.EnumProjects(-1,"")==parent_project and project("switchtab",retired)~="",
        "Close only the pinned tab and invalidate its token")
  check(reaper.CountMediaItems(0)==count+1 and source(find_item(unique_id))==inner,
        "Closing a composition preserves nested content")
  reaper.Main_openProject("noprompt:"..project_path)
  prepare()
  check(frame(10):byte(1)==191 and frame(15):byte(1)==191,"Child Save persisted both paths to Root")
  local restored=Panel.load(reaper.EnumProjects(-1,""))
  check(restored.entries[inner].parent==sub and restored.entries[inner].label==4 and
    restored.entries[inner].name=="合成 B","Folders, labels and names survive Root save/reopen")
  check(restored.entries[media].path==video_path and restored.entries[media].label==2,"Footage survives save and reopen")
  local saved_root=reaper.EnumProjects(-1,"")
  local reopened=project("open",inner)
  check(reopened=="","Open shared definition after reload "..reopened)
  local live_item=select_named("Adjustment")
  check(item_id(live_item)==editing_id,"Shared item GUID survives nesting, save and reopen")
  edit(live_item,"D_VOL",0.5,"Live shared adjustment")
  prepare()
  check(frame(10):byte(1)==128 and frame(15):byte(1)==128,"Live edit reaches both paths before Apply, Save or idle")
  return function()
    check(reaper.EnumProjects(-1,"")==saved_root and project("scope")==inner and not reaper.EnumProjects(1,""),
          "Idle preserves focus and the single RPP")
    check(reaper.IsProjectDirty(saved_root)~=0,"Live edits dirty the one native project")
    switch("@root")
    prepare()
    check(frame(10):byte(1)==128 and frame(15):byte(1)==128,"Returning to Root preserves live edits")
    local member=find_item(editing_id)
    check(member==live_item and owner(member)==inner,"Root and composition use the same native item")
    edit(member,"D_VOL",0.125,"External native edit from Root")
    switch(inner)
    check(project("sync")=="" and near(reaper.GetMediaItemInfo_Value(select_named("Adjustment"),"D_VOL"),0.125),
          "Legacy sync cannot overwrite an external edit")
    check(reaper.Undo_CanUndo2(0)=="External native edit from Root" and reaper.Undo_DoUndo2(0)~=0,
          "Undo the external edit from the composition")
    prepare()
    check(frame(10):byte(1)==128 and frame(15):byte(1)==128,"Shared paths restored after Undo")
    check(reaper.Undo_DoRedo2(0)~=0,"Redo the external edit")
    prepare()
    check(frame(10):byte(1)==223 and frame(15):byte(1)==223,"Both paths reflect the external edit after Redo")
    local panel=Panel.start(false)
    check(panel:draw() and project("scope")==inner,"Project panel follows the active composition")
    local footage=assert(panel.data.entries[media])
    local rootTrack=reaper.GetMediaItemTrack(find_item(untouched_id))
    local before=reaper.CountMediaItems(0)
    panel:insert(footage,reaper.GetMediaTrackInfo_Value(rootTrack,"IP_TRACKNUMBER"),21)
    check(panel.status and reaper.CountMediaItems(0)==before,"Reject a Video drop on Sound")
    local rootVideo=reaper.GetMediaItemTrack(find_item(root_footage_id))
    panel:insert(footage,reaper.GetMediaTrackInfo_Value(rootVideo,"IP_TRACKNUMBER"),21)
    check(panel.status and reaper.CountMediaItems(0)==before,"Reject a drop into the hidden Root Video track")
    panel:insert(footage,0,21)
    local placed=reaper.GetSelectedMediaItem(0,0)
    check(not panel.status and reaper.CountMediaItems(0)==before+1 and placed and
          owner(placed)==inner and near(reaper.GetMediaItemInfo_Value(placed,"D_POSITION"),21) and
          #members(inner)==3,"Footage targets an item and a Video track in the active composition")
    gfx.quit()
    switch("@root")
    check(reaper.Undo_CanUndo2(0)=="Insert Project footage" and reaper.Undo_DoUndo2(0)~=0 and
          reaper.CountMediaItems(0)==before,"Root Undo removes the composition footage in one step")
    check_audio_state(find_item(untouched_id),original_untouched,"Sound after nested edit, Save, reopen and Undo/Redo")
    report.passed=true
    return true
  end
end
local function finish(ok,err)
if not ok then report.error=err end
local file=assert(io.open(report_path,"wb")); file:write(json(report),"\n"); file:close()
-- Reopening the RPP can replace its ReaProject*. Never reselect a stale
-- pointer or save other native tabs as a side effect of test cleanup.
if not owns_project or not single_test_project() then return end
reaper.Main_SaveProjectEx(0,project_path,8)
reaper.Main_OnCommand(40004,0)

end
reaper.defer(function()
local ok,poll=xpcall(test,debug.traceback)
if not ok then finish(false,poll) else
  local function tick()
    local success,done=xpcall(poll,debug.traceback)
    if not success or done then finish(success,done) else reaper.defer(tick) end
  end
  reaper.defer(tick)
end
end)
