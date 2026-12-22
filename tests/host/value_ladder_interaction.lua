-- Real Lua production loop, with only the REAPER project and paint calls faked.
local load=loadfile
local video=assert(load("../tools/video_stack.lua"))()
local field="P_EXT:ReaMier.videoStack"
local transform={plugin="reamier.transform",values={
  {key="translate_x",initial=0},{key="translate_y",initial=0},
  {key="scale_x",initial=1},{key="scale_y",initial=1},{key="rotation_degrees",initial=0}}}
local opacity={plugin="reamier.opacity",values={{key="value",initial=.5}}}
local function fixture(width,height,disc,min,max,base,published)
  local def={plugin="reamier.ladder_fixture",name="Fixture",values={{
    key="value",label="Fixture value",initial=base,low=min,high=max,discrete=disc,choices={},native_curve=true}}}
  local entry=video.new(def,"ladder-1")
  if published then entry.params.value.bridge="{missing-fixture}" end
  local stack=video.encode({entry,video.new(transform,"transform-1"),video.new(opacity,"opacity-1")})
  local defs={[def.plugin]=def,[transform.plugin]=transform,[opacity.plugin]=opacity}
  local picked,project,revision,cursor=1,"root",100,0
  local values={[1]=stack,[2]=stack}
  local writes,undoBegin,undoEnd=0,0,0
  local state,paint,rect={},{},{}
  local queued,key,flags=nil,0,7
  reaper={
    CountSelectedMediaItems=function() return 0 end,
    CountSelectedTracks=function() return 1 end,
    GetSelectedMediaItem=function() return nil end,
    GetSelectedTrack=function() return picked end,
    GetTrackName=function() return true,"Ladder fixture" end,
    GetTrackGUID=function(n) return "track-"..n end,
    GetCursorPosition=function() return cursor end,
    EnumProjects=function() return project end,
    GetProjectStateChangeCount=function() return revision end,
    TrackFX_GetCount=function() return 0 end,
    GetSetMediaTrackInfo_String=function(n,k,v,write)
      if k=="P_EXT:ReaMier.kind" then return true,"video" end
      if k~=field then return true,"" end
      if write then values[n]=v; revision=revision+1; writes=writes+1 end
      return true,values[n]
    end,
    GetExtState=function(_,k) return state[k] or "" end,
    SetExtState=function(_,k,v) state[k]=v end,
    MarkProjectDirty=function() end, UpdateArrange=function() end,
    Undo_BeginBlock2=function(p) assert(p==project) undoBegin=undoBegin+1 end,
    Undo_EndBlock2=function(p) assert(p==project) undoEnd=undoEnd+1 end,
    defer=function(fn) assert(not queued) queued=fn end,
    atexit=function() end, ShowMessageBox=function(msg) error(msg) end,
  }
  local function noop() end
  gfx={w=width,h=height,texth=14,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,
    setfont=noop,set=noop,update=noop,circle=noop,line=noop,triangle=noop,
    rect=function(x,y,w,h,fill) rect[#rect+1]={x,y,w,h,fill} end,
    drawstr=function(s,_,right,bottom) paint[#paint+1]={s,gfx.x,gfx.y,right,bottom} end,
    getchar=function(query) if query==65537 then return flags end return key end,
    showmenu=function() error("Unexpected menu during edit") end}
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then return function(mode)
      assert(mode=="layout")
      return function() return function() return true end,function() end end
    end end
    if path:match("point_effects%.lua$") then return function() return {def} end end
    return load(path,...)
  end
  local ok,err=xpcall(assert(load("../tools/effect_controls.lua")),debug.traceback)
  loadfile=load
  assert(ok,err)
  local f={}
  function f.frame(x,y,buttons,k)
    gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x,y,buttons,k or 0
    paint,rect={},{}
    local fn=assert(queued) queued=nil fn()
  end
  function f.assertCount(n)
    assert(writes==n and undoBegin==n and undoEnd==n,("%d writes/%d begin/%d end, expected %d"):format(writes,undoBegin,undoEnd,n))
  end
  function f.base(n) return video.decode(values[n or 1],defs,0)[1].params.value.base end
  function f.preview()
    local message=state.scrub or ""
    if message~="" then
      assert(message:match("^[0-9]+ track track%-1 track%-1 ladder%-1 reamier%.ladder_fixture value "))
      return tonumber(message:match("([^ ]+)$"))
    end
  end
  function f.overlay(expected)
    for _,bounds in ipairs(rect) do
      local scale=gfx.w>=220 and gfx.w<270 and gfx.w/270 or 1
      if math.abs(bounds[3]-104*scale)<1 and bounds[5]==0 then
        local x,y,w,h=table.unpack(bounds)
        assert(x>=math.ceil(2*scale) and y>=math.ceil(2*scale) and x+w<=gfx.w-1 and y+h<=gfx.h-1)
        if scale==1 then assert(x+w<=gfx.w-2 and y+h<=gfx.h-2) end
        local items={}
        for _,p in ipairs(paint) do
          if p[2]>=x and p[2]<=x+w and p[3]>=y and p[3]<=y+h then items[p[1]]=true end
        end
        for _,label in ipairs(expected) do assert(items[label],"Missing ladder label: "..label) end
        return true
      end
    end
    assert(not expected or #expected==0,"Ladder was not visible")
    return false
  end
  function f.set(change)
    if change=="target" then picked=2
    elseif change=="tab" then project="another"
    elseif change=="revision" then revision=revision+7
    elseif change=="cursor" then cursor=1
    elseif change=="focus" then flags=5
    elseif change=="width" then gfx.w=gfx.w-1
    elseif change=="height" then gfx.h=gfx.h-1 end
  end
  return f
end

local function nearly(a,b) assert(a and math.abs(a-b)<1e-10,tostring(a).." is not "..b) end
local m=fixture(280,345,false,0,1,.5)
m.frame(160,110,64)
assert(m.overlay({"100","10","1","0.1","0.01","0.001","0.0001","0.5"}) and not m.preview())
m.frame(163,110,64)
assert(not m.preview()) -- fractional tick does not publish
m.frame(164,110,64)
nearly(m.preview(),.51)
m.frame(250,92,64) -- diagonal rung switch rebases, does not jump by 86 px
nearly(m.preview(),.51)
m.frame(254,92,64)
nearly(m.preview(),.61)
m.assertCount(0)
m.frame(254,92,0)
nearly(m.base(),.61)
assert(not m.preview() and not m.overlay({}))
m.frame(254,92,0)
m.assertCount(1)

local click=fixture(490,155,false,0,1,.5)
click.frame(377,110,64)
assert(click.overlay({"100","0.0001"}))
click.frame(377,110,0)
click.assertCount(0)
click.frame(419,110,64) -- previous-key slot, not the numeric control
assert(not click.overlay({}))
click.frame(300,110,64) -- dragging *into* a numeric field cannot start it
assert(not click.overlay({}))
click.frame(300,110,0)
click.assertCount(0)

for _,kind in ipairs({"target","tab","revision","cursor","focus","width","height","escape","right","left"}) do
  local f=fixture(490,170,false,0,1,.5)
  f.frame(365,110,64)
  f.frame(381,110,64)
  nearly(f.preview(),.54)
  f.set(kind)
  f.frame(381,110,kind=="right" and 66 or kind=="left" and 65 or 0,kind=="escape" and 27 or 0)
  f.frame(381,110,0)
  assert(not f.preview() and not f.overlay({}),kind)
  nearly(f.base(),.5)
  nearly(f.base(2),.5)
  f.assertCount(0)
end

local integer=fixture(280,345,true,0,20,5)
integer.frame(160,110,64)
assert(integer.overlay({"100","10","1","5"}))
integer.frame(156,110,64)
nearly(integer.preview(),4)
integer.frame(0,110,64)
nearly(integer.preview(),0)
integer.frame(4,110,64)
nearly(integer.preview(),1) -- can move off the bound in one tick
integer.frame(4,110,0)
nearly(integer.base(),1)
integer.assertCount(1)

local tiny=fixture(280,345,false,0,.000001,.0000005)
tiny.frame(160,110,64)
tiny.frame(164,110,64)
nearly(tiny.preview(),.00000051)
tiny.frame(164,110,0)
nearly(tiny.base(),.00000051)
tiny.assertCount(1)

local linked=fixture(280,345,false,0,1,.5,true)
linked.frame(160,110,64)
linked.frame(168,110,64)
linked.frame(168,110,0)
linked.assertCount(0)
assert(not linked.preview() and not linked.overlay({}))

local short=fixture(280,145,false,0,1,.5)
short.frame(160,110,64)
short.frame(168,110,64)
short.frame(168,110,0)
short.assertCount(0)
assert(not short.preview() and not short.overlay({}))
print("Value Ladder signed ticks, safe rebasing, bounded popup, stale/no-op and one-Undo commit passed")

for _,width in ipairs({220,255,530}) do
  local f=fixture(width,345,false,0,1,.5)
  local scale=width<270 and width/270 or 1
  local x,y=math.ceil((width<270 and 155 or 410)*scale),math.ceil(110*scale)
  f.frame(x,y,64)
  assert(f.overlay({"1","0.01","0.5"}))
  f.frame(x+math.ceil(4*scale),y,64)
  nearly(f.preview(),.51)
  f.assertCount(0)
  f.frame(x+math.ceil(4*scale),y,0)
  f.assertCount(1)
  nearly(f.base(),.51)
end
print("Scaled Value Ladder selects one logical tick and commits one Undo at 220/255/530 px")
