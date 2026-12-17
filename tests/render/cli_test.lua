-- SPDX-License-Identifier: GPL-3.0-or-later
local calls,env,files,ready,err,project,targets
local original=os.getenv
os.getenv=function(k) return env[k] end
reaper={
  EnumProjects=function() return 1,project end,
  GetSetProjectInfo_String=function(_,key) assert(key=="RENDER_TARGETS") return true,targets end,
  ReaMier_PrepareProject=function() calls.prepare=true return ready end,
  ReaMier_GetLastError=function() return err end,
  Main_OnCommand=function(id)
    if id==41824 then assert(calls.prepare) calls.render=true
    elseif id==40004 then calls.quit=true else error("unexpected command") end
  end,
}
local open=io.open
io.open=function(path,mode)
  if mode=="wb" then
    assert(path=="status")
    return {write=function(_,s) calls.status=s end, close=function() end}
  end
  if files[path] then return {close=function() end} end
end
local function test(path,expected,available,errorText,exists)
  env={REAMIER_CLI_RPP="test.rpp",REAMIER_CLI_STATUS="status",REAMIER_CLI_OUTPUT="test.mp4"}
  calls={}; files={["test.mp4"]=exists}; ready=available; err=errorText
  project=path; targets=expected
  dofile("tools/render_project.lua")
  return calls
end
assert(not test("other.rpp","test.mp4",true,"").render)
assert(not test("test.rpp","unexpected.mp4",true,"").render)
assert(not test("test.rpp","test.mp4",false,"missing").render)
assert(not test("test.rpp","test.mp4",true,"",true).render)
assert(test("test.rpp","test.mp4",true,"").status=="OK")
assert(calls.render and calls.quit)
io.open=open
os.getenv=original
