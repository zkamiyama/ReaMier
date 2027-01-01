-- SPDX-License-Identifier: GPL-3.0-or-later
local token,action,submitted="1"
local nextValue,closed,active
local fake={
  open=function(title,fields)
    assert(title=="Config" and #fields==5)
    assert(fields[1].browse and fields[1].value=="D:/日本語/100%,|.mov")
    assert(fields[2].integer and fields[2].min==75 and fields[2].max==200 and fields[2].step==1)
    assert(fields[3].choices[1]=="Off" and fields[3].choices[2]=="On" and not fields[3].choiceText)
    assert(fields[4].choiceText and fields[4].choices[2]=="gpu")
    assert(fields[5].value=="")
    active={fields=fields}
    return active
  end,
  draw=function(s,g,key,unicode,click,palette)
    assert(s==active and g.w==490 and key==65 and unicode==65 and not click and palette)
    return closed,nextValue
  end
}
reaper={ReaMier_InlineSettings=function(op,id,data)
  if op=="poll" then assert(id=="controls") return token end
  assert(id==token)
  if op=="open" then
    return "Config\nPath\tD:/日本語/100%,|.mov\tfile\nScale\t100\tint\t1\t75\t200\nMode\t0\tindex\tOff\tOn\nBackend\tauto\tchoice\tauto\tgpu\nLook\t\ttext"
  end
  action,submitted=op,data
  if op=="apply" and data=="invalid" then return "Out of range" end
  token=""
  return ""
end}
local settings=assert(loadfile("tools/inline_settings.lua"))("test",fake)
local function step()
  return settings.draw({w=490,h=360,getchar=function() return 7 end},65,65,false,{})
end
assert(step() and not action)
closed,nextValue=true,{"invalid"}
assert(step() and active.error=="Out of range")
nextValue={"D:/日本語/フォント.mov","80","1","gpu",""}
assert(step() and action=="apply" and submitted==table.concat(nextValue,"\n"))
assert(not step())
token,closed,nextValue="2",true,nil
assert(step() and action=="cancel" and not step())
token,closed="3",false
assert(step())
settings.close()
assert(token=="" and action=="cancel")
print("Inline action forms keep fields on error and discard cancelled drafts")

-- Simulate the same shared editor used in a real Controls panel.
local function panel(wire)
  local result,seen
  local g={mouse_cap=0,mouse_x=0,mouse_y=0,mouse_wheel=0,w=490,h=350,
    getchar=function() return 7 end,set=function() end,rect=function() end,
    drawstr=function(t) seen[t]=true end,measurestr=function(t) return #t*6 end}
  local face=assert(loadfile("tools/ui_theme_tokens.lua"))().palette.dark
  reaper.ReaMier_InlineSettings=function(op,id,raw)
    if op=="poll" then return result and "" or "panel" end
    if op=="open" then return wire end
    assert(op=="apply")
    result=raw
    return ""
  end
  local page=assert(loadfile("tools/inline_settings.lua"))()
  return g,function(key,click)
    seen={}
    page.draw(g,key or 0,0,click or false,face)
    return seen,result
  end
end

local g,frame=panel("Solid\nRGB hex\t234567\thex")
local labels=frame()
assert(labels.Red and labels.Green and labels.Blue and labels["35"] and labels["69"] and labels["103"])
g.mouse_cap,g.mouse_x,g.mouse_y=1,160,59
frame(0,true)
g.mouse_x=170
frame()
g.mouse_cap=0
frame()
local _,color=frame(13)
assert(color=="2D4567","Drag updates packed color")

g,frame=panel("Solid\nRGB hex\tFFFFFF\thex")
frame()
for c in ("#FF0000"):gmatch(".") do frame(c:byte()) end
assert(frame()["255"])
assert(select(2,frame(13))=="#FF0000")

local names={"Remove filter"}
for i=1,30 do names[#names+1]="Filter "..i end
g,frame=panel("OpenFX\nFilter\t0\tindex\t"..table.concat(names,"\t"))
frame()
for c in ("TER 25"):gmatch(".") do frame(c:byte()) end
assert(frame()["Filter 25"])
assert(select(2,frame(13))=="25","Filtered menu preserves service index")

g,frame=panel("OpenFX\nFilter\t0\tindex\t"..table.concat(names,"\t"))
frame()
frame(string.byte("z"))
assert(not select(2,frame(13)),"No match must not remove the current filter")
g,frame=panel("Solid\nRGB hex\tFFFFFF\thex")
frame()
frame(string.byte("z"))
frame(9)
assert(frame()["z"],"Changing focus must not silently restore a previous color")
print("Inline solid RGB and OpenFX filtering passed")

-- The preview offset is the last field in the global preview dialog.
-- Narrow panels must scroll to it and explain the sign before Apply.
local hint="Global preview • + delay, - advance"
local preview="Preview and memory\nRAM\tAuto\tauto\t32\t0\t999999\t512\nDisk\t0\tauto\t1\t0\t\t1"..
  "\nLZ4\t0\tindex\tOff\tOn\nDivisor\t1\tchoice\t1\t2\t3\t4\t8\nGPU\t1024\tint\t1\t16\t1024"..
  "\nCache parent\tDefault\ttext\nVideo sync (ms)\t0\tint\t1\t-500\t500\t"..hint
for _,value in ipairs({"-500","-1","0","+1","500","-501","501","0.5"}) do
  g,frame=panel(preview)
  g.h=220
  frame()
  frame(30064)
  local visible=frame()
  assert(visible["Video sync (ms)"] and visible[hint],"Signed preview timing help missing")
  for c in value:gmatch(".") do frame(c:byte()) end
  local _,wire=frame(13)
  local n=tonumber(value)
  if math.abs(n)>500 or n%1~=0 then assert(not wire,"Accepted invalid milliseconds")
  else assert(wire=="Auto\n0\n0\n1\n1024\nDefault\n"..tostring(n),"Incorrect preview timing wire") end
end
print("Global video sync, signed milliseconds and bounds passed")
