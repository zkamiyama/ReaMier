-- @description ReaMier Command Log
-- SPDX-License-Identifier: GPL-3.0-or-later
local r=reaper
local directory=debug.getinfo(1,"S").source:sub(2):match("^(.*[/\\])") or ""
local theme=assert(loadfile(directory.."ui_theme_tokens.lua"))()
local M={}
local limit,maxWire,maxCopy=384,65535,65535
local rank={trace=1,info=2,warning=3,error=4}
local levels={"All","Info+","Warn+","Errors"}
local label={trace="Trace",info="Info",warning="Warn",error="Error"}
local section="ReaMier.UI"

function M.new()
  return {rows={},last=0,missing=0,nextRead=-1,paused=false,follow=true,level=1,left=false}
end
function M.feed(state,wire)
  if type(wire)~="string" or #wire>maxWire then return 0 end
  local n=0
  for line in wire:gmatch("([^\n]+)") do
    local seq,elapsed,level,area,event,detail=line:match("^(%d+)\t(%d+)\t([%a]+)\t([^\t]+)\t([^\t]+)\t([^\t]*)$")
    seq,elapsed=math.tointeger(seq),math.tointeger(elapsed)
    if seq and seq>state.last and seq<=2147483647 and elapsed and elapsed>=0 and rank[level]
        and #area<=32 and #event<=64 and #detail<=384 and not (area..event..detail):find("%c") then
      if state.last>0 then state.missing=state.missing+seq-state.last-1 end
      state.last=seq
      state.rows[#state.rows+1]={seq=seq,elapsed=elapsed,level=level,area=area,event=event,detail=detail}
      n=n+1
    end
  end
  local excess=#state.rows-limit
  if excess>0 then
    local remaining=#state.rows-excess
    table.move(state.rows,excess+1,#state.rows,1)
    for i=#state.rows,remaining+1,-1 do state.rows[i]=nil end
  end
  return n
end
function M.visible(state)
  local rows={}
  for _,row in ipairs(state.rows) do
    if rank[row.level]>=state.level then rows[#rows+1]=row end
  end
  return rows
end
local function when(ms)
  return ("%d:%02d.%03d"):format(ms//60000,(ms//1000)%60,ms%1000)
end
local function message(row)
  return row.area.." / "..row.event..(row.detail~="" and ": "..row.detail or "")
end
function M.copy(state)
  local rows=M.visible(state)
  local parts,len={},0
  for i=#rows,1,-1 do
    local row=rows[i]
    local line=("%d\t%s\t%s\t%s\n"):format(row.seq,when(row.elapsed),label[row.level],message(row))
    if len+#line>maxCopy then break end
    parts[#parts+1],len=line,len+#line
  end
  local out={}
  for i=#parts,1,-1 do out[#out+1]=parts[i] end
  return table.concat(out)
end
local function mode()
  local value=r.GetExtState(section,"mode")
  return value~="" and value or "Video"
end
local function hidden(name) return "layout2."..name..".log.hidden" end
local function slotOf(name) return tonumber(r.GetExtState(section,name..".slot")) or 0 end
local function custom(slot)
  return slot and slot>=1 and slot<=3
end
local function latest(rows,slots) return math.max(1,#rows-slots+1) end
local function viewport(state,rows,slots)
  local last=latest(rows,slots)
  if state.follow then return last end
  for i,row in ipairs(rows) do if row.seq>=(state.anchor or 0) then return math.min(i,last) end end
  return last
end
local function poll(state,now)
  if state.paused or now<state.nextRead or not r.ReaMier_ReadCommandLog then return end
  state.nextRead=now+.20
  local ok,data=pcall(r.ReaMier_ReadCommandLog,state.last)
  state.readFailed=not ok or type(data)~="string"
  if not state.readFailed then M.feed(state,data) end
end
local function copy(state,now)
  local data=M.copy(state)
  if data=="" then state.note="No matching messages"
  elseif r.ReaMier_CopyCommandLogText then
    local ok,done=pcall(r.ReaMier_CopyCommandLogText,data)
    state.note=ok and done and "Copied filtered messages" or "Clipboard unavailable"
  elseif r.CF_SetClipboard then
    local ok=pcall(r.CF_SetClipboard,data)
    state.note=ok and "Copied filtered messages" or "Clipboard unavailable"
  else state.note="Clipboard unavailable" end
  state.noteUntil=now+3
end

function M.start(run)
  local state=M.new()
  if not run then return state end
  if r.GetExtState(section,"running.log")=="1" or mode()=="Audio" then return end
  local modeName=mode()
  local priorSlot=slotOf(modeName)
  local open,scaling=assert(loadfile(directory.."workspace.lua"))("layout")
  local panelVisible,savePanel=open("log","ReaMier Command Log",520,154)
  local gfx,refreshScale=scaling.new(gfx,r,false)
  r.SetExtState(section,"running.log","1",false)
  r.SetExtState(section,"log","1",false)
  r.SetExtState(section,hidden(modeName),"0",true)
  r.atexit(function()
    r.SetExtState(section,"running.log","",false)
    r.SetExtState(section,"log","",false)
    savePanel()
    gfx.quit()
  end)
  local function loop()
    local name=mode()
    local slot=slotOf(name)
    if name~=modeName and (name=="Audio" or r.GetExtState(section,hidden(name))=="1") then return end
    if (name~=modeName or slot~=priorSlot) and custom(slot) then return end
    if not panelVisible() then return end
    if refreshScale() then state.left=gfx.mouse_cap&1~=0 end
    modeName,priorSlot=name,slot
    local key=gfx.getchar()
    if key<0 then r.SetExtState(section,hidden(modeName),"1",true) return end
    local flags=gfx.getchar(65537)
    local focused=flags>=0 and (flags&7)==7
    local now=r.time_precise()
    poll(state,now)
    local colors=theme.read(r)
    local function ink(role,face)
      local c=(face or colors)[role]
      gfx.set((c>>16)/255,((c>>8)&255)/255,(c&255)/255,1)
    end
    local function text(value,x,y,right,bottom,role,face)
      if right<=x or bottom<=y then return end
      ink(role,face)
      gfx.x,gfx.y=x,y
      gfx.drawstr(value,0,right,bottom)
    end
    local w,h=gfx.w,gfx.h
    local header,rowH=25,17
    local footer=h>=65 and 17 or 0
    local slots=math.max(0,(h-header-footer)//rowH)
    local rows=M.visible(state)
    local left=gfx.mouse_cap&1~=0
    local click=left and not state.left
    state.left=left
    ink("surface_app") gfx.rect(0,0,w,h,1)
    ink("surface_raised") gfx.rect(0,0,w,header,1)
    ink("line_divider") gfx.line(0,header-1,w,header-1)
    gfx.setfont(1,"Arial",12)
    local function button(value,x,right,on)
      if right>w then return false end
      local hover=gfx.mouse_x>=x and gfx.mouse_x<right and gfx.mouse_y>=3 and gfx.mouse_y<header-2
      ink(on and "state_selected" or hover and "state_hover" or "surface_input")
      gfx.rect(x,3,right-x,header-5,1)
      text(value,x+5,6,right-2,header-2,on and "accent_action" or "text_primary",
           on and colors.selected or hover and colors.hover)
      return hover and click
    end
    if button(levels[state.level],4,44,state.level>1) then
      local menu={}
      for n,value in ipairs(levels) do menu[n]=(n==state.level and "!" or "")..value end
      gfx.x,gfx.y=4,header
      local n=gfx.showmenu(table.concat(menu,"|"))
      if levels[n] then state.level=n rows=M.visible(state) end
    end
    if button(state.paused and "Resume" or "Pause",48,100,state.paused) then
      state.paused=not state.paused
      if not state.paused then state.nextRead=now poll(state,now) rows=M.visible(state) end
    end
    if button("Copy",104,147,false) or (focused and key==3) then copy(state,now) end
    if button("Follow",151,202,state.follow) then state.follow=not state.follow end
    if w>=258 then
      local caption=state.paused and "PAUSED" or state.follow and "LIVE" or "HISTORY"
      text(caption,212,6,w-5,header-2,state.paused and "status_warning" or "text_secondary",colors.raised)
    end
    local at=viewport(state,rows,slots)
    if not state.follow and state.anchor==nil and rows[at] then state.anchor=rows[at].seq end
    local scroll=0
    if gfx.mouse_wheel~=0 then
      if gfx.mouse_y>=header then scroll=gfx.mouse_wheel>0 and -3 or 3 end
      gfx.mouse_wheel=0
    end
    if focused then
      if key==30064 then scroll=-1 elseif key==1685026670 then scroll=1
      elseif key==1752132965 then scroll=-#rows elseif key==6647396 then state.follow=true at=viewport(state,rows,slots) end
    end
    if scroll~=0 then
      at=math.max(1,math.min(latest(rows,slots),at+scroll))
      state.follow=at==latest(rows,slots) and scroll>0
      state.anchor=rows[at] and rows[at].seq or nil
    elseif state.follow then state.anchor=rows[at] and rows[at].seq or nil end
    if slots>0 then
      if not r.ReaMier_ReadCommandLog or state.readFailed or #rows==0 then
        local message=not r.ReaMier_ReadCommandLog and "Command Log unavailable in this extension" or
          state.readFailed and "Command Log read unavailable" or
          (#state.rows==0 and "No messages yet" or "No messages at this level")
        text(message,6,header+2,w-5,header+rowH,"text_secondary")
      end
      for i=at,math.min(#rows,at+slots-1) do
        local row=rows[i]
        local y=header+(i-at)*rowH
        ink(i%2==0 and "surface_panel" or colors.raised and "surface_input" or "surface_app")
        gfx.rect(0,y,w,rowH,1)
        local tone=row.level=="error" and "status_error" or row.level=="warning" and "status_warning" or "text_secondary"
        local timestamp=w>=225
        if timestamp then text(when(row.elapsed),6,y+2,70,y+rowH,"text_secondary") end
        local l=timestamp and 70 or 5
        text(label[row.level],l,y+2,l+36,y+rowH,tone)
        text(message(row),l+39,y+2,w-8,y+rowH,"text_primary")
      end
      if #rows>slots and w>10 then
        local height=slots*rowH
        local thumb=math.max(4,height*slots/#rows)
        local progress=(at-1)/math.max(1,#rows-slots)
        ink("line_control") gfx.rect(w-4,header+(height-thumb)*progress,2,thumb,1)
      end
    end
    if footer>0 then
      local y=h-footer
      ink("line_divider") gfx.line(0,y,w,y)
      local status=state.noteUntil and now<state.noteUntil and state.note or
        ("%d matching / %d held%s"):format(#rows,#state.rows,state.missing>0 and ("; skipped "..state.missing) or "")
      text(status,5,y+2,w-5,h,"text_secondary")
    end
    gfx.update()
    r.defer(loop)
  end
  loop()
  return state
end
if ...=="test" then return M end
M.start(true)
