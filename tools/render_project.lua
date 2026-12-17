-- SPDX-License-Identifier: GPL-3.0-or-later
-- Used only by render_project.py in its private REAPER instance.
local expected=os.getenv("REAMIER_CLI_RPP")
local output=os.getenv("REAMIER_CLI_OUTPUT")
local status=os.getenv("REAMIER_CLI_STATUS")
if not expected or not status or not output then return end
local function normalize(path)
  if package.config:sub(1,1)=="\\" then return path:gsub("\\","/"):lower() end
  return path
end
local function render()
  local project,path=reaper.EnumProjects(-1,"")
  assert(project and normalize(path)==normalize(expected),"unexpected active project")
  assert(reaper.ReaMier_PrepareProject and reaper.ReaMier_GetLastError,"ReaMier unavailable")
  if not reaper.ReaMier_PrepareProject(project) then error(reaper.ReaMier_GetLastError(project)) end
  local ok,targets=reaper.GetSetProjectInfo_String(project,"RENDER_TARGETS","",false)
  assert(ok and normalize(targets)==normalize(output),"expected one matching output")
  local file=io.open(output,"rb")
  if file then file:close() error("output exists") end
  reaper.Main_OnCommand(41824,0)
  local err=reaper.ReaMier_GetLastError(project)
  assert(err=="",err)
end
local success,message=pcall(render)
local report=assert(io.open(status,"wb"))
report:write(success and "OK" or tostring(message))
report:close()
reaper.Main_OnCommand(40004,0)
