-- SPDX-License-Identifier: GPL-3.0-or-later
-- A panel-local draft. The owner validates its binding again before committing.
local M={}
local function clamp(v,lo,hi) return math.max(lo,math.min(v,hi)) end
function M.canApply(token,project,unchanged,valid,busy)
  return token and project and unchanged and valid and not busy
end

local function focus(s,n)
  s.index,s.cursor,s.anchor,s.drag=n,#s.fields[n].value,0,nil
end
function M.open(title,fields,x,y)
  local s={title=title,x=x or 0,y=y or 0,fields={},boxes={},first=1}
  for i,src in ipairs(fields) do
    local f={}
    for k,v in pairs(src) do f[k]=v end
    f.value=tostring(f.value or "")
    s.fields[i]=f
  end
  focus(s,1)
  return s
end

local function replace(s,f,t)
  local a,b=math.min(s.cursor,s.anchor),math.max(s.cursor,s.anchor)
  local str=f.value:sub(1,a)..t..f.value:sub(b+1)
  if #str>(f.limit or 16384) or not utf8.len(str) then return end
  f.value,s.cursor,s.anchor,s.error=str,a+#t,a+#t,nil
end
local function keypress(s,f,key,unicode,cap)
  local text=f.value
  local ctrl=cap&(4|32)~=0
  local function move(pos)
    s.cursor=pos
    if cap&8==0 then s.anchor=pos end
  end
  local prev=(utf8.offset(text,-1,s.cursor+1) or 1)-1
  local nextIndex=(utf8.offset(text,2,s.cursor+1) or #text+1)-1
  if key==1 or (ctrl and (key==65 or key==97)) then s.anchor,s.cursor=0,#text
  elseif key==22 or (ctrl and (key==86 or key==118)) then
    local host=reaper or {}
    local ok,paste
    if host.ReaMier_ReadInlineText then ok,paste=pcall(host.ReaMier_ReadInlineText)
    elseif host.CF_GetClipboard then ok,paste=pcall(host.CF_GetClipboard,"") end
    if ok and type(paste)=="string" and paste~="" and utf8.len(paste) then
      replace(s,f,paste:gsub("\r\n","\n"):gsub("[%c]"," "))
    else s.error="No clipboard text available" end
  elseif key==3 or key==24 or (ctrl and (key==67 or key==99 or key==88 or key==120)) then
    if s.anchor~=s.cursor then
      local host=reaper or {}
      local cut=key==24 or key==88 or key==120
      local selected=text:sub(math.min(s.anchor,s.cursor)+1,math.max(s.anchor,s.cursor))
      local copy=host.ReaMier_WriteInlineText or host.CF_SetClipboard
      local ok,written=pcall(copy,selected)
      if ok and written==nil and not host.ReaMier_WriteInlineText then
        -- SWS setters with no return value need confirmation before a cut.
        if cut then
          local read,actual=pcall(host.CF_GetClipboard,"")
          written=read and actual==selected
        else written=true end
      end
      if not ok or not written then s.error="Could not copy selection"
      elseif cut then replace(s,f,"")
      else s.error=nil end
    end
  elseif key==1818584692 then move(prev)
  elseif key==1919379572 then move(nextIndex)
  elseif key==1752132965 then move(0)
  elseif key==6647396 then move(#text)
  elseif key==8 or key==127 or key==6579564 then
    if s.anchor==s.cursor then s.anchor=key==8 and prev or nextIndex end
    replace(s,f,"")
  elseif not ctrl and cap&16==0 then
    local n=unicode and unicode>0 and unicode or key
    if n>>24==117 then n=n&0xffffff end
    if n>=32 and (n<127 or n>=160) and n<=0x10ffff and (n<0xd800 or n>0xdfff)
      and (n<256 or (unicode or 0)>0 or key>>24==117) then
      replace(s,f,utf8.char(n))
    end
  end
end
local function accept(s)
  local result={}
  for i,f in ipairs(s.fields) do
    if f.step and not (f.allowText and not tonumber(f.value)) then
      local v=tonumber(f.value)
      if not v or not (math.abs(v)<math.huge) or (f.integer and v%1~=0)
          or (f.min and v<f.min) or (f.max and v>f.max) then
        focus(s,i)
        s.error=(f.integer and "Integer" or "Number")..(f.min and " ≥ "..f.min or "")..(f.max and " ≤ "..f.max or "")
        return false
      end
      if f.integer then f.value=("%.0f"):format(v) end
    end
    result[i]=f.value
  end
  return true,result
end
local function pick(s,g,f)
  if f.browse then
    local ok,path=reaper.GetUserFileNameForRead(f.value,f.browse,"")
    if ok then f.value=path end
  elseif f.choices then
    local labels={}
    for j,item in ipairs(f.choices) do
      local active=f.choiceText and f.value==item or not f.choiceText and tonumber(f.value)==j-1+(f.base or 0)
      local name=f.labels and f.labels[item] or item
      labels[j]=(active and "!" or "")..tostring(name):gsub("[|%c]"," "):gsub("^[#!<>]+"," "):gsub("&","&&")
    end
    g.x,g.y=g.mouse_x,g.mouse_y
    local id=g.showmenu(table.concat(labels,"|"))
    if f.choices[id] then f.value=f.choiceText and f.choices[id] or tostring(id-1+(f.base or 0)) end
  end
  focus(s,s.index)
end

function M.draw(s,g,key,unicode,click,p)
  if key==27 then return true end
  local cap,mx,my=g.mouse_cap,g.mouse_x,g.mouse_y
  local embedded=s.embedded
  local w=embedded and g.w-24 or math.min(430,g.w-8)
  local pitch=embedded and 30 or 25
  local rows=math.min(#s.fields,math.max(1,(g.h-(embedded and 170 or 62))//pitch))
  local h=embedded and g.h-84 or rows*pitch+54
  local x,y=clamp(s.x-12,4,g.w-w-4),clamp(s.y-32,4,g.h-h-4)
  if embedded then x,y=12,72 end
  if key==9 or key==30064 or key==1685026670 then
    local d=(key==30064 or key==9 and cap&8~=0) and -1 or 1
    focus(s,(s.index-1+d)%#s.fields+1)
  elseif key==13 then return accept(s)
  elseif embedded and s.fields[s.index].choices and key==32 then pick(s,g,s.fields[s.index])
  elseif key~=0 and not (embedded and s.fields[s.index].choices) then keypress(s,s.fields[s.index],key,unicode,cap) end
  if (g.mouse_wheel or 0)~=0 and #s.fields>rows then
    focus(s,clamp(s.index-(g.mouse_wheel>0 and 1 or -1),1,#s.fields))
  end
  g.mouse_wheel=0
  s.first=clamp(s.first,math.max(1,s.index-rows+1),math.min(s.index,#s.fields-rows+1))
  local function ink(role)
    local rgb=p[role]
    g.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
  end
  local function label(t,left,top,right,role)
    ink(role or "text_primary")
    g.x,g.y=left,top
    g.drawstr(t,0,right,top+20)
  end
  local function width(t)
    if g.measurestr then
      local ok,n=pcall(g.measurestr,t)
      if ok and n then return n end
    end
    return #t*7
  end
  if not embedded and click and (mx<x or mx>=x+w or my<y or my>=y+h) then return true end
  if not embedded then
    ink("surface_raised") g.rect(x,y,w,h)
    ink("line_control") g.rect(x,y,w,h,0)
  end
  local page=rows<#s.fields and ("%d/%d"):format(s.index,#s.fields) or ""
  label(s.title,x+8,y+5,x+w-7-(page~="" and 40 or 0))
  if page~="" then label(page,x+w-42,y+5,x+w-4,"text_secondary") end
  s.boxes={}
  for n=s.first,s.first+rows-1 do
    local f=s.fields[n]
    local top=y+24+(n-s.first)*pitch
    local left=x+math.min(embedded and 168 or 144,math.floor(w*.38))
    local right=x+w-7
    local extra=f.choices or f.browse or f.hex
    local edge=right-(extra and 29 or 0)
    local hit=my>=top and my<top+22 and mx>=x+4 and mx<right
    s.boxes[n]={x=left,y=top,w=edge-left,h=22}
    if click and hit then
      local current=s.index==n and s.anchor==s.cursor
      focus(s,n)
      if f.choices or (f.browse and mx>=edge) then pick(s,g,f)
      else
        local number=f.step and (tonumber(f.value) or f.dragBase)
        if number and math.abs(number)<math.huge then s.drag={x=mx,n=n,v=number} end
        if current and mx>=left then
          local pos=f.start or 0
          while pos<#f.value do
            local j=(utf8.offset(f.value,2,pos+1) or #f.value+1)-1
            if width(f.value:sub((f.start or 0)+1,j))>mx-left then break end
            pos=j
          end
          s.anchor,s.cursor=pos,pos
        end
      end
    end
    local d=s.drag
    if d and d.n==n then
      if cap&1==0 then s.drag=nil
      elseif math.abs(mx-d.x)>=3 or d.active then
        d.active=true
        local v=d.v+(mx-d.x)*f.step*(cap&4~=0 and .1 or cap&8~=0 and 10 or 1)
        v=clamp(v,f.min or -math.huge,f.max or math.huge)
        f.value=f.integer and tostring(math.floor(v+.5)) or ("%.12g"):format(v)
        s.anchor,s.cursor,s.error=0,#f.value,nil
      end
    end
    local active=s.index==n
    label(f.label or "",x+8,top+4,left-4,"text_secondary")
    ink(active and s.cursor~=s.anchor and "state_selected" or "surface_input")
    g.rect(left,top,edge-left,22)
    if active or hit then
      ink(active and "state_focus" or "line_control") g.rect(left,top,edge-left,22,0)
    end
    local t=f.labels and f.labels[f.value] or f.value
    if f.choices and not f.choiceText then t=f.choices[(tonumber(t) or -1)-(f.base or 0)+1] or t end
    local start=0
    if active and not f.choices and s.anchor==s.cursor then
      -- Binary search avoids a linear number of font measurements for long paths.
      local lo,hi=0,s.cursor
      while lo<hi do
        local mid=(lo+hi)//2
        local at=utf8.offset(t,0,mid+1)-1
        if width(t:sub(at+1,s.cursor))>edge-left-12 then lo=mid+1 else hi=mid end
      end
      start=lo
      local cx=left+5+width(t:sub(start+1,s.cursor))
      ink("state_focus") g.rect(cx,top+3,1,16)
    end
    f.start=start
    label(t:sub(start+1),left+5,top+4,edge-4)
    if f.hex then
      local rgb=tonumber(f.value:gsub("^#",""),16) or 0
      g.set((rgb>>16&255)/255,((rgb>>8)&255)/255,(rgb&255)/255,1) g.rect(edge+6,top+2,18,18)
    elseif extra then label(f.choices and "▾" or "...",edge+7,top+3,right,"accent_action") end
  end
  local bottom=y+h-26
  local apply=x+w-60
  label(s.error or s.fields[s.index].hint or (s.fields[s.index].step and "Drag • Ctrl fine" or embedded and s.fields[s.index].choices and "Space to choose • Tab to move" or "Enter / Esc"),x+8,bottom+5,apply-62,
    s.error and "status_error" or "text_secondary")
  label("Cancel",apply-56,bottom+5,apply-3,"text_secondary")
  ink("state_selected") g.rect(apply,bottom+1,54,21)
  label("Apply",apply+8,bottom+5,x+w-5,"accent_action")
  if click and my>=bottom then
    if mx>=apply then return accept(s) end
    if mx>=apply-60 then return true end
  end
  return false
end
M.keypress=keypress
return M
