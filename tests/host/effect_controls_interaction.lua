-- Run the actual deferred Effect Controls loop with a scratch REAPER/gfx facade.
-- Nothing in this test drives a real REAPER process or accesses user projects.
local realLoad=loadfile
local video=assert(realLoad("../tools/video_stack.lua"))()
local field="P_EXT:ReaMier.videoStack"
local opacity={plugin="reamier.opacity",values={{key="value",initial=.5}}}
local transform={plugin="reamier.transform",values={
  {key="translate_x",initial=0},{key="translate_y",initial=0},
  {key="scale_x",initial=1},{key="scale_y",initial=1},{key="rotation_degrees",initial=0}}}
local initial=video.encode({video.new(opacity,"opacity-1"),video.new(transform,"transform-1")})

local function fixture(width)
  local selected,revision,writes,begins,ends=1,200,0,0,0
  local states,scratch={[1]=initial,[2]=initial},{}
  local queued,drawn={},{}
  local key,menu=0,0
  local project={}
  reaper={
    GetSelectedMediaItem=function() return nil end,
    GetSelectedTrack=function() return selected end,
    GetTrackName=function(track) return true,("素材 %d"):format(track) end,
    GetTrackGUID=function(track) return "track-"..track end,
    GetCursorPosition=function() return 0 end,
    EnumProjects=function() return project end,
    GetProjectStateChangeCount=function() return revision end,
    TrackFX_GetCount=function() return 0 end,
    GetSetMediaTrackInfo_String=function(track,k,data,write)
      if k=="P_EXT:ReaMier.kind" then return true,"video" end
      if k==field then
        if write then states[track]=data revision=revision+1 writes=writes+1 end
        return true,states[track]
      end
      return true,""
    end,
    GetExtState=function(_,k) return scratch[k] or "" end,
    SetExtState=function(_,k,v) scratch[k]=v end,
    Undo_BeginBlock2=function(p) assert(p==project) begins=begins+1 end,
    Undo_EndBlock2=function(p) assert(p==project) ends=ends+1 end,
    UpdateArrange=function() end, MarkProjectDirty=function() end,
    ShowMessageBox=function(msg) error(msg) end,
    atexit=function() end,
    defer=function(fn) queued[#queued+1]=fn end,
  }
  gfx={w=width,h=600,mouse_x=0,mouse_y=0,mouse_cap=0,mouse_wheel=0,
    setfont=function() end,rect=function() end,set=function() end,update=function() end,
    circle=function() end,line=function() end,
    drawstr=function(str) drawn[str]=true end,
    getchar=function() local k=key key=0 return k end,
    showmenu=function(text) assert(text:find("Transform",1,true)) menu=menu+1 return 0 end,
  }
  loadfile=function(path,...)
    if path:match("workspace%.lua$") then return function(mode)
      assert(mode=="layout")
      return function() return function() return true end,function() end end
    end end
    return realLoad(path,...)
  end
  local ok,err=pcall(assert(realLoad("../tools/effect_controls.lua")))
  loadfile=realLoad
  assert(ok,err)
  return {
    frame=function(x,y,down,k)
      gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap,key=x,y,down and 1 or 0,k or 0
      for k in pairs(drawn) do drawn[k]=nil end
      local nextFrame=assert(table.remove(queued,1))
      nextFrame()
    end,
    select=function(track) selected=track end,
    width=function(px) gfx.w=px end,
    check=function(w,b,e)
      assert(writes==w and begins==b and ends==e,("writes %d undo begin %d end %d"):format(writes,begins,ends))
    end,
    scrub=function() return scratch.scrub or "" end,
    state=function(t) return video.decode(states[t],{[opacity.plugin]=opacity,[transform.plugin]=transform},0)[1] end,
    drawn=drawn,menus=function() return menu end,
  }
end

local narrow=fixture(280)
assert(narrow.drawn["Track   素材 1"] and narrow.drawn["+ Add effect..."])
narrow.frame(40,55,true)
assert(narrow.menus()==1,"the narrow add menu is reachable")
narrow.frame(0,0,false)
-- First effect header y=76; first label y=101; value y=125 in a narrow dock.
narrow.frame(87,131,true)
narrow.frame(105,131,true)
assert(narrow.scrub():match("200 track track%-1 track%-1 opacity%-1 reamier%.opacity value "))
narrow.check(0,0,0)
narrow.frame(107,131,false)
assert(narrow.scrub()=="" and narrow.state(1).params.value.base>.5)
narrow.check(1,1,1)
-- Cancel a second preview while pressed and then release. No persistent mutation.
narrow.frame(89,131,true)
narrow.frame(73,131,true)
assert(narrow.scrub()~="")
narrow.frame(73,131,true,27)
narrow.frame(73,131,false)
assert(narrow.scrub()=="")
narrow.check(1,1,1)
-- A collapse below the minimum cancels; growing again cannot release stale input.
narrow.frame(90,131,true)
narrow.frame(71,131,true)
assert(narrow.scrub()~="")
narrow.width(180)
narrow.frame(71,131,true)
assert(narrow.scrub()=="" and narrow.drawn["Widen Effect Controls"])
narrow.width(280)
narrow.frame(71,131,false)
narrow.check(1,1,1)
-- Changing the selected track during a drag cannot commit to either target.
narrow.frame(90,131,true)
narrow.frame(71,131,true)
assert(narrow.scrub()~="")
narrow.select(2)
narrow.frame(71,131,false)
assert(narrow.scrub()=="" and narrow.state(2).params.value.base==.5)
narrow.check(1,1,1)
-- Diamond belongs to its own hit region and records a key without editing the value.
narrow.frame(222,131,true)
assert(#narrow.state(2).params.value.keys==1 and narrow.state(2).params.value.base==.5)
narrow.check(2,2,2)
narrow.frame(0,0,false)
-- Resting wide layout uses a single row. Click then keyboard edit and confirm once.
local wide=fixture(490)
wide.frame(320,107,true)
wide.frame(320,107,false)
wide.frame(320,107,false,string.byte("0"))
wide.frame(320,107,false,string.byte("."))
wide.frame(320,107,false,string.byte("2"))
wide.check(0,0,0)
wide.frame(320,107,false,13)
assert(wide.state(1).params.value.base==.2)
wide.check(1,1,1)
print("Effect Controls narrow/wide pointer paths: preview, commit, cancel, stale target, key, menu and inline typing passed")
