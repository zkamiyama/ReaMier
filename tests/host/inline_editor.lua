-- Exercise production drawing, UTF-8 edits, deferred commits, pointer drag and cancel.
local M=dofile("tools/inline_editor.lua")
local palette=dofile("tools/ui_theme_tokens.lua").palette.dark
local noop=function() end
local g={mouse_x=0,mouse_y=0,w=284,h=152,mouse_cap=0,mouse_wheel=0,
  set=noop,rect=noop,line=noop,drawstr=noop,measurestr=function(t) return #t*7,14 end}
local function frame(s,key,unicode,click)
  return M.draw(s,g,key or 0,unicode,click,palette)
end
local count=0
if arg[1] then
  for line in io.lines(arg[1]) do
    local mask,ok=line:match("^inlineAccept (%d+) (%d)$")
    if mask then
      mask=tonumber(mask)
      count=count+1
      assert(M.canApply(mask&1>0,mask&2>0,mask&4>0,mask&8>0,mask&16>0)==(ok=="1"))
    end
  end
  assert(count==32)
end
local function text(s) return M.open("Text",{{label="Text",value=s}},20,30) end
local s=text("before")
frame(s,65,0x65e5) frame(s,66,0x672c) frame(s,8) frame(s,44) frame(s,97)
local done,v=frame(s,13)
assert(done and v[1]=="日,a")
s=text("変更")
frame(s,65)
done,v=frame(s,27)
assert(done and not v)
local fields={{label="X",value="0.2",step=.01,min=0,max=1},{label="Y",value="1",step=1,integer=true}}
s=M.open("Point",fields,200,120)
frame(s)
local b=s.boxes[1]
g.mouse_x,g.mouse_y,g.mouse_cap=b.x+12,b.y+5,1
frame(s,0,nil,true)
g.mouse_x=g.mouse_x+12
frame(s)
g.mouse_cap=0
frame(s)
assert(tonumber(s.fields[1].value)>.2 and fields[1].value=="0.2")
frame(s,9) frame(s,45)
assert(not frame(s,13) and s.error)
frame(s,1) frame(s,50)
done,v=frame(s,13)
assert(done and v[2]=="2")
s=M.open("Grid",{{label="Width",value="1.1",step=1,min=2,max=64,integer=true}},0,0)
assert(not frame(s,13))
s=M.open("Set",{{label="Gain",value="1e999",step=.1}},0,0)
assert(not frame(s,13))
print("Inline editor UTF-8, drag, validation, apply, cancel and freshness passed")

-- An expanded viewport must never index past the last previously scrolled field.
s=M.open("Settings",{{value=1},{value=2},{value=3},{value=4},{value=5},{value=6}},0,0)
for i=1,5 do frame(s,9) end
g.h=400
frame(s)
assert(s.boxes[1] and s.boxes[6] and not s.boxes[7])
s=M.open("Cache",{{label="GiB",value="Auto",step=1,integer=true,allowText=true,dragBase=32}},0,0)
done,v=frame(s,13)
assert(done and v[1]=="Auto")
frame(s)
g.mouse_x,g.mouse_y,g.mouse_cap=s.boxes[1].x+3,s.boxes[1].y+4,1
frame(s,0,nil,true)
g.mouse_x=g.mouse_x+5
frame(s)
g.mouse_cap=0
frame(s)
done,v=frame(s,13)
assert(done and v[1]=="37")
