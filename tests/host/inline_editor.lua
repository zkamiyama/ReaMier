-- Exercise production drawing, UTF-8 edits, deferred commits, pointer drag and cancel.
local M=dofile("tools/inline_editor.lua")
local palette=dofile("tools/ui_theme_tokens.lua").palette.dark
local noop=function() end
local g={mouse_x=0,mouse_y=0,w=284,h=152,mouse_cap=0,mouse_wheel=0,
  set=noop,rect=noop,line=noop,drawstr=noop,measurestr=function(t) return #t*7,14 end}
local function frame(s,key,unicode,click)
  return M.draw(s,g,key or 0,unicode,click,palette)
end
local function text(s) return M.open("Text",{{label="Text",value=s}},20,30) end
local count=0
if arg[1] then
  local cuts=0
  for line in io.lines(arg[1]) do
    local mask,ok=line:match("^inlineAccept (%d+) (%d)$")
    if mask then
      mask=tonumber(mask)
      count=count+1
      assert(M.canApply(mask&1>0,mask&2>0,mask&4>0,mask&8>0,mask&16>0)==(ok=="1"))
    end
    local bits,remove=line:match("^inlineCut (%d+) (%d)$")
    if bits then
      bits=tonumber(bits)
      local editor=text("選択")
      local writes=0
      if bits&2==0 then editor.anchor=editor.cursor end
      reaper={ReaMier_WriteInlineText=function(value)
        assert(value=="選択")
        writes=writes+1
        return bits&4~=0
      end}
      frame(editor,bits&1~=0 and 24 or 3)
      assert(editor.fields[1].value==(remove=="1" and "" or "選択"))
      assert(writes==(bits&2~=0 and 1 or 0))
      cuts=cuts+1
    end
  end
  assert(count==32 and cuts==8)
end
do
  -- The mock is the only clipboard in this test, even on a REAPER machine.
  local copied,reads="",0
  reaper={ReaMier_WriteInlineText=function(t) copied=t return true end,
    ReaMier_ReadInlineText=function() reads=reads+1 return copied end,
    CF_SetClipboard=function() error("Native clipboard has priority") end,
    CF_GetClipboard=function() error("Native clipboard has priority") end}
  local draft=text("a日本🎥b")
  draft.cursor,draft.anchor=1,#"a日本🎥"
  frame(draft)
  assert(reads==0 and copied=="")
  g.mouse_cap=4
  frame(draft,99)
  assert(copied=="日本🎥" and reads==0 and draft.fields[1].value=="a日本🎥b")
  frame(draft,88)
  assert(draft.fields[1].value=="ab")
  frame(draft,118)
  assert(reads==1 and draft.fields[1].value=="a日本🎥b")
  g.mouse_cap=0
  frame(draft,1)
  copied=""
  frame(draft,22)
  assert(draft.fields[1].value=="a日本🎥b" and draft.error)
  reaper.ReaMier_WriteInlineText=function() return false end
  frame(draft,24)
  assert(draft.fields[1].value=="a日本🎥b" and draft.anchor~=draft.cursor and draft.error)
  reaper={CF_SetClipboard=function(t) copied=t end,CF_GetClipboard=function() return copied end}
  frame(draft,24)
  assert(copied=="a日本🎥b" and draft.fields[1].value=="")
  copied="A\r\nB"
  frame(draft,22)
  assert(draft.fields[1].value=="A B")
  frame(draft,1)
  reaper.CF_SetClipboard=function() return nil end
  frame(draft,24)
  assert(draft.fields[1].value=="A B" and draft.error)
  reaper=nil
end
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
