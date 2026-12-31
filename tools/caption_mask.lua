-- SPDX-License-Identifier: GPL-3.0-or-later
local function clamp(v,a,b) return math.max(a,math.min(v,b)) end
local function captionMask(g,text,font)
  assert(#font>0 and #font<=256 and #text>0 and #text<=4096 and utf8.len(text) and utf8.len(font),
    "Enter a font and a non-empty UTF-8 string.")
  local dest,x,y,mode=g.dest,g.x,g.y,g.mode
  local ok,result=pcall(function()
    local w,h
    for size=96,8,-4 do
      g.setfont(2,font,size)
      w,h=g.measurestr(text)
      w,h=math.ceil(w)+4,math.ceil(h)+4
      if w<=1024 and h<=128 then break end
    end
    assert(w<=1024 and h<=128,"Text is too wide for a 1024 x 128 mask.")
    g.setimgdim(900,w,h)
    local rw,rh=g.getimgdim(900)
    assert(rw==w and rh==h,"Could not allocate text mask.")
    g.dest,g.mode=900,0
    g.set(0,0,0,1)
    g.rect(0,0,w,h,1)
    g.set(1,1,1,1)
    g.x,g.y=2,2
    g.drawstr(text)
    local alpha={}
    for j=0,h-1 do
      for i=0,w-1 do
        g.x,g.y=i,j
        local r,gc,b=g.getpixel()
        alpha[#alpha+1]=("%02x"):format(math.floor(clamp((r+gc+b)/3,0,1)*255+.5))
      end
    end
    return {text=text,font=font,w=w,h=h,mask=table.concat(alpha)}
  end)
  g.dest,g.x,g.y,g.mode=dest,x,y,mode
  g.setimgdim(900,-1,-1)
  g.setfont(1)
  if not ok then error(result,0) end
  return result
end
return captionMask
