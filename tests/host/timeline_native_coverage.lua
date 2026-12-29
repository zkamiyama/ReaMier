local module=assert(loadfile("tools/timeline_coverage.lua"))()
local base=assert(loadfile("tools/ui_theme_tokens.lua"))()
local rects,text={},{}
local gfx={w=374,h=76,setfont=function()end,set=function(r,g,b) gfxColor=math.floor(r*255+.5)*65536+math.floor(g*255+.5)*256+math.floor(b*255+.5) end,
  rect=function(x,y,w,h) rects[#rects+1]={x,y,w,h,gfxColor} end,
  drawstr=function(s)text[#text+1]=s end}
local a,b,rev=0,10,1
local packet="N1 27:2 copying\ng\t12\t35\n"
local nativeCalls,bridgeCalls,lastToken=0,0,""
local host={
  GetSet_ArrangeView2=function()return a,b end,
  GetProjectStateChangeCount=function()return rev end,
  ReaMier_GetNativeViewerCoverage=function(project,l,r,w,known)
    assert(l==a and r==b and w==200 and project==1)
    lastToken=known
    nativeCalls=nativeCalls+1
    return packet
  end,
  ReaMier_GetBridgePreviewCoverage=function(project,l,r,w)
    assert(l==a and r==b and w==200 and project==1)
    bridgeCalls=bridgeCalls+1
    return "12\t35\n"
  end,
}
local painter=module.panel(host,gfx,base.read)
local function contains(s)
  for _,t in ipairs(text) do if t:find(s,1,true) then return true end end
  return false
end
local function draw(at)
  rects,text={},{}
  return painter(1,at)
end
local function has_px(color)
  for _,r in ipairs(rects) do if r[1]==182 and r[3]==23 and r[5]==color then return true end end
  return false
end
local dark=base.palette.dark
assert(draw(0)==35 and contains("Viewer GPU: ready") and contains("Viewer RAM: copying") and contains("Bridge RAM: ready"))
assert(has_px(dark.accent_action) and has_px(dark.line_control) and not has_px(dark.status_success))
packet="same"
draw(.01)
assert(lastToken=="27:2" and bridgeCalls==1 and has_px(dark.accent_action))
packet="N1 27:3 ready\nr\t12\t35\n"
draw(.02) -- eviction/promotion change is visible before the Bridge cadence
assert(contains("Viewer GPU: none in view") and contains("Viewer RAM: ready"))
assert(not has_px(dark.accent_action) and has_px(dark.status_success))
a,b=5,15;packet="waiting"
draw(.03)
assert(lastToken=="" and not has_px(dark.status_success) and contains("checking"))
rev=2;packet="locked"
draw(.04)
assert(lastToken=="" and not has_px(dark.status_success) and contains("pinned elsewhere"))
assert(painter(nil,.05)==4)
packet="N1 28:1 ready\nr\t0\t201\n" -- invalid over-width payload clears memo
draw(.06) assert(contains("unavailable") and not has_px(dark.status_success))
gfx.h=42;packet="N1 28:2 ready\nr\t12\t35\n"
assert(draw(.08)==14 and contains("Viewer RAM: ready") and not has_px(dark.status_success))
assert(nativeCalls==7)
print("Native Timeline coverage: separate tiers, pending, eviction, viewport/pin/revision invalidation, Bridge and compact text passed")
-- Sparse history may have one completed run every other timeline pixel.
assert(module.parse("N1 1:2:3 ready\nr\t0\t1\n",1).token=="1:2:3")
local parts={"N1 42:100 ready\ng\t0\t1\n"}
for x=0,8190,2 do parts[#parts+1]="r\t"..x.."\t"..(x+1).."\n" end
local many=module.parse(table.concat(parts,"",1,13),8192)
assert(#many.ram==12 and #many.gpu==1,"13 complete spans must survive")
many=module.parse(table.concat(parts),8192)
assert(#many.ram==4096 and many.ram[4096][2]==8191 and #many.gpu==1)
assert(module.parse(table.concat(parts).."r\t8190\t8192\n",8192).state=="unavailable")
assert(module.parse("N1 1:1 ready\nr\t0\t1\n",8193).state=="unavailable")
