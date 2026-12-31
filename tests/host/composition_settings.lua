-- SPDX-License-Identifier: GPL-3.0-or-later
local token,payload,op,result="42"
local header="Composition settings\tproject\tタイトル\t2\t29.97\t5.6"
local rows=table.concat({
  "Width (px)\t1920\tint\t1\t1\t8192","Height (px)\t1080\tint\t1\t1\t8192",
  "Bit Depth\tdefault\tchoice\tdefault\t8\t16\t16f\t32f",
  "Working Color Space\tdefault\tchoice\tdefault\tsrgb\tlinear\trec709\tacescg",
  "OCIO Config\t\tfile","Display\t\ttext","View\t\ttext",
  "Bit Depth\tinherit\tchoice\tinherit\t8\t16\t16f\t32f",
  "Working Color Space\tinherit\tchoice\tinherit\tsrgb\tlinear\trec709\tacescg"},"\n")
payload=header.."\n"..rows
reaper={ReaMier_ProjectCommand=function(name) assert(name=="list") return "id_7\t5.6\t2\tタイトル\n" end,
  ReaMier_InlineSettings=function(name,id,data)
    if name=="poll" then return token end
    assert(id==token)
    if name=="open" then return payload end
    op,result=name,data
    token=""
    return ""
  end}
local g={mouse_cap=0,mouse_wheel=0,w=492,h=348,getchar=function() return 7 end,
  set=function() end,rect=function() end,measurestr=function(s) return #s*6 end}
local p=assert(loadfile("tools/ui_theme_tokens.lua"))().palette.dark
local page=assert(loadfile("tools/inline_settings.lua"))()
local function frame(x,y,pick,key)
  local labels={}
  g.drawstr=function(t) labels[#labels+1]=t end
  g.mouse_x,g.mouse_y=x or -1,y or -1
  g.showmenu=function(s) assert(pick,s) return pick end
  assert(page.draw(g,key or 0,0,x~=nil,p))
  return table.concat(labels," | ")
end
local function reset()
  assert(not page.draw(g,0,0,false,p))
  token,op,result="43",nil,nil
end
assert(frame():find("Default (8 bpc)",1,true))
frame(nil,nil,nil,13)
assert(result=="1920\n1080\ndefault\ndefault\n\n\n\ninherit\ninherit")
reset()
frame()
frame(200,160,4) -- depth 16f also activates sRGB
frame(200,189,3) -- linear
local comp=frame(199,25)
assert(comp:find("タイトル",1,true) and comp:find("16 bpc float    /    Linear sRGB",1,true))
frame(204,103,5) -- local depth 32f
assert(frame():find("32 bpc float    /    Linear sRGB",1,true))
frame(202,57)
assert(not op and frame():find("before switching",1,true))
frame(414,17)
frame(nil,nil,nil,65)
frame(nil,nil,nil,13)
assert(op=="apply" and result=="1920\n1080\n16f\nlinear\nA\nsRGB\n\n32f\ninherit",result)
reset()
frame()
frame(200,160,5)
frame(200,189,1)
frame(nil,nil,nil,27)
assert(op=="cancel")
reset()
payload=header:gsub("タイトル","").."\n"..rows
frame()
assert(frame(198,17):find("Choose composition",1,true))
frame(90,55,1)
assert(op=="target" and result=="id_7")
reset()
payload=header.."\n"..rows
frame()
frame(200,189,5)
assert(frame():find("ACEScg to SDR",1,true))
frame(200,160,1)
frame(nil,nil,nil,13)
assert(result:find("default\ndefault",1,true))
print("Unified settings: legacy defaults, effective working space, project and shared edits, picker and cancel")
