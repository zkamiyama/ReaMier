-- SPDX-License-Identifier: GPL-3.0-or-later
-- One draft spans the three pages. Only Apply crosses the project boundary.
local M={}
local depth={default="Default (8 bpc)",inherit="Use project",["8"]="8 bpc",["16"]="16 bpc",
  ["16f"]="16 bpc float",["32f"]="32 bpc float"}
local space={default="Default (sRGB)",inherit="Use project",srgb="sRGB",linear="Linear sRGB",
  rec709="Rec. 709",acescg="ACEScg"}
local pages={"project","composition","display"}
local names={"Project","Composition","OCIO Display"}

function M.open(header,fields,editor)
  local page,name,uses,fps,duration=header:match("^Composition settings\t(%a+)\t([^\t]*)\t(%d+)\t([^\t]+)\t([^\t]+)$")
  if not page or #fields~=9 then return end
  local s={page=page,name=name,uses=tonumber(uses),fps=fps,duration=tonumber(duration),editor=editor,
    original={},fields={},parts={}}
  fields[3].labels,fields[4].labels=depth,space
  fields[8].labels,fields[9].labels=depth,space
  local function section(key,title,a,b)
    local part=editor.open(title,{table.unpack(fields,a,b)})
    s.parts[key]=part
    part.embedded=true
    for i=a,b do s.fields[i],s.original[i]=part.fields[i-a+1],fields[i].value end
  end
  section("project","Canvas and working color",1,4)
  section("composition","Shared working color",8,9)
  section("display","OCIO display transform",5,7)
  s.composition=true
  return s
end

local function values(s)
  local result={}
  for i,f in ipairs(s.fields) do result[i]=f.value end
  return result
end
local function dirty(s)
  for i,f in ipairs(s.fields) do if f.value~=s.original[i] then return true end end
  return false
end
local function choose(s,g,api,token)
  if dirty(s) then s.error="Apply or cancel edits before switching." return end
  local rows=reaper.ReaMier_ProjectCommand("list","",0,0)
  local labels,ids={},{}
  for line in rows:gmatch("[^\n]+") do
    local id,title=line:match("^([^\t]+)\t[^\t]*\t[^\t]*\t(.*)$")
    if id then
      ids[#ids+1]=id
      labels[#labels+1]=(#ids)..". "..title:gsub("[|%c]"," "):gsub("&","&&")
    end
  end
  if #ids==0 then s.error="No compositions in this project." return end
  g.x,g.y=16,66
  local id=ids[g.showmenu(table.concat(labels,"|"))]
  if id then
    local errorMessage=api("target",token,id)
    if errorMessage~="" then s.error=errorMessage end
  end
end

function M.draw(s,g,key,unicode,click,p,api,token)
  if key==27 then return true end
  local w,h=g.w,g.h
  local function ink(color)
    g.set((color>>16)/255,((color>>8)&255)/255,(color&255)/255,1)
  end
  local function fill(x,y,width,height,color)
    ink(color) g.rect(x,y,width,height)
  end
  local function label(x,y,right,text,color)
    ink(color) g.x,g.y=x,y
    g.drawstr(text,4,right,y+22)
  end
  local function over(x,y,width,height)
    return g.mouse_x>=x and g.mouse_x<x+width and g.mouse_y>=y and g.mouse_y<y+height
  end
  if w<300 or h<218 then
    label(8,4,w-5,"Enlarge window to edit  •  Esc cancels",p.text_primary)
    return false
  end
  local tw=(w-24)//3
  for i,k in ipairs(pages) do
    local x=12+(i-1)*tw
    local hover=over(x,8,tw,30)
    if click and hover then s.page=k s.error=nil click=false end
    local active=s.page==k
    local face=active and p.selected or hover and p.hover or p
    fill(x,8,tw,30,active and p.state_selected or hover and p.state_hover or p.surface_raised)
    ink(face.text_primary) g.x,g.y=x,8 g.drawstr(names[i],5,x+tw,38)
    if active then fill(x,36,tw,2,face.accent_action) end
  end
  local comp=s.page=="composition"
  local part=s.parts[s.page]
  local f=s.fields
  local time=s.fps.." fps"
  if comp then
    local width=w-172
    local hover=over(12,45,width,24)
    fill(12,45,width,24,hover and p.state_hover or p.surface_input)
    label(20,46,width-8,s.name~="" and s.name or "Choose composition...",(hover and p.hover or p).text_primary)
    label(width-4,46,width+10,"▾",p.text_primary)
    if click and hover then choose(s,g,api,token) return false end
    if s.name~="" then
      time=("%g s   •   %d use%s"):format(s.duration,s.uses,s.uses==1 and "" or "s")
    else
      label(20,95,w-10,"Choose a composition above to edit its working color.",p.text_secondary)
      label(20,122,w-10,s.error or "All instances share these settings.",s.error and p.status_error or p.text_secondary)
      fill(w-80,h-38,68,24,p.surface_input)
      label(w-63,h-37,w-12,"Close",p.text_primary)
      return click and over(w-80,h-38,68,24) or false
    end
  else
    label(20,46,w-140,"Project-wide   /   All compositions",p.text_secondary)
  end
  ink(p.text_secondary) g.x,g.y=w-158,46 g.drawstr(time,6,w-20,68)
  local d,c=f[3].value,f[4].value
  local beforeConfig=f[5].value
  part.error=s.error
  local done,result=s.editor.draw(part,g,key,unicode,click,p)
  s.error=part.error
  if d~=f[3].value then
    if f[3].value=="default" then f[4].value="default"
    elseif c=="default" then f[4].value="srgb" end
  elseif c~=f[4].value then
    if f[4].value=="default" then f[3].value="default"
    elseif d=="default" then f[3].value="8" end
  end
  if beforeConfig=="" and f[5].value~="" and f[6].value=="" then f[6].value="sRGB" end
  if done then
    if not result then return true end
    return true,values(s)
  end
  d=f[3].value=="default" and "8" or f[3].value
  c=f[4].value=="default" and "srgb" or f[4].value
  if comp then
    if f[8].value~="inherit" then d=f[8].value end
    if f[9].value~="inherit" then c=f[9].value end
    if h>=304 then
      label(20,164,w-14,"Project defaults    "..depth[f[3].value].."    /    "..space[f[4].value],p.text_secondary)
      label(20,187,w-14,"Frame rate    "..s.fps.." fps",p.text_secondary)
    end
  end
  local byline=comp and "All instances share this profile. Size and fps follow the project."
    or s.page=="display" and "Project display only. A blank config uses the built-in display."
    or f[3].value=="default" and "Default keeps the original project rendering behavior."
    or "Use Default to remove the explicit project working profile."
  local warning=c=="acescg" and (f[5].value=="" or f[6].value=="" or f[7].value=="")
  if warning then byline="ACEScg to SDR may require an OCIO config, display and view." end
  if s.page=="display" and h>=322 then
    label(20,201,w-16,"Config file, display and view belong to the same OCIO setup.",p.text_secondary)
  end
  fill(12,h-97,w-24,1,p.line_divider)
  label(20,h-93,w-14,(comp and "Effective" or "Project").."    "..depth[d].."    /    "..space[c]..
    "    /    "..f[1].value.." × "..f[2].value,p.text_primary)
  label(20,h-69,w-14,byline,warning and p.status_warning or p.text_secondary)
  return false
end
return M
