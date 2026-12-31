-- @description ReaMier Easing
-- SPDX-License-Identifier: GPL-3.0-or-later
-- A separate ReaScript owns this gfx window and all gesture state. Use the
-- inspector's host adapter so both panels validate the same owner and Undo.
local section="ReaMier.UI"
if reaper.GetExtState(section,"running.easing")=="1" or reaper.GetExtState(section,"mode")=="Audio" then return end
-- Ask REAPER to ignore a second invocation before it prompts to terminate
-- the live script. Keep the guard above for direct Lua entry points.
if reaper.set_action_options then reaper.set_action_options(2) end
local dir=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
return assert(loadfile(dir.."effect_controls.lua"))("easing")
