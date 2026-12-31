-- SPDX-License-Identifier: GPL-3.0-or-later
-- UI-neutral migration and gestures. The graph receives sampled RGB from the
-- native Slang evaluator, not a second color interpolation implementation.
local M={}
function M.upgrade(entry,get,id,model)
  if entry.frames then return nil,"Legacy shape keys are retained. Cannot convert an animated shape without baking." end
  local data={mode=0,points={}}
  if entry.stops then
    for _,p in ipairs(entry.stops) do
      if p.auto or p.profile then return nil,"This legacy stop geometry cannot be converted losslessly." end
      data.points[#data.points+1]=model.point(p.id,p.x,{p.r,p.g,p.b},p.outgoing and 2 or 0,p.outgoing,p.incoming)
    end
  else
    local isMap=entry.def.plugin=="reamier.gradient_map"
    local fields=isMap and {"low","middle","high"} or {"start","end"}
    local function param(key)
      local k=assert(entry.params[key])
      if #k.keys>0 or k.bridge~="-" or k.target then return end
      return get(key)
    end
    local positions={0,model.unit}
    if isMap then
      local pivot=param("pivot")
      if not pivot then return nil,"Animated or linked ramp parameters cannot be converted without baking." end
      local x=math.floor(pivot*model.unit+.5)
      if math.abs(x/model.unit-pivot)>1e-12 then return nil,"Pivot exceeds point precision. The original ramp was not changed." end
      positions={0,x,model.unit}
    end
    for i,key in ipairs(fields) do
      local rgb={param(key.."_r"),param(key.."_g"),param(key.."_b")}
      for j=1,3 do
        if rgb[j]==nil then return nil,"Animated or linked ramp parameters cannot be converted without baking." end
        if rgb[j]<0 or rgb[j]>1 then return nil,"Signed or HDR values cannot be converted to normalized ramp points." end
      end
      data.points[i]=model.point(id(""),positions[i],rgb)
    end
  end
  local ok,message=model.validate(data)
  if not ok then return nil,message end
  return data
end

function M.packet(data,time,model)
  local points={}
  for _,point in ipairs(data.points) do
    local x,rgb=model.at(point,time)
    -- Renderer receives continuous temporal positions. Preview wire stores
    -- evaluated microticks at full precision (never persisted as authored positions).
    points[#points+1]=table.concat({point.id,("%.17g"):format(x),("%.17g"):format(rgb[1]),
      ("%.17g"):format(rgb[2]),("%.17g"):format(rgb[3]),point.basis,point.u,point.v}," ")
  end
  return data.mode.." "..#points.." "..table.concat(points," ")
end
function M.paint(g,x,y,width,height,clipTop,clipBottom,response,data,time,selected,model,ink)
  if y>=clipBottom or y+height+9<clipTop then return end
  local top,bottom=math.max(clipTop,y),math.min(clipBottom,y+height)
  if ink then ink("surface_input") else g.set(.09,.10,.12,1) end
  if bottom>top then g.rect(x,top,width,bottom-top) end
  local n=math.floor(#response/6)
  for i=0,n-1 do
    if top>=bottom then break end
    local k=i*6+1
    local rgb=tonumber(response:sub(k,k+5),16)
    if not rgb then break end
    g.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
    local left,right=math.floor(i*width/n),math.floor((i+1)*width/n)
    g.rect(x+left,top,right-left,bottom-top)
  end
  local py=y+height
  if py<clipTop or py+8>=clipBottom then return end
  for _,point in ipairs(data.points) do
    local at=model.at(point,time)
    local px=x+at/model.unit*width
    if ink then ink(selected==point.id and "accent_action" or "text_disabled")
    elseif selected==point.id then g.set(.57,.78,1,1) else g.set(.63,.67,.72,1) end
    g.triangle(px,py,px-4,py+7,px+4,py+7)
  end
end
function M.nearest(data,x,width,time,selected,model)
  local nearest,dist=nil,7
  for _,point in ipairs(data.points) do
    local at=model.at(point,time)
    local d=math.abs(x-at/model.unit*width)
    if d<dist or nearest and d==dist and selected==point.id then nearest,dist=point,d end
  end
  return nearest
end
return M

