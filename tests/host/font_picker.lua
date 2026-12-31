-- SPDX-License-Identifier: GPL-3.0-or-later
local dir=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local picker=assert(loadfile(arg[1] or dir.."../../tools/font_picker.lua"))()
local store,requests={},{}
local response=""
local host={
  ReaMier_FontFamilies=function(refresh)
    requests[#requests+1]=refresh
    return response
  end,
  GetExtState=function(section,key) return store[section..key] or "" end,
  SetExtState=function(section,key,value,persist)
    assert(persist and not value:find("[\n\r]"))
    store[section..key]=value
  end,
  CF_GetClipboard=function() return "New Family" end
}
reaper=host
local slots,calls,active,drawn={},0,1,{}
local g={w=316,h=306,mouse_cap=0,mouse_x=-1,mouse_y=-1,mouse_wheel=0}
local function nop() end
g.rect,g.line,g.triangle=nop,nop,nop
g.measurestr=function(text) return utf8.len(text)*7,14 end
g.setfont=function(slot,font)
  assert(slot==1 or (slot>=3 and slot<=16),"preview touched mask or invalid font slot")
  if font then slots[slot]=font calls=calls+1 end
  active=slot
end
g.drawstr=function(text)
  assert(utf8.len(text))
  drawn[#drawn+1]={text,slots[active],g.x,g.y}
end
local function frame(s,key,x,y,unicode)
  g.mouse_x,g.mouse_y=x or -1,y or -1
  drawn={}
  local done,font=picker.draw(s,g,key or 0,unicode,x~=nil,nop,{})
  assert(active==1 and g.mouse_wheel==0)
  return done,font
end
local function find(text)
  for _,cell in ipairs(drawn) do
    if cell[1]==text then return cell[3]+2,cell[4]+2 end
  end
  error("Text missing: "..text)
end

local s=picker.open(host,"Noto Sans JP","見出し")
assert(not frame(s) and calls==0)
local names={"1","Noto Sans JP","Noto Serif JP","源ノ角ゴシック","ＭＳ ゴシック",
  "  ","@Vertical","Bad\tName",string.rep("X",257),"Arial","arial","A%|[]"}
for j=1,10000 do names[#names+1]=("Face %05d"):format(j) end
response=table.concat(names,"\n").."\n"
for _=1,10 do assert(not frame(s)) end
assert(#s.matches==10006 and calls>0 and calls<=6,"skip duplicates and non-visible previews")
local cached=calls
assert(not frame(s) and calls==cached)
local nPoll=#requests
assert(frame(s)==false and #requests==nPoll,"stop polling after first response")
local preview=false
for _,d in ipairs(drawn) do
  if d[1]=="見出し" and d[2]=="Noto Sans JP" then preview=true end
end
assert(preview,"use actual layer text and family")
local done,font=frame(s,13)
assert(done and font=="Noto Sans JP" and not next(store),"no pre-commit MRU edit")
s=picker.open(host,"Missing","Example")
for ch in ("jp NOTO"):gmatch(".") do frame(s,ch:byte()) end
assert(#s.matches==2 and s.offset==0)
frame(s,1685026670)
done,font=frame(s,13)
assert(done and font=="Noto Serif JP")
frame(s,1)
frame(s,0,nil,nil,utf8.codepoint("源"))
assert(#s.matches==1 and s.matches[1]=="源ノ角ゴシック")
frame(s,8)
frame(s,(string.byte("u")<<24)|utf8.codepoint("角"))
assert(#s.matches==1 and s.matches[1]=="源ノ角ゴシック")
frame(s,1)
for ch in ("ms"):gmatch(".") do frame(s,ch:byte()) end
assert(s.matches[1]=="ＭＳ ゴシック")
frame(s,1)
frame(s,string.byte("["))
assert(#s.matches==1 and s.matches[1]=="A%|[]")
local x,y=find("A%|[]")
assert(not frame(s,0,10,y),"star click must keep the picker open")
picker.used(host,"Arial")
picker.used(host,"A%|[]")
picker.used(host,"Arial")
s=picker.open(host,"Missing","Layer")
frame(s)
assert(not frame(s,0,find("Recent")))
assert(table.concat(s.matches,",")=="Arial,A%|[]")
assert(not frame(s,0,find("Starred")))
assert(#s.matches==1 and s.matches[1]=="A%|[]")
done,font=frame(s,0,find("A%|[]"))
assert(done and font=="A%|[]")

s=picker.open(host,"Missing","Layer")
frame(s)
g.mouse_wheel=-120
frame(s)
assert(s.offset>0)
g.mouse_cap=1
frame(s,0,g.w-5,g.h-15)
assert(s.offset>9500,"scrollbar must reach the end of a large list")
g.mouse_cap=0
frame(s)
frame(s,0,find("Refresh"))
assert(requests[#requests]==1)
frame(s,1)
frame(s,22)
assert(s.query=="New Family" and #s.matches==0)
done,font=frame(s,13)
assert(done and font=="New Family")
frame(s,1)
frame(s,0,nil,nil,utf8.codepoint("あ"))
frame(s,1818584692)
frame(s,0,nil,nil,utf8.codepoint("日"))
assert(s.query=="日あ","move caret before one Japanese character")
frame(s,6579564)
assert(s.query=="日","forward delete a complete UTF-8 character")
s.error="Text is too wide"
frame(s)
assert(find(s.error))

done,font=frame(s,27)
assert(done and font==nil)
s=picker.open({},"Not installed","Layer")
for ch in ("Manual"):gmatch(".") do frame(s,ch:byte()) end
done,font=frame(s,13)
assert(done and font=="Manual","manual entry without a catalog")
g.w,g.h=122,80
assert(not frame(s))
g.w,g.h=800,1600
s=picker.open(host,"Arial","Layer")
for _=1,10 do frame(s) end
assert(#drawn>14)
print("Font picker passed with 10,000 families, UTF-8 search, bounded previews, favorites, MRU and cancellation")
