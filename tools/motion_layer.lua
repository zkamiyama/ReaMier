-- SPDX-License-Identifier: GPL-3.0-or-later
-- Prepare an editable generator before the host begins its insert transaction.
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local video=assert(loadfile(directory.."video_stack.lua"))()
local M={}
local generators={text="readout",ellipse="ellipse",rectangle="shape_fill",polygon="shape_fill",stroke="shape_stroke"}
function M.make(kind,id,caption)
  local name="reamier."..assert(generators[kind],"Unknown graphic")
  local defs=assert(loadfile(directory.."point_effects.lua"))()
  local def
  for _,d in ipairs(defs) do if d.plugin==name then def=d break end end
  local e=video.new(assert(def,"Generator not installed"),id())
  if kind=="text" then
    e.caption=assert(caption,"Text is missing")
    e.params.origin_x.base=.12
    e.params.origin_y.base=.42
    e.params.height_px.base=96
  elseif kind=="rectangle" then
    e.path={}
    for j,v in ipairs({{-1,-1},{1,-1},{1,1},{-1,1}}) do
      e.path[j]={id=id(),v[1],v[2],0,0,0,0}
    end
  elseif kind=="ellipse" then
    e.params.style.base=1
  end
  return video.encode({e})
end
if ...=="module" then return M end

local r=reaper
local section="ReaMier.Motion"
local kind=r.GetExtState(section,"request")
if not generators[kind] then return end
-- This helper must not create a second REAPER undo point.
r.defer(function() end)
local function prepare()
  local caption
  if kind=="text" then
    local ok,text=r.GetUserInputs("Text Layer",1,"Text,extrawidth=360","ReaMier")
    if not ok or text=="" then return end
    local raster=assert(loadfile(directory.."caption_mask.lua"))()
    gfx.init("ReaMier Text",1,1,0,-32000,-32000)
    local success,mask=pcall(raster,gfx,text,"Arial")
    gfx.quit()
    if not success then error(mask) end
    caption=mask
  end
  r.SetExtState(section,"result",M.make(kind,function() return r.genGuid("") end,caption),false)
end
local ok,err=pcall(prepare)
if not ok then r.ShowMessageBox(tostring(err),"ReaMier",0) end
