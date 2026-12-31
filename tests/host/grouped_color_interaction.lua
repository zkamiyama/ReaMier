local typeValues=dofile("../tests/host/inline_keys.lua")
-- Actual deferred panel and bundled manifests, synthetic host/gfx.
local load=loadfile
local tools="../tools/"
local source=assert(load(tools.."point_effects.lua"))()
local video=assert(load(tools.."video_stack.lua"))()
local ui=assert(load(tools.."effect_ui.lua"))()
local defs={}
for _,d in ipairs(source) do
  ui.attach(tools,d)
  assert(not d.layoutError,d.layoutError)
  defs[d.plugin]=d
end
local map=assert(defs["reamier.gradient_map"])
local mixer=assert(defs["reamier.channel_mixer"])
assert(map.ui.colors[1]=="Low" and map.ui.colors[4]=="Middle" and map.ui.colors[7]=="High")
assert(map.ui.sceneLinearColors[1] and map.ui.sceneLinearColors[4] and map.ui.sceneLinearColors[7])
assert(defs["reamier.fill"].ui.sceneLinearColors[1] and not defs["reamier.chroma_key"].ui.sceneLinearColors[1])
assert(not ui.evaluate("color('Bad','low_r','arbitrary')",map,"ui"))
assert(next(mixer.ui.colors)==nil and next(defs["reamier.rgb_gain"].ui.colors)==nil)
assert(not ui.evaluate("color('Bad','red_r')",mixer,"ui"))
assert(not ui.evaluate("color('A','low_r')\ncolor('B','low_r')",map,"ui"))
assert(not ui.evaluate("color('Bad','middle_g')",map,"ui"))
local opacity={plugin="reamier.opacity",values={{key="value",initial=.5}}}
local transform={plugin="reamier.transform",values={
  {key="translate_x",initial=0},{key="translate_y",initial=0},
  {key="scale_x",initial=1},{key="scale_y",initial=1},{key="rotation_degrees",initial=0}}}
defs[opacity.plugin],defs[transform.plugin]=opacity,transform

local function fixture(width,effect,animated,seed)
  local colored=video.new(effect,"fixture-1")
  if seed then colored.params.low_r.base, colored.params.low_g.base, colored.params.low_b.base=table.unpack(seed) end
  if animated then video.put(colored.params.low_g,0,.15) video.put(colored.params.low_g,2,.35) end
  local raw=video.encode({colored,video.new(opacity,"opacity"),video.new(transform,"transform")})
  local original=raw
  local track,project,cursor,rev=1,101,1,100
  local writes,begins,ends,picks,menus=0,0,0,0,0
  local state,boxes,key,queued={}, {},0
  local inputResult,inputEdit,preview,captured,warning
  reaper={
    CountSelectedMediaItems=function() return 0 end,
    CountSelectedTracks=function() return 1 end,
    GetSelectedMediaItem=function() return nil end,
    GetSelectedTrack=function() return track end,
    GetTrackName=function() return true,"Color fixture" end,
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
    GetExtState=function(_,k) return state[k] or "" end,
    SetExtState=function(_,k,v) state[k]=v end,
    Undo_BeginBlock2=function() begins=begins+1 end,
    Undo_EndBlock2=function() ends=ends+1 end,
    MarkProjectDirty=function() end,
    UpdateArrange=function() end,
    atexit=function() end,
    defer=function(fn) queued=fn end,
    genGuid=function() return "{pick-"..(picks+1).."}" end,
    ReaMier_HdrColorChips=function(owner,values)
      assert(owner==project)
      captured=values
      return preview or "viewer"
    end,
    ReaMier_DecodeViewerSample=function(sample)
      return sample -- Native X11 and compiled host tests exercise the real transfer function.
    end,
    ReaMier_BeginViewerPick=function(owner,token)
      assert(owner==project)
      picks=picks+1
      state.viewerPick=token
      state.viewerPickReply=""
      return true
    end,
    ColorToNative=function(r,g,b) return (r<<16)|(g<<8)|b end,
    ColorFromNative=function(v) return v>>16,(v>>8)&255,v&255 end,
    GR_SelectColor=function() error("Unscoped system picker must not be invoked by a swatch") end,
    GetUserInputs=function() error("Unexpected native input") end,
    ShowMessageBox=function(msg) warning=msg end,
  }
  local function nop() end
  gfx={w=width,h=620,texth=14,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,setfont=nop,
    set=nop,rect=nop,gradrect=nop,line=nop,triangle=nop,circle=nop,update=nop,
    drawstr=function(s,_,right,bottom) boxes[s]={gfx.x,gfx.y,right,bottom} end,
    getchar=function(q) if q then return 7 end return key end,
    showmenu=function() error("Unexpected menu") end}
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then
      return function()
        return function() return function() return true end,nop end
      end
    end
    return load(path,...)
  end
  local ok,err=xpcall(assert(load(tools.."effect_controls.lua")),debug.traceback)
  loadfile=load
  assert(ok,err)
  local f={}
  local function frame(x,y,cap,k)
    boxes={}
    gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x,y,cap or 0,k or 0
    local fn=assert(queued) queued=nil fn()
  end
  function f.row(label) return boxes[label] end
  function f.press(label,x)
    local b=assert(boxes[label],label)
    frame(x,b[2]+3,1)
    frame(x,b[2]+3,0)
    if label=="RGB..." then
      assert(boxes["Low RGB"] and boxes.Red and boxes.Green and boxes.Blue)
      menus=menus+1
      if inputEdit then inputEdit() end
      typeValues(frame,inputResult)
      inputEdit,inputResult=nil,nil
    end
  end
  function f.payload() return raw end
  function f.curves() return video.decode(raw,defs,cursor)[1].params end
  function f.reply(string) state.viewerPickReply=string frame(0,0) end
  function f.replyOwn(rgb) f.reply((state.viewerPick or "").." "..rgb) end
  function f.frame(x,y,c,k) frame(x,y,c,k) end
  function f.change() rev=rev+1 end
  function f.cursor() cursor=cursor+.5 end
  function f.target() track=2 end
  function f.project() project=102 end
  function f.input(value,onOpen) inputResult,inputEdit=value,onOpen end
  function f.preview(value) preview=value frame(0,0) return captured end
  function f.warning() return warning end
  function f.check(n,count,s)
    assert(writes==n and begins==n and ends==n and picks==count,("got %d writes, %d Undo starts, %d Undo ends, %d picks"):format(writes,begins,ends,picks))
    if s then assert(menus==s) end
  end
  function f.original() return original end
  return f
end
for _,width in ipairs({255,530}) do
  local f=fixture(width,map)
  for _,label in ipairs({"Low","Middle","High","Pivot","Mix"}) do
    local b=assert(f.row(label),label.." absent at "..width)
    assert(b[1]>=0 and b[3]<=width and b[1]<b[3])
  end
  assert(not f.row("Low R") and not f.row("Low G") and not f.row("Low B"))
  assert(f.row("Low")[2]<f.row("Middle")[2] and f.row("Middle")[2]<f.row("High")[2])
  f.press("Low",15)
  assert(f.row("Low R") and f.row("Low G") and f.row("Low B") and not f.row("Middle R"))
  f.check(0,0,0)
  f.press("Low",15)
  f.press("Low",width-60)
  assert(f.row("Apply") and f.row("Cancel") and f.row("RGB..."))
  f.press("Cancel",width-36)
  f.check(0,0,0)

  f.press("Middle",width-22)
  f.check(0,1,0)
  f.reply("{wrong-token} linear 0.1 0.2 0.3")
  assert(f.payload()==f.original())
  f.replyOwn("linear 0.25 0.5 0.75")
  f.check(1,1,0)
  local curves=f.curves()
  assert(curves.middle_r.base==.25 and curves.middle_g.base==.5 and curves.middle_b.base==.75)
  assert(curves.low_r.base==0 and curves.high_r.base==1 and curves.mix.base==1)
  f.reply("{pick-1} linear 0.9 0.9 0.9")
  f.check(1,1,0) -- consume exactly one result
end

for _,name in ipairs({"change","cursor","target","project","escape"}) do
  local f=fixture(255,map)
  f.press("Low",230)
  f.check(0,1,0)
  if name=="escape" then f.frame(0,0,0,27) else f[name]() end
  f.reply("{pick-1} linear 0.4 0.5 0.6")
  f.check(0,1,0)
  assert(f.payload()==f.original(),name)
end

local animated=fixture(255,map,true)
local label="Low  [Keys]"
assert(animated.row(label) and not animated.row("Low G"))
animated.press(label,233)
animated.check(0,0,0)
animated.press(label,198)
assert(animated.row("Low R") and animated.row("Low G") and animated.row("Low B"))
assert(#animated.curves().low_g.keys==2 and animated.payload()==animated.original())

local matrix=fixture(530,mixer)
assert(not matrix.row("Red  [Keys]") and not matrix.row("Low") and matrix.row("Channel Mixer"))
print("Grouped Color rows and separate Pivot/Mix at 255/530 px; RGB expansion, animation retention, scoped one-Undo RGB pick and stale rejection passed")

local seed={.0312345678901234,.0612345678901234,.0912345678901234}
for _,width in ipairs({220,255,530}) do
  local f=fixture(width,map,nil,seed)
  local function open() f.press("Low",width-60) end
  local function click(label)
    local b=assert(f.row(label),label)
    f.press(label,b[1]+3)
  end
  open()
  click("Apply")
  f.check(0,0,0)
  assert(f.payload()==f.original(), "untouched apply must be byte-identical")
  open()
  click("RGB...")
  f.check(0,0,1)
  click("Apply")
  f.check(0,0,1)
  assert(f.payload()==f.original(), "untouched exact entry must be byte-identical")
  open()
  f.input("0.2,0.4,0.6")
  click("RGB...")
  f.check(0,0,2)
  click("Cancel")
  f.check(0,0,2)
  assert(f.payload()==f.original())
  open()
  f.input("0.2,0.4,0.6")
  click("RGB...")
  click("Apply")
  f.check(1,0,3)
  local c=f.curves()
  assert(c.low_r.base==.2 and c.low_g.base==.4 and c.low_b.base==.6 and c.middle_r.base==.9)
  open()
  local y=f.row("Low")[2]+47
  f.frame(52,y,1)
  f.frame(85,y+14,1)
  f.frame(85,y+14,0)
  f.check(1,0,3)
  assert(f.curves().low_r.base==.2, "drag is draft-only")
  click("Apply")
  f.check(2,0,3)
  assert(f.curves().low_r.base~=.2)
  open()
  f.input("0.6,0.7,0.8")
  click("RGB...")
  f.frame(0,0,0,27)
  assert(not f.row("Apply"))
  f.check(2,0,4)
end
local hdr=fixture(255,map,nil,{1.75,.0625,-.025})
hdr.press("Low",195)
hdr.press("Apply",111)
hdr.check(0,0,0)
assert(hdr.payload()==hdr.original(), "untouched visual picker cannot clip stored HDR/out-of-range values")
local stale=fixture(255,map)
stale.press("Low",195)
stale.input("0.2,0.4,0.6",stale.cursor)
stale.press("RGB...",21)
stale.frame(0,0)
assert(not stale.row("Apply"))
stale.check(0,0,1)
assert(stale.payload()==stale.original())
print("Seeded visual color draft: no-op Apply and exact entry, cancel/escape, unchanged HDR, one write for explicit apply, no stale retargeting")

local hdrEditor=fixture(255,map,nil,{1.5,-.25,.03125})
hdrEditor.press("Low",195)
local exact=hdrEditor.preview("ocio ACEScg 507fc0 957f20 1.5 2\nMonitor / Test / Warm")
assert(exact:match("^1.5 %-0.25 0.03125 1.5 %-0.25 0.03125$"))
assert(hdrEditor.row("Viewer OCIO • SDR preview"))
hdrEditor.input("2.25,-0.125,0.07")
hdrEditor.press("RGB...",20)
assert(hdrEditor.preview("error"):match("^1.5 %-0.25 0.03125 2.25 %-0.125 "))
assert(hdrEditor.row("Viewer transform unavailable"))
hdrEditor.check(0,0,1)
hdrEditor.press("Apply",111)
hdrEditor.check(1,0,1)
local c=hdrEditor.curves()
assert(c.low_r.base==2.25 and c.low_g.base==-.125 and c.low_b.base==.07)
local signedState=hdrEditor.payload()
hdrEditor.press("Use Color Ramp editor",32)
assert(hdrEditor.row("Signed or HDR values cannot be converted to normalized ramp points."))
assert(hdrEditor.payload()==signedState, "Normalization refusal changed authored signed values")
assert(not hdrEditor.curves().low_r.vector_range and hdrEditor.curves().low_r.bridge=="-",
  "Static HDR accidentally acquired an Arrange receiver")
for _,d in ipairs({defs["reamier.fill"],map}) do
  for start in pairs(d.ui.sceneLinearColors) do
    for j=start,start+2 do
      local p=d.values[j]
      assert(p.low==-65504 and p.high==65504 and not p.native_curve and not p.vector_curve,
        d.plugin.." reinterpreted a scene-linear channel as an Arrange receiver")
    end
  end
end
hdrEditor.check(1,0,1)
local untag=fixture(255,defs["reamier.chroma_key"])
untag.press("Key Color",195)
assert(untag.preview("ocio ACEScg 000000 000000 0 1\nUnused")==nil)
print("HDR color draft keeps signed working RGB, communicates current Viewer or error, blocks normalized variable-stop conversion")
