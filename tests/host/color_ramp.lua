local typeValues=dofile("../tests/host/inline_keys.lua")
-- Real Effect Controls frame loop over a deterministic synthetic host/gfx surface.
local load=loadfile
local tools="../tools/"
local source=assert(load(tools.."point_effects.lua"))()
local video=assert(load(tools.."video_stack.lua"))()
local model=assert(load(tools.."ramp_v2.lua"))()
local editor=assert(load(tools.."ramp_editor.lua"))()
local theme=assert(load(tools.."ui_theme_tokens.lua"))()
local defs={}
for _,d in ipairs(source) do defs[d.plugin]=d end
local map=assert(defs["reamier.gradient_map"])
local noop=function() end

local function fixture(width,legacy,definition)
  local entry=video.new(definition or map,"real-ramp")
  if legacy=="animated" then video.put(entry.params.low_r,0,.1) video.put(entry.params.low_r,2,.7)
  elseif legacy=="linked" then entry.params.low_r.bridge="envelope"
  elseif legacy=="pivot" then entry.params.pivot.base=.50123456
  elseif legacy=="signed" then entry.params.low_r.base=-.0625
  elseif legacy=="hdr" then entry.params.high_b.base=4.25
  elseif legacy=="angle-keys" then
    video.put(entry.params.angle_deg,0,10)
    video.put(entry.params.angle_deg,2,20)
  end
  local raw=video.encode({entry})
  if definition and definition.plugin=="reamier.gradient_ramp" then
    raw=raw:gsub(" P edge_mode 0 %- 0", "")
  end
  local initial=raw
  local project,cursor,rev,nonce,writes,begins,ends=101,1,100,0,0,0,0
  local states,boxes,queued,menu,key,input,lastMenu={}, {},nil,nil,0,nil,nil
  local rawPreview,uid,renderSize=0,0,"1920 1080"
  local ink,lines
  reaper={
    CountSelectedMediaItems=function() return 0 end,
    CountSelectedTracks=function() return 1 end,
    GetSelectedMediaItem=function() return nil end,
    GetSelectedTrack=function() return 1 end,
    GetTrackName=function() return true,"Ramp fixture" end,
    GetTrackGUID=function() return "track-1" end,
    GetCursorPosition=function() return cursor end,
    EnumProjects=function() return project end,
    GetProjectStateChangeCount=function() return rev end,
    TrackFX_GetCount=function() return 0 end,
    GetSetMediaTrackInfo_String=function(_,k,v,write)
      if k=="P_EXT:ReaMier.kind" then return true,"video" end
      if k~="P_EXT:ReaMier.videoStack" then return false,"" end
      if write then raw,writes,rev=v,writes+1,rev+1 end
      return true,raw
    end,
    GetExtState=function(_,k) return states[k] or "" end,
    SetExtState=function(_,k,v) states[k]=v end,
    Undo_BeginBlock2=function() begins=begins+1 end,
    Undo_EndBlock2=function() ends=ends+1 end,
    MarkProjectDirty=noop,UpdateArrange=noop,atexit=noop,
    defer=function(fn) queued=fn end,
    genGuid=function() uid=uid+1 return "{point-"..uid.."}" end,
    ReaMier_GetCompositionSize=function(p) assert(p==project) return renderSize end,
    ReaMier_RampPreview=function(owner,packed,count,at)
      assert(owner==project and packed:sub(1,#entry.def.plugin+1)==entry.def.plugin.." ")
      if count==1 then rawPreview=rawPreview+1 return "RGB 0.25 0.5 0.75" end
      return ("406080"):rep(count)
    end,
    GetUserInputs=function() error("Unexpected native input") end,
    ShowMessageBox=function(msg) error(msg) end,
  }
  gfx={w=width,h=665,texth=14,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,setfont=noop,
    set=function(r,g,b)
      if r and g and b then
        ink=math.floor(r*255+.5)*65536+math.floor(g*255+.5)*256+math.floor(b*255+.5)
      end
    end,rect=noop,gradrect=noop,
    line=function(x,y,right,bottom)
      if lines then lines[#lines+1]={x,y,right,bottom,ink} end
    end,triangle=noop,circle=noop,update=noop,
    drawstr=function(s,_,right,bottom) boxes[s]={gfx.x,gfx.y,right,bottom} end,
    measurestr=function(s) return #s*7,14 end,
    getchar=function(q) if q then return 7 end return key end,
    showmenu=function(text) lastMenu=text return assert(menu) end}
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then
      return function() return function() return function() return true end,noop end end
    end
    return load(path,...)
  end
  local ok,err=xpcall(assert(load(tools.."effect_controls.lua")),debug.traceback)
  loadfile=load
  assert(ok,err)
  local f={}
  function f.frame(x,y,cap,k)
    boxes,lines={},{}
    gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x or 0,y or 0,cap or 0,k or 0
    local fn=assert(queued) queued=nil fn()
  end
  function f.row(label) return assert(boxes[label],label) end
  function f.click(x,y) f.frame(x,y,1) f.frame(x,y) end
  function f.push(label,x)
    local b=f.row(label)
    f.click(x or b[1]+3,b[2]+4)
    if input then
      assert(boxes["Ramp Point RGB"] or boxes["Outgoing Bézier"])
      typeValues(f.frame,input)
      input=nil
    end
  end
  function f.raw() return raw end
  function f.check(count) assert(writes==count and begins==count and ends==count,("expected %d writes/Undo, got %d/%d/%d"):format(count,writes,begins,ends)) end
  function f.points() return assert(video.decode(raw,defs,cursor)[1].ramp).points end
  function f.ramp() return assert(video.decode(raw,defs,cursor)[1].ramp) end
  function f.time(time) cursor=time f.frame() end
  function f.input(v) input=v end
  function f.menu(v) menu=v end
  function f.lastMenu() return lastMenu end
  function f.entry() return assert(video.decode(raw,defs,cursor)[1]) end
  function f.previews() return rawPreview end
  function f.size(w,h)
    renderSize=w and (w.." "..h) or nil
    f.frame()
  end
  function f.pickChoice(label)
    local y=f.row(label)[2]
    local match
    for _,b in pairs(boxes) do
      if b[2]==y and b[1]>width/2 then match=b break end
    end
    assert(match,label.." has no value")
    f.click(match[1]+4,y+4)
  end
  function f.theme(profile)
    states[theme.key]=theme.wire(profile)
    f.frame()
  end
  function f.directionInk(n,expected)
    local scale=math.min(1,width/270)
    local cx=(72+(n-.5)*math.min(43,(math.max(width,270)-84)//4))*scale
    local cy=f.row("Direction")[2]+5*scale
    local matched=0
    for _,l in ipairs(lines) do
      if math.abs(l[1]-cx)<7 and math.abs(l[3]-cx)<7 and math.abs(l[2]-cy)<12 and
         math.abs(l[4]-cy)<12 and l[5]==expected then matched=matched+1 end
    end
    assert(matched>=3,("Direction %d has only %d strokes in Studio role #%06x"):format(n,matched,expected))
  end
  function f.direction(n)
    local scale=math.min(1,width/270)
    local x=(72+(n-.5)*math.min(43,(math.max(width,270)-84)//4))*scale
    f.click(x,f.row("Direction")[2]+4)
  end
  return f,initial
end

for _,width in ipairs({220,255,530}) do
  local f,old=fixture(width)
  f.check(0)
  f.push("Use Color Ramp editor")
  f.check(1)
  local a=f.points()
  assert(#a==3 and not f.raw():find("\nK ") and #a[2].xKeys==0 and #a[2].rgbKeys==0)
  local mode,p=f.row("Space: RGB"),f.row("Position")
  local pointX=width/2
  local stripY=mode[2]-15
  local keyX=width-18*math.min(1,width/270)
  local posY=p[2]+4
  local colorY=f.row("Point Color…")[2]+4
  f.click(pointX,stripY)
  f.check(1)
  f.click(keyX,posY)
  f.check(2)
  assert(#f.points()[2].xKeys==1 and #f.points()[2].rgbKeys==0)
  f.time(2)
  f.click(keyX,colorY)
  f.check(3)
  assert(#f.points()[2].xKeys==1 and #f.points()[2].rgbKeys==1)
  f.frame(pointX,stripY,1)
  f.frame(pointX+width/8,stripY,1)
  f.check(3)
  f.frame(pointX+width/8,stripY)
  f.check(4)
  local moved=f.points()[2]
  assert(moved.id==a[2].id and #moved.xKeys==2 and moved.xKeys[2][2]>500000 and #moved.rgbKeys==1)
  f.push("Point Color…")
  f.input("0.12,0.34,0.56")
  f.push("RGB...")
  f.check(4)
  f.push("Apply")
  f.check(5)
  -- The merged HDR editor must not let this normalized stop use Fill's range.
  local exact=f.raw()
  f.push("Point Color…")
  f.input("1.25,-0.25,0.6")
  f.push("RGB...")
  f.row("R must be in [0, 1]")
  f.push("Apply")
  f.check(5)
  assert(f.raw()==exact)
  f.push("Cancel")
  local recolor=f.points()[2]
  assert(recolor.id==moved.id and recolor.rgbKeys[1][2][1]==.12 and recolor.xKeys[2][2]==moved.xKeys[2][2])
  f.menu(4)
  f.input("0.2,0.85")
  f.push("Interpolation: Linear")
  f.check(6)
  assert(f.points()[2].basis==2 and f.points()[2].u==200000 and f.points()[2].v==850000)
  f.menu(2)
  f.push("Space: RGB")
  f.check(7)
  assert(f.ramp().mode==1)
  local currentX=(16 + recolor.xKeys[2][2]/1e6*(math.max(width,270)-32))*math.min(1,width/270)
  local before=f.raw()
  f.frame(currentX,stripY,1)
  f.frame(width-3,stripY,1)
  f.frame(width-3,stripY)
  f.check(7)
  assert(f.raw()==before)
  f.click(width/4,stripY-9)
  f.check(8)
  assert(f.previews()>=3 and #f.points()==4 and f.points()[2].rgb[2]==.5 and f.points()[3].id==moved.id)
  f.push("Remove point")
  f.check(9)
  assert(#f.points()==3 and f.points()[2].id==moved.id and f.raw()~=old)
end

for _,failure in ipairs({"animated","linked","pivot","signed","hdr"}) do
  local f,before=fixture(530,failure)
  f.push("Use Color Ramp editor")
  f.check(0)
  assert(f.raw()==before)
end

local d={mode=0,points={model.point("a",0,{0,0,0}),model.point("b",300000,{1,0,0}),
  model.point("c",600000,{0,1,0}),model.point("d",1e6,{1,1,1})}}
assert(model.validate(d))
assert(model.change(d.points[2],"x",0,300000,true))
assert(model.change(d.points[2],"x",3,700000,false))
assert(model.change(d.points[3],"x",0,650000,true))
assert(model.change(d.points[3],"x",4,400000,false))
assert(not model.validate(d),"disjoint key time collision")
d.points[2].xKeys[2][2]=380000
assert(model.validate(d))
assert(model.change(d.points[2],"rgb",1,{0,.1,.3},true))
assert(model.change(d.points[2],"rgb",4,{.6,.7,.9},false))
local x,rgb=model.at(d.points[2],2)
assert(math.abs(x-353333.3333333333)<1e-6 and math.abs(rgb[1]-.2)<1e-12)
local pkt=editor.packet(d,2,model)
assert(pkt:find("b 353333%.3333333") and not pkt:find("b 353333 "))
print("Color Ramp: 220/255/530 physical widths; independent position/RGB keys, stable point IDs, single-writes, crossing rejection, handles, migration safety")

-- An existing fixed RPP has no P edge_mode. Merely opening it does not
-- change its bytes; the new choice is independent of Coverage and stop shape.
for _,width in ipairs({220,255,530}) do
  local f,old=fixture(width,nil,assert(defs["reamier.gradient_ramp"]))
  assert(not old:find("edge_mode",1,true))
  f.row("Edges")
  f.menu(1)
  f.pickChoice("Edges")
  assert(f.lastMenu()=="!Extend|Repeat|Mirror" and f.raw()==old)
  f.check(0)
  f.menu(2)
  f.pickChoice("Edges")
  f.check(1)
  assert(f.entry().params.edge_mode.base==1 and f.entry().params.coverage.base==0)
  f.pickChoice("Edges")
  assert(f.lastMenu()=="Extend|!Repeat|Mirror")
  f.check(1)
  f.pickChoice("Coverage")
  assert(f.lastMenu()=="!Input|Canvas")
  f.check(2)
  assert(f.entry().params.edge_mode.base==1 and f.entry().params.coverage.base==1)
  f.push("Use Color Ramp editor")
  f.check(3)
  local prior=f.ramp()
  f.menu(3)
  f.pickChoice("Edges")
  f.check(4)
  local after=f.ramp()
  assert(f.entry().params.edge_mode.base==2 and f.entry().params.coverage.base==1)
  assert(#prior.points==#after.points and prior.points[1].id==after.points[1].id and after.mode==0)
end
print("Gradient Ramp Edges at 220/255/530: inherited Extend/no-write, checked Repeat/Mirror, separate Coverage, one Undo per change and stable modern stop IDs")

for _,width in ipairs({220,255,530}) do
  local f=fixture(width,nil,assert(defs["reamier.gradient_ramp"]))
  local function angle(expected,count)
    local e=f.entry()
    assert(math.abs(e.params.angle_deg.base-expected)<1e-6,("expected %.9g got %.9g"):format(expected,e.params.angle_deg.base))
    assert(e.params.scale.base==1 and e.params.offset.base==0 and e.params.coverage.base==0 and e.params.edge_mode.base==0)
    f.check(count)
  end
  f.direction(3) angle(-180,1)
  f.direction(3) angle(0,2)
  f.direction(3) angle(-180,3)
  f.direction(1) angle(-90,4)
  f.direction(1) angle(90,5)
  f.direction(1) angle(-90,6)
  f.direction(2) angle(-29.357753543,7)
  f.direction(2) angle(150.642246457,8)
  f.direction(2) angle(-29.357753543,9)
  f.direction(4) angle(29.357753543,10)
  f.direction(4) angle(-150.642246457,11)
  f.direction(4) angle(29.357753543,12)
  f.size(100,100)
  f.direction(2) angle(-45,13)
  f.direction(2) angle(135,14)
  f.size(1080,1920)
  f.direction(4) angle(60.642246457,15)
  f.direction(4) angle(-119.357753543,16)
  f.size(nil)
  f.direction(2) angle(-119.357753543,16)
  f.direction(4) angle(-119.357753543,16)
  f.direction(3) angle(0,17)
  f.direction(3) angle(-180,18)
end
print("Four Gradient Ramp direction buttons: repeatable cardinals and aspect-aware diagonals, unavailable-size no-op and 220/255/530 px")
do
  local f=fixture(530,"angle-keys",assert(defs["reamier.gradient_ramp"]))
  f.direction(4)
  local first=f.entry().params.angle_deg
  assert(first.base==0 and #first.keys==3 and first.keys[1][1]==0 and first.keys[1][2]==10
    and first.keys[2][1]==1 and math.abs(first.keys[2][2]-29.357753543)<1e-7
    and first.keys[3][1]==2 and first.keys[3][2]==20)
  f.direction(4)
  local second=f.entry().params.angle_deg
  assert(#second.keys==3 and second.keys[2][1]==1 and math.abs(second.keys[2][2]+150.642246457)<1e-7
    and second.keys[1][2]==10 and second.keys[3][2]==20)
  f.check(2)
end
print("Direction updates only the playhead Angle key; surrounding and base values unchanged")

for _,width in ipairs({220,255,530}) do
  local f,old=fixture(width,nil,assert(defs["reamier.gradient_ramp"]))
  for _,mode in ipairs({"light","dark"}) do
    local p=theme.palette[mode]
    f.theme(mode)
    f.size(320,180)
    f.directionInk(1,p.text_primary)
    f.directionInk(3,p.accent_action)
    f.size(nil)
    f.directionInk(2,p.text_disabled)
    f.directionInk(4,p.text_disabled)
    assert(f.raw()==old)
    f.check(0)
  end
end
print("Direction strokes use normal, selected, and disabled Studio tokens in Light and Dark without an edit")
