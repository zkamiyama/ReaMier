-- SPDX-License-Identifier: GPL-3.0-or-later
-- Parse only literal declarations. No Lua chunk or project text is executed.
local M={}
-- Hide only controls excluded by the selected algorithm. A bridged selector
-- may be evaluated by REAPER, so leave all controls accessible in that case.
local modes={
  ["reamier.shadow"]={"mode",center_x=1,center_y=1,angle_deg=0},
  ["reamier.warp"]={"shape",phase=1},
  ["reamier.surface_projection"]={"shape",perspective={2,3}},
  ["reamier.fractal"]={"type",constant_x=1,constant_y=1},
  ["reamier.image_tiles"]={"mode",progress={1,2},seed={1,2},angle_deg=1},
  ["reamier.readout"]={"mode",value=1},
  ["reamier.audio_display"]={"mode",width_px=0}
}
function M.active(entry,key,pos,evaluate)
  local rule=modes[entry.def.plugin]
  if not rule or rule[key]==nil then return true end
  local curve=entry.params[rule[1]]
  if not curve or curve.bridge~="-" or curve.target then return true end
  local mode=math.floor(evaluate(curve,pos,true)+.5)
  local allowed=rule[key]
  if type(allowed)=="number" then return mode==allowed end
  return mode==allowed[1] or mode==allowed[2]
end

local conditions={
  ["reamier.contrast"]={pivot="Change Amount from 1 to see the pivot."},
  ["reamier.gradient_ramp"]={edge_mode="Reduce Scale or shift Offset to reveal the edges."},
  ["reamier.mirror"]={center_y="Rotate the mirror away from a vertical axis."},
  ["reamier.audio_display"]={amount="Select audio or set a nonzero band."},
  ["reamier.difference_matte"]={threshold="Select a different Map Track.",feather="Select a different Map Track."},
  ["reamier.edge_color_extend"]={radius="Use partially transparent pixels below Threshold."},
  ["reamier.color_dip"]={map_track="The destination appears after 50% completion.",feather="Ease the approach to and departure from the dip color."}
}
function M.tip(plugin,key,label)
  local hint=conditions[plugin] and conditions[plugin][key]
  if key=="edges" then hint="Affects samples outside the input image." end
  if plugin=="reamier.strobe" then hint="The flash is visible during the active part of each cycle." end
  return hint and (label.." — "..hint) or label
end
local overlays={alpha=1,clipping=2,edges=3,histogram=4,motion=5,package=6}
local function key(def)
  return assert(def.plugin:match("^reamier%.([a-z][a-z0-9_]*)$"))
end
function M.evaluate(source,def,kind)
  if #source>16384 or not utf8.len(source) then return nil end
  local fields,out={},{}
  for n,d in ipairs(def.values) do fields[d.key]=n end
  local colorUsed={}
  if kind=="ui" then out.groups={} out.wheels={} out.pads={} out.colors={} out.sceneLinearColors={} end
  for line in source:gmatch("[^\r\n]+") do
    if not line:match("^%s*$") and not line:match("^%s*%-%-") then
      local op,a,b=line:match("^%s*(%a+)%('%s*([^%c'|]+)'%s*,%s*'([%w_]+)'%)%s*$")
      local colorLabel,colorField=line:match("^%s*color%('%s*([^%c'|]+)'%s*,%s*'([%w_]+)'%s*,%s*'scene_linear'%)%s*$")
      if colorLabel then op,a,b="color",colorLabel,colorField end
      local editor=line:match("^%s*editor%('(%a+)'%)%s*$")
      local mode=line:match("^%s*overlay%('(%a+)'%)%s*$")
      if kind=="viewer" and overlays[mode] and not out.overlay then
        out.overlay=overlays[mode]
      elseif kind=="viewer" and op=="point" and fields[a] and fields[b]==fields[a]+1 and not out[a] then
        out[a]=b
      elseif kind=="ui" and op=="pad" and fields[a] and fields[b] and a~=b and #out.pads<4 then
        if def.values[fields[a]].discrete or def.values[fields[b]].discrete then return nil end
        out.pads[#out.pads+1]={x=fields[a],y=fields[b]}
      elseif kind=="ui" and op=="wheel" and fields[b] and #out.wheels<3 then
        local n=fields[b]
        local prefix=b:match("^(.*_)r$")
        if not prefix or not def.values[n+2] or def.values[n+1].key~=prefix.."g" or
           def.values[n+2].key~=prefix.."b" then return nil end
        out.wheels[#out.wheels+1]={index=n,label=a}
      elseif kind=="ui" and op=="color" and fields[b] and #a<=64 and def.editor~="matrix" then
        local n=fields[b]
        local p,q,r=def.values[n],def.values[n+1],def.values[n+2]
        local suffix=b:match("^(.*_)r$") or b:match("^(.*_)red$")
        local g,blue
        if b=="red" then g,blue="green","blue"
        elseif suffix and b==suffix.."r" then g,blue=suffix.."g",suffix.."b"
        elseif suffix then g,blue=suffix.."green",suffix.."blue" end
        if not q or not r or q.key~=g or r.key~=blue or p.discrete or q.discrete or r.discrete
            or colorUsed[n] or colorUsed[n+1] or colorUsed[n+2] then return nil end
        out.colors[n]=a
        out.sceneLinearColors[n]=colorLabel~=nil
        for j=n,n+2 do colorUsed[j]=true end
      elseif kind=="ui" and op=="group" and fields[b] and not out.groups[b] then
        out.groups[b]=a
      elseif kind=="ui" and editor and def.editor==editor and not out.editor then
        out.editor=editor
      else return nil end
    end
  end
  return out
end
local function read(path)
  local file=io.open(path,"rb")
  if not file then return end
  local source=file:read(16385) or ""
  file:close()
  return source
end
function M.attach(directory,def,profile,reader)
  reader=reader or read
  def.layoutError=nil
  for _,kind in ipairs({"ui","viewer"}) do
    local suffix="effects/"..key(def).."/"..kind..".lua"
    local function loadLayout(path)
      local source=reader(path)
      if source==nil then return end
      local result=M.evaluate(source,def,kind)
      if not result then def.layoutError=path end
      return result
    end
    def[kind]=(profile and loadLayout(profile..suffix)) or loadLayout(directory..suffix) or M.evaluate("",def,kind)
  end
end
return M
