-- SPDX-License-Identifier: Unlicense
-- Native split-copy-off recovery: the surviving left curve is truncated, so
-- recover the full pre-edit native envelope before rebasing its time coordinate.
local run_id = assert(os.getenv("REAMIER_TEST_RUN_ID"))
local report_path = assert(os.getenv("REAMIER_TEST_REPORT"))
local project_path = assert(os.getenv("REAMIER_TEST_PROJECT"))
local fixture = assert(os.getenv("REAMIER_TEST_AUDIO"))
local report = {run_id=run_id, passed=false, checks={}, cases={}, reaper_version=reaper.GetAppVersion()}
local preference
local function check(value, name)
  local progress=io.open(report_path..".progress","ab")
  if progress then progress:write(name,"\n"); progress:close() end
  if not value then error(name, 2) end
  report.checks[#report.checks+1] = name
end
local function json(value)
  if type(value)=="string" then
    return '"'..value:gsub('[%z\1-\31\\"]',function(c)
      if c=='"' then return '\\"' elseif c=='\\' then return '\\\\' end
      return string.format('\\u%04x', string.byte(c))
    end)..'"'
  elseif type(value)=="boolean" or type(value)=="number" then return tostring(value)
  elseif type(value)~="table" then return "null" end
  local keys, array = {}, true
  for key in pairs(value) do keys[#keys+1]=key; if type(key)~="number" then array=false end end
  table.sort(keys)
  local fields={}
  for _, key in ipairs(keys) do fields[#fields+1]=(array and "" or json(key)..":")..json(value[key]) end
  return (array and "[" or "{")..table.concat(fields,",")..(array and "]" or "}")
end
local function points(envelope)
  local result={}
  for i=0,reaper.CountEnvelopePoints(envelope)-1 do
    local ok,time,value,shape,tension,selected=reaper.GetEnvelopePoint(envelope,i)
    assert(ok)
    result[#result+1]={time=time,value=value,shape=shape,tension=tension,selected=selected}
  end
  return result
end
local function evaluate(envelope,time)
  local _,value=reaper.Envelope_Evaluate(envelope,time,48000,1)
  return value
end
local function test()
  report.split_actions={}
  for command=1,65535 do
    local name=reaper.kbd_getTextFromCmd(command,0)
    if name and name:lower():find("split",1,true) and name:lower():find("item",1,true) then
      report.split_actions[#report.split_actions+1]={id=command,name=name}
    end
  end
  local found,value=reaper.get_config_var_string("relativeedges")
  check(found and tonumber(value),"Native split-copy preference is readable")
  preference=value
  check(reaper.set_config_var_string("relativeedges",tostring(tonumber(value)|8),0)==1,
        "Native split-copy preference disabled in memory")
  for _,rate in ipairs({1,2,.5}) do
    for _,offset in ipairs({0,.5}) do
      reaper.Main_OnCommand(40023,0)
      reaper.InsertTrackAtIndex(0,false)
      local track=reaper.GetTrack(0,0)
      local item=reaper.AddMediaItemToTrack(track)
      reaper.SetMediaItemInfo_Value(item,"D_POSITION",2)
      reaper.SetMediaItemInfo_Value(item,"D_LENGTH",2)
      local take=reaper.AddTakeToMediaItem(item)
      assert(reaper.SetMediaItemTake_Source(take,assert(reaper.PCM_Source_CreateFromFile(fixture))))
      reaper.SetMediaItemTakeInfo_Value(take,"D_PLAYRATE",rate)
      reaper.SetMediaItemTakeInfo_Value(take,"D_STARTOFFS",offset)
      local fx=reaper.TakeFX_AddByName(take,"JS: ReaMier Opacity",-1)
      check(fx>=0,"ReaMier native JSFX exists")
      local envelope=assert(reaper.TakeFX_GetEnvelope(take,fx,0,true))
      reaper.DeleteEnvelopePointRange(envelope,-1000,1000)
      for _,point in ipairs({{0,.2,5,.63},{.9,.8,3,0},{2,.3,5,-.4},{4,.75,0,0}}) do
        assert(reaper.InsertEnvelopePoint(envelope,point[1],point[2],point[3],point[4],false,true))
      end
      reaper.Envelope_SortPoints(envelope)
      local ok,snapshot=reaper.GetEnvelopeStateChunk(envelope,"",false); assert(ok)
      local entry={rate=rate,offset=offset,before_points=points(envelope),samples={},left_samples={}}
      for _,time in ipairs({2.0,2.13,2.41,2.77,2.99}) do
        entry.left_samples[#entry.left_samples+1]={time=time,expected=evaluate(envelope,(time-2)*rate)}
      end
      for _,time in ipairs({3.0,3.13,3.41,3.77,3.99}) do
        entry.samples[#entry.samples+1]={time=time,expected=evaluate(envelope,(time-2)*rate)}
      end
      local right=assert(reaper.SplitMediaItem(item,3))
      local right_take=assert(reaper.GetActiveTake(right))
      check(reaper.TakeFX_GetCount(right_take)==0,"Disabled native split-copy leaves the child without FX")
      entry.left_after_split=points(envelope)
      for _,sample in ipairs(entry.left_samples) do sample.after_split=evaluate(envelope,(sample.time-2)*rate) end
      reaper.TakeFX_CopyToTake(take,fx,right_take,0,false)
      check(reaper.TakeFX_GetCount(right_take)==1,"Native CopyToTake copies the parameter FX")
      local copied=assert(reaper.TakeFX_GetEnvelope(right_take,0,0,false))
      entry.copied_points=points(copied)
      for _,sample in ipairs(entry.samples) do sample.copy_only=evaluate(copied,(sample.time-3)*rate) end
      check(reaper.SetEnvelopeStateChunk(copied,snapshot,false),"Full pre-edit native envelope state is restored")
      for i=0,reaper.CountEnvelopePoints(copied)-1 do
        local valid,time,val,shape,tension,selected=reaper.GetEnvelopePoint(copied,i); assert(valid)
        check(reaper.SetEnvelopePoint(copied,i,time-rate,val,shape,tension,selected,true),
              "Native curve point rebased without changing shape or tension")
      end
      reaper.Envelope_SortPoints(copied)
      entry.restored_points=points(copied)
      for _,sample in ipairs(entry.samples) do
        sample.restored=evaluate(copied,(sample.time-3)*rate)
        check(math.abs(sample.restored-sample.expected)<1e-7,
              "Restored native Bezier curve matches before split at rate "..rate.." offset "..offset.." time "..sample.time)
      end
      report.cases[#report.cases+1]=entry
      reaper.Main_SaveProjectEx(0,project_path..".rate_"..rate.."_offset_"..offset..".rpp",8)
    end
  end
  report.passed=true
end
local ok,err=xpcall(test,debug.traceback)
if not ok then report.error=err end
if preference then
  report.preference_restored=reaper.set_config_var_string("relativeedges",preference,0)==1
  if not report.preference_restored then report.passed=false end
end
local file=assert(io.open(report_path,"wb")); file:write(json(report),"\n"); file:close()
reaper.Main_SaveProjectEx(0,project_path,8)
reaper.Main_OnCommand(40004,0)
