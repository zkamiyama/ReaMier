-- @description ReaMier Settings
-- SPDX-License-Identifier: GPL-3.0-or-later
-- Effect Controls owns native action drafts when available. The same editor
-- runs separately if that panel is closed, hidden, or absent in Audio.
local mode,editor=...
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local r=reaper
local api=r and r.ReaMier_InlineSettings
local standalone=api and r.get_action_context and
  (select(2,r.get_action_context()) or ""):match("[/\\]inline_settings%.lua$")~=nil
local owner=standalone and "inspector" or "controls"
editor=editor or assert(loadfile(directory.."inline_editor.lua"))()
local M={}
local token,state

local function open(wire)
  local title,rows=wire:match("^([^\n]+)\n(.+)$")
  if not title then return end
  local fields={}
  for line in rows:gmatch("[^\n]+") do
    local args={}
    for value in (line.."\t"):gmatch("([^\t]*)\t") do args[#args+1]=value end
    local label,value,kind=table.unpack(args,1,3)
    local f={label=label,value=value,limit=4095}
    if kind=="int" or kind=="number" or kind=="auto" then
      f.step,f.min,f.max=tonumber(args[4]),tonumber(args[5]),tonumber(args[6])
      f.integer=kind~="number"
      if kind=="auto" then f.allowText,f.dragBase=true,tonumber(args[7]) end
    elseif kind=="choice" or kind=="index" then
      f.choiceText=kind=="choice"
      f.choices={table.unpack(args,4)}
    elseif kind=="file" then f.browse=label
    elseif kind=="hex" then f.hex=true end
    fields[#fields+1]=f
  end
  if #fields>0 then return editor.open(title,fields,16,36) end
end

function M.close()
  if token and api then api("cancel",token,"") end
  state,token=nil,nil
end
function M.draw(g,key,unicode,click,palette)
  if not api then return false end
  local pending=api("poll",owner,"")
  if pending=="" then state,token=nil,nil return false end
  if pending~=token then
    local flags=g.getchar(65537)
    if not standalone and flags and flags>0 and flags&1~=0 and flags&4==0 then
      api("detach",pending,"")
      return false
    end
    state,token=open(api("open",pending,"")),pending
    if not state then M.close() return false end
    click=false
  end
  local done,values=editor.draw(state,g,key,unicode,click,palette)
  if done then
    if not values then M.close()
    else
      local message=api("apply",token,table.concat(values,"\n"))
      if message=="" then state,token=nil,nil
      else state.error=message end
    end
  end
  return true
end

if standalone and api("poll",owner,"")~="" then
  local theme=assert(loadfile(directory.."ui_theme_tokens.lua"))()
  local scale=assert(loadfile(directory.."effect_panel_scale.lua"))()
  local w,h=scale.prepare(gfx,r,448,220)
  gfx.init("ReaMier Settings",w,h,0)
  local g,refresh=scale.new(gfx,r,false)
  local down=false
  r.atexit(function() M.close() gfx.quit() end)
  local function loop()
    local key,unicode=g.getchar()
    if key<0 then return end
    if refresh() then g.setfont(1,"Arial",14) end
    local face=theme.read(r)
    local rgb=face.surface_panel
    g.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
    g.rect(0,0,g.w,g.h)
    local held=g.mouse_cap&1~=0
    if not M.draw(g,key,unicode,held and not down,face) or not token then return end
    down=held
    g.update()
    r.defer(loop)
  end
  loop()
end
return M
