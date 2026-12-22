-- SPDX-License-Identifier: GPL-3.0-or-later
reaper={}
local w=assert(loadfile("tools/workspace.lua"))("test")
local active,minTime,maxTime,revision,now=1,0,10,3,0
local wire,calls,drawn,label="2\t4\n8\t9\n",0,{},nil
local h={GetSet_ArrangeView2=function(p,change,a,b)
    assert(p==active and not change and a==0 and b==0) return minTime,maxTime end,
  GetProjectStateChangeCount=function() return revision end,
  ReaMier_GetBridgePreviewCoverage=function(p,lo,hi,width)
    calls=calls+1; assert(p==active and lo==minTime and hi==maxTime and width==100)
    return wire
  end}
local G={w=264,h=42,set=function()end,setfont=function()end,
  rect=function(x,y,width,height)
    if x>160 and y==4 then drawn[#drawn+1]={x=x,width=width} end
  end,
  drawstr=function(text)label=text end}
local draw=w.coveragePanel(h,G,function()return {surface_panel=0,text_secondary=0,line_divider=0,status_success=0}end)
assert(draw(active,now)==14 and calls==1 and #drawn==2
  and drawn[1].x==162 and drawn[1].width==2 and drawn[2].x==168)
assert(label=="Bridge RAM (visible range)")
draw(active,.01) assert(calls==1,"do not lock on every draw tick")
wire="" minTime,maxTime=1,5 drawn={}
draw(active,.02) assert(calls==2 and #drawn==0 and label=="Bridge RAM: none in view","zoom clears stale spans")
wire="6\t7\n" active=2
draw(active,.03) assert(calls==3 and #drawn==1 and drawn[1].x==166,"owner switch replaces spans")
wire="" revision=revision+1 drawn={}
draw(active,.04) assert(calls==4 and #drawn==0,"edit invalidates immediately")
wire="5\t6\n999\t1001\n" drawn={}
draw(active,.5) assert(calls==5 and #drawn==1,"wall-clock poll observes new resident frames; discard out-of-bound wire")
wire="locked" drawn={}
draw(active,.7) assert(calls==6 and #drawn==0 and label=="Bridge RAM: Viewer pinned")
assert(draw(nil,.71)==4 and calls==6)
print("Timeline preview coverage draw/poll tests passed")
