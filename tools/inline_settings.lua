-- @description ReaMier Settings
-- SPDX-License-Identifier: GPL-3.0-or-later
-- Effect Controls owns native action drafts when available. The same editor
-- runs separately if that panel is closed, hidden, or absent in Audio.
local _,editor=...
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local r=reaper
local api=r and r.ReaMier_InlineSettings
local standalone=api and r.get_action_context and
  (select(2,r.get_action_context()) or ""):match("[/\\]inline_settings%.lua$")~=nil
local owner=standalone and "inspector" or "controls"
editor=editor or assert(loadfile(directory.."inline_editor.lua"))()
local M={}
local token,state,composition

-- Keep the host format as one RGB value and one registered service index.
-- The extra rows are view state only, including during an invalid draft.
local function solidFields(s)
  for i,name in ipairs({"Red","Green","Blue"}) do
    s.fields[i+1]={label=name,value="0",step=1,min=0,max=255,integer=true}
  end
  local hex=s.fields[1]
  local previous
  local function channels()
    return s.fields[2].value..","..s.fields[3].value..","..s.fields[4].value
  end
  local function refresh()
    local rgb=hex.value:match("^#?(%x%x%x%x%x%x)$")
    if rgb then
      for i=1,3 do s.fields[i+1].value=tostring(tonumber(rgb:sub(2*i-1,2*i),16)) end
    end
    previous=channels()
  end
  refresh()
  s.sync=function()
    if s.index==1 then refresh() return end
    local current=channels()
    if current==previous then return end
    previous=current
    local rgb=0
    for i=2,4 do
      local n=math.tointeger(s.fields[i].value)
      if not n or n<0 or n>255 then return end
      rgb=rgb*256+n
    end
    hex.value=("%06X"):format(rgb)
  end
  s.result=function() return {hex.value} end
end

local function searchFields(s)
  local index=s.fields[1]
  local all=index.choices
  local query={label="Search",value="",limit=128}
  local selected={label=index.label,choices=all,choiceText=true,
    value=all[(tonumber(index.value) or -1)+1] or ""}
  s.fields={query,selected}
  s.cursor,s.anchor=0,0
  local previous=""
  s.sync=function()
    local terms=query.value:lower()
    if terms==previous then return end
    previous=terms
    local choices={}
    for _,name in ipairs(all) do
      local key=name:lower()
      local match=true
      for word in terms:gmatch("%S+") do
        if not key:find(word,1,true) then match=false break end
      end
      if match then choices[#choices+1]=name end
    end
    selected.label=index.label.." ("..#choices..")"
    selected.choices=#choices>0 and choices or nil
    selected.value=choices[1] or ""
  end
  s.result=function()
    for id,name in ipairs(all) do
      if selected.value==name then return {tostring(id-1)} end
    end
    s.error="Select a matching filter"
  end
end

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
      if kind=="int" then f.hint=args[7] end
    elseif kind=="choice" or kind=="index" then
      f.choiceText=kind=="choice"
      f.choices={}
      for i=4,#args do f.choices[i-3]=args[i] end
    elseif kind=="file" then f.browse=label
    elseif kind=="hex" then f.hex=true end
    fields[#fields+1]=f
  end
  if #fields==0 then return end
  if title:match("^Composition settings\t") then
    composition=composition or assert(loadfile(directory.."composition_settings.lua"))()
    return composition.open(title,fields,editor)
  end
  local s=editor.open(title,fields,16,36)
  if #fields==1 then
    local f=fields[1]
    if f.hex then solidFields(s)
    elseif f.choices and not f.choiceText and #f.choices>12 then searchFields(s) end
  end
  return s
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
  if not standalone and palette.surface_panel then
    local rgb=palette.surface_panel
    g.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
    g.rect(0,0,g.w,g.h)
  end
  local done,values
  if state.composition then done,values=composition.draw(state,g,key,unicode,click,palette,api,token)
  else done,values=editor.draw(state,g,key,unicode,click,palette) end
  if state.sync then state.sync() end
  if done then
    if not values then M.close()
    else
      if state.result then
        values=state.result()
        if not values then return true end
      end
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
  local height
  local function resize(id)
    local wire=api("open",id,"")
    local big=wire:match("^Composition settings\t")~=nil
    local _,rows=wire:gsub("\n","")
    local target=big and 348 or rows>=7 and 246 or 220
    if height==target then return end
    if height~=nil then gfx.quit() end
    height=target
    local w,h=scale.prepare(gfx,r,big and 492 or 448,height)
    gfx.init(big and "ReaMier Project & Composition Settings" or "ReaMier Settings",w,h,0)
  end
  resize(api("poll",owner,""))
  local g,refresh=scale.new(gfx,r,false)
  local down=false
  r.atexit(function() M.close() gfx.quit() end)
  local function loop()
    local id=api("poll",owner,"")
    if id=="" then return end
    if id~=token then resize(id) end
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
