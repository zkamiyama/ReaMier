-- SPDX-License-Identifier: GPL-3.0-or-later
-- Same gfx renderer as caption_mask. Slot 1 is panel text and 2 is the mask.
local M={}
local dir=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local editor=assert(loadfile(dir.."inline_editor.lua"))()
local section="ReaMier.Fonts"
local function valid(s)
  return type(s)=="string" and #s<=256 and s:find("%S") and not s:find("%c") and utf8.len(s)
end
local function trim(s) return (s:match("^%s*(.-)%s*$")) end
local function fold(s)
  -- Match full-width ASCII (e.g. ＭＳ) and ideographic spaces in Japanese names.
  return (s:gsub("　"," "):gsub("\239[\188\189][\128-\191]",function(c)
    local n=utf8.codepoint(c)
    if n>=0xff01 and n<=0xff5e then return string.char(n-0xfee0) end
    return c
  end)):lower()
end
local function read(host,key)
  local list={}
  local value=host.GetExtState and host.GetExtState(section,key) or ""
  for item in value:gmatch("[^|]+") do
    local name=item:gsub("%%7C","|"):gsub("%%25","%%")
    if valid(name) then list[#list+1]=name end
  end
  return list
end
local function write(host,key,list)
  if not host.SetExtState then return end
  local values={}
  for j,name in ipairs(list) do values[j]=name:gsub("%%","%%25"):gsub("|","%%7C") end
  host.SetExtState(section,key,table.concat(values,"|"),true)
end
-- Only called by the owner after a successful project edit.
function M.used(host,name)
  if not valid(name) then return end
  local list={name}
  for _,old in ipairs(read(host,"recent")) do
    if #list<12 and fold(old)~=fold(name) then list[#list+1]=old end
  end
  write(host,"recent",list)
end

local function filter(s,keep)
  local previous=keep and s.matches[s.active] or s.query=="" and s.current
  local matches,words={},{}
  for word in fold(s.query):gmatch("%S+") do words[#words+1]=word end
  local function match(key)
    for _,word in ipairs(words) do if not key:find(word,1,true) then return false end end
    return true
  end
  s.active=1
  for _,key in ipairs(s.tab=="Recent" and s.recent or s.keys) do
    local name=s.names[key]
    if name and (s.tab~="Starred" or s.starred[key]) and match(key) then
      matches[#matches+1]=name
      if previous==name or key==s.exact then s.active=#matches end
    end
  end
  s.matches,s.dragOffset=matches,nil
  if not keep then s.offset=0 end
  s.reveal=true
end

-- Reuse folded keys between openings. Only the latest system snapshot is kept.
local snapshot={}
local function poll(s,refresh)
  local ok,raw=pcall(s.host.ReaMier_FontFamilies,refresh and 1 or 0)
  s.pending=ok and raw==""
  if s.pending then return end
  if not ok or type(raw)~="string" or raw:sub(1,2)~="1\n" then
    s.unavailable=true
    return
  end
  if snapshot.raw==raw then
    s.keys,s.names,s.unavailable=snapshot.keys,snapshot.names,false
    filter(s,#s.matches>0)
    return
  end
  local keys,names={},{}
  for name in raw:sub(3):gmatch("[^\n]+") do
    if valid(name) and name:sub(1,1)~="@" then
      local key=fold(name)
      if not names[key] then keys[#keys+1]=key names[key]=name end
    end
  end
  table.sort(keys)
  snapshot={raw=raw,keys=keys,names=names}
  s.keys,s.names,s.unavailable=keys,names,false
  filter(s,#s.matches>0)
end

function M.open(host,font,text)
  local sample=text:gsub("%s+"," ")
  sample=sample:sub(1,(utf8.offset(sample,81) or #sample+1)-1)
  local s={host=host,current=font,sample=sample:find("%S") and sample or "Aa あいう 123",
    cursor=0,anchor=0,field={value="",limit=256},query="",tab="All",active=1,offset=0,keys={},names={},matches={},slots={},starred={},recent={}}
  for _,name in ipairs(read(host,"starred")) do s.starred[fold(name)]=name end
  for j,name in ipairs(read(host,"recent")) do s.recent[j]=fold(name) end
  poll(s,false)
  return s
end

local function toggleStar(s,name)
  local key=fold(name)
  s.starred[key]=not s.starred[key] and name or nil
  local list={}
  for _,saved in pairs(s.starred) do list[#list+1]=saved end
  table.sort(list)
  write(s.host,"starred",list)
  if s.tab=="Starred" then filter(s,true) end
end

local function input(s,key,unicode,cap)
  editor.keypress(s,s.field,key,unicode,cap)
  if s.query~=s.field.value then
    s.query,s.exact=s.field.value,fold(trim(s.field.value))
    filter(s,false)
  end
end

function M.draw(s,g,key,unicode,click,ink,palette)
  local w,h,mx,my=g.w,g.h,g.mouse_x,g.mouse_y
  local wheel=g.mouse_wheel or 0
  g.mouse_wheel=0
  g.setfont(1)
  if key==27 or (click and (mx<0 or my<0 or mx>=w or my>=h)) then return true end
  if s.pending then poll(s,false) end
  local first=s.error and 104 or 82
  local pitch=math.max(43,(h-first)//14)
  local rows=math.max(0,math.min(14,(h-first)//pitch))
  local function hit(x,y,width,height) return mx>=x and my>=y and mx<x+width and my<y+height end
  local function box(x,y,width,height,role,fill)
    if width<=0 or height<=0 then return end
    ink(role) g.rect(x,y,width,height,fill or 1)
  end
  local function label(x,y,right,height,text,role,face)
    if right<=x then return end
    ink(role or "text_primary",face)
    g.x,g.y=x,y
    g.drawstr(text,4,right,y+height)
  end
  local function button(x,y,width,text,selected)
    local hover=hit(x,y,width,22)
    local face=selected and palette.selected or hover and palette.hover
    box(x,y,width,22,selected and "state_selected" or hover and "state_hover" or "surface_input")
    label(x+5,y,x+width-3,22,text,selected and "accent_action" or "text_primary",face)
    return click and hover
  end

  if key==30064 or key==1685026670 then
    s.active=math.max(1,math.min(#s.matches,s.active+(key==30064 and -1 or 1)))
    s.reveal=true
  elseif key~=13 then input(s,key,unicode,g.mouse_cap or 0) end
  box(0,0,w,h,"surface_panel")
  local missing=not s.pending and not s.unavailable and not s.names[fold(s.current)]
  label(8,2,w-124,23,(missing and "Missing  " or "Font  ")..s.current,missing and "status_warning" or "text_primary")
  if button(w-119,3,61,"Refresh") and not s.pending then poll(s,true) end
  if button(w-55,3,51,"Close") then return true end

  if s.error then label(8,80,w-5,21,s.error,"status_error") end
  local typed=trim(s.query)
  local right=typed~="" and w-53 or w-4
  local selected=s.cursor~=s.anchor
  box(4,30,right-4,23,selected and "state_selected" or "surface_input")
  box(4,30,right-4,23,"state_focus",0)
  local start=0
  local function width(a,b) return g.measurestr(s.query:sub(a+1,b)) end
  if g.measurestr and right>18 then
    while start<s.cursor and width(start,s.cursor)>right-18 do
      start=(utf8.offset(s.query,2,start+1) or #s.query+1)-1
    end
    if click and hit(4,30,right-4,23) then
      local at=start
      while at<#s.query do
        local nextAt=(utf8.offset(s.query,2,at+1) or #s.query+1)-1
        if width(start,nextAt)>mx-9 then break end
        at=nextAt
      end
      s.anchor,s.cursor=at,at
    end
    if not selected then box(9+width(start,s.cursor),34,1,15,"state_focus") end
  end
  label(9,30,right-5,23,s.query=="" and "Find or type a family..." or s.query:sub(start+1),
    s.query=="" and "text_secondary" or "text_primary",selected and palette.selected)
  if typed~="" and button(right+3,30,46,"Use") then return true,typed end
  if key==13 then
    local match=s.matches[s.active]
    if typed~="" and (not match or g.mouse_cap&(4|32)~=0) then return true,typed end
    if match then return true,match end
  end

  local x=4
  for j,tab in ipairs({"All","Starred","Recent"}) do
    local width=({35,64,59})[j]
    if button(x,56,width,tab,s.tab==tab) then s.tab=tab filter(s,false) end
    x=x+width+3
  end
  label(x+3,56,w-4,22,s.pending and "Scanning..." or tostring(#s.matches),"text_secondary")
  local count=#s.matches
  if count==0 then
    local help=s.unavailable and "Type a family name above" or s.pending and "Scanning system fonts..."
      or typed~="" and "No match. Use to enter this name."
      or s.tab=="Starred" and "Click ☆ next to a font to save it" or "No fonts here yet"
    label(8,first,w-4,25,help,"text_secondary")
    return false
  end
  if rows==0 then return false end
  if s.reveal or s.rows~=rows then
    s.offset=math.max(s.active-rows,math.min(s.offset,s.active-1))
    s.reveal,s.rows=false,rows
  end
  s.offset=math.max(0,math.min(count-rows,s.offset-math.floor(wheel/120+.5)*3))
  if count>rows then
    local length=rows*pitch
    local thumb=math.max(8,length*rows//count)
    local span=length-thumb
    local top=first+span*s.offset//(count-rows)
    if click and hit(w-10,first,10,length) then
      s.dragOffset=(my>=top and my<top+thumb) and my-top or thumb/2
    end
    if s.dragOffset then
      local fraction=math.max(0,math.min(1,(my-first-s.dragOffset)/span))
      s.offset=math.floor(fraction*(count-rows)+.5)
      if g.mouse_cap&1==0 then s.dragOffset=nil end
    end
    box(w-6,first,3,length,"line_divider")
    box(w-6,first+(length-thumb)*s.offset//(count-rows),3,thumb,"line_control")
  end
  s.active=math.max(s.offset+1,math.min(s.active,s.offset+rows))
  -- Absolute index keeps existing slots when scrolling. At most two font
  -- creations per defer cycle, even for thousands of installed families.
  local budget=2
  for j=1,math.min(rows,count-s.offset) do
    local n,y=s.offset+j,first+(j-1)*pitch
    local name=s.matches[n]
    local starred=s.starred[fold(name)]
    local hover,selected=hit(4,y,w-14,pitch),n==s.active
    local face=selected and palette.selected or hover and palette.hover
    if hover and click then
      if mx<29 then toggleStar(s,name) return false end
      return true,name
    end
    if selected or hover then box(4,y,w-14,pitch-1,selected and "state_selected" or "state_hover") end
    label(8,y,28,pitch,starred and "★" or "☆",starred and "accent_action" or "text_secondary",face)
    label(30,y,w-12,19,name,name==s.current and "accent_action" or "text_secondary",face)
    local slot=3+(n-1)%14
    if s.slots[slot]~=name and budget>0 then
      g.setfont(slot,name,19)
      s.slots[slot],budget=name,budget-1
    end
    if s.slots[slot]==name then
      g.setfont(slot)
      label(30,y+18,w-12,pitch-19,s.sample,"text_primary",face)
      g.setfont(1)
    end
    box(4,y+pitch-1,w-14,1,"line_divider")
  end
  return false
end
return M
