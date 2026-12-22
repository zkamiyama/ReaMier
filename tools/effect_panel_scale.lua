-- SPDX-License-Identifier: GPL-3.0-or-later
-- Scope: the Effect Controls canvas only. REAPER keeps ownership of DPI, dock
-- placement, native menus and dialogs. Other panels keep their original gfx.
local M={}
function M.viewport(w,h)
  if w>=220 and w<270 then return 270,math.floor(h*270/w),w,270 end
  return w,h,1,1
end

function M.new(raw)
  local w,h,num,den=0,0,1,1
  local lastW,lastH,fontName,fontSize,fontSlot,fontFlags
  local function paint(v) return v*num/den end
  local function logical(v) return v*den/num end
  local function setFont()
    if fontName then
      local size=math.max(1,math.floor(paint(fontSize)+.5))
      if fontFlags~=nil then raw.setfont(fontSlot,fontName,size,fontFlags)
      else raw.setfont(fontSlot,fontName,size) end
    end
  end
  local function refresh()
    local pw,ph=raw.w or 0,raw.h or 0
    if pw==lastW and ph==lastH then return false end
    lastW,lastH=pw,ph
    local oldNum,oldDen=num,den
    w,h,num,den=M.viewport(pw,ph)
    if oldNum~=num or oldDen~=den then setFont() end
    return true
  end

  local ops={}
  local function box(x,y,width,height)
    -- Integer physical pixel positions are included exactly when their inverse
    -- lies inside the half-open logical hit box. Adjacent fills share an edge.
    local left,top=math.ceil(paint(x)),math.ceil(paint(y))
    return left,top,math.ceil(paint(x+width))-left,math.ceil(paint(y+height))-top
  end
  function ops.rect(x,y,width,height,...)
    if num==den then return raw.rect(x,y,width,height,...) end
    x,y,width,height=box(x,y,width,height)
    if width>0 and height>0 then return raw.rect(x,y,width,height,...) end
  end
  function ops.gradrect(x,y,width,height,r,g,b,a,rx,gx,bx,ax,ry,gy,by,ay)
    if num==den then return raw.gradrect(x,y,width,height,r,g,b,a,rx,gx,bx,ax,ry,gy,by,ay) end
    local u,v,ww,hh=box(x,y,width,height)
    if ww<=0 or hh<=0 then return end
    local dx,dy=logical(u)-x,logical(v)-y
    rx,gx,bx,ax=rx or 0,gx or 0,bx or 0,ax or 0
    ry,gy,by,ay=ry or 0,gy or 0,by or 0,ay or 0
    return raw.gradrect(u,v,ww,hh,r+rx*dx+ry*dy,g+gx*dx+gy*dy,b+bx*dx+by*dy,a+ax*dx+ay*dy,
      logical(rx),logical(gx),logical(bx),logical(ax),logical(ry),logical(gy),logical(by),logical(ay))
  end
  function ops.line(x1,y1,x2,y2,...)
    return raw.line(paint(x1),paint(y1),paint(x2),paint(y2),...)
  end
  function ops.circle(x,y,radius,...)
    return raw.circle(paint(x),paint(y),paint(radius),...)
  end
  function ops.triangle(...)
    if num==den then return raw.triangle(...) end
    local points={...}
    for i,v in ipairs(points) do points[i]=paint(v) end
    return raw.triangle(table.unpack(points))
  end
  function ops.setfont(slot,name,size,flags)
    fontSlot,fontName,fontSize,fontFlags=slot,name,size,flags
    setFont()
  end
  function ops.drawstr(str,flags,right,bottom)
    if right then return raw.drawstr(str,flags,paint(right),paint(bottom)) end
    if flags then return raw.drawstr(str,flags) end
    return raw.drawstr(str)
  end
  function ops.measurestr(str)
    local width,height=raw.measurestr(str)
    return logical(width),height and logical(height)
  end
  function ops.clienttoscreen(x,y)
    return raw.clienttoscreen(paint(x),paint(y))
  end
  local scaled=setmetatable({},{
    __index=function(_,k)
      if k=="w" then return w end
      if k=="h" then return h end
      local native=raw[k]
      if native~=nil then
        if k=="x" or k=="y" or k=="mouse_x" or k=="mouse_y" or k=="texth" then return logical(native) end
        return ops[k] or native
      end
    end,
    __newindex=function(_,k,v)
      raw[k]=(k=="x" or k=="y") and paint(v) or v
    end,
  })
  return scaled,refresh
end
return M
