-- SPDX-License-Identifier: GPL-3.0-or-later
local prefix=(arg[0]:match("^.*[/\\]") or "").."../../tools/"
local tone=assert(loadfile(prefix.."tone_curve.lua"))()
local video=assert(loadfile(prefix.."video_stack.lua"))()
local definitions={["reamier.curves"]={plugin="reamier.curves",values={}}}
local serial=0
local function guid() serial=serial+1 return tostring(serial) end
local c=tone.neutral(guid)
c[1][1].y,c[1][2].y=.2,.9
c[2][1].y,c[2][2].y=.1,.6
local n=0
for line in io.lines(arg[1]) do
  local x,a,m,b,y,d=line:match("^(%d+) (%d+) (%d+) (%d+) (%d+) (%d+)$")
  assert(x,line)
  local master=tone.value(c[1],x/a)
  local red=tone.value(c[2],master)
  assert(math.abs(master-m/b)<1e-9 and math.abs(red-y/d)<1e-9)
  n=n+1
end
assert(n==65)
local entry=video.new(definitions["reamier.curves"],"entry")
entry.tones=c
local raw=video.encode({entry})
assert(video.encode(video.decode(raw,definitions))==raw)
video.toggleShape(entry,0)
c[1][1].y=.3
video.updateShape(entry,1)
local mid=video.decode(video.encode({entry}),definitions,.5)[1]
assert(mid.tones[1][1].y==.25 and mid.tones[3][1].y==0)
local b=assert(tone.box(300,70))
assert(b.size==258 and not tone.visible(b,76,200,b.x,72) and tone.visible(b,76,200,b.x,76))
local clipped=0
tone.draw({
  set=function() end,
  line=function(_,y,_,yy) assert(y>=76 and yy>=76 and y<200 and yy<200) clipped=clipped+1 end,
  rect=function(_,y,_,h) assert(y>=76 and y+h<=200) end,
  circle=function(_,y,r) assert(y-r>=76 and y+r<200) end,
},b,mid.tones[1],1,nil,76,200)
assert(clipped>0)
print(n.." independent-channel Lean-to-Lua comparisons; serialized topology and clipped square graph passed")
