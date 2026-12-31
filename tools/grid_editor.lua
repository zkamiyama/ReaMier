-- SPDX-License-Identifier: GPL-3.0-or-later
local M={}
function M.resize(old,w,h)
  assert(w%1==0 and h%1==0 and w>=2 and w<=64 and h>=2 and h<=64)
  local g={w=w,h=h,channels=old.channels}
  for y=0,h-1 do
    local v=y*(old.h-1)/(h-1)
    local j=math.min(math.floor(v),old.h-2)
    for x=0,w-1 do
      local u=x*(old.w-1)/(w-1)
      local i=math.min(math.floor(u),old.w-2)
      for c=1,g.channels do
        local function line(row)
          local n=(row*old.w+i)*g.channels+c
          return old[n]+(u-i)*(old[n+g.channels]-old[n])
        end
        local a=line(j)
        g[#g+1]=math.max(g.channels==2 and -1 or 0,math.min(1,a+(v-j)*(line(j+1)-a)))
      end
    end
  end
  return g
end
function M.draw(ui,grid,x,y,width,height,click,commit,ink)
  local dx,dy=width/grid.w,height/grid.h
  for j=0,grid.h-1 do
    for i=0,grid.w-1 do
      local n=(j*grid.w+i)*grid.channels+1
      local left,top=x+dx*i,y+dy*j
      if grid.channels==3 then
        ui.set(grid[n],grid[n+1],grid[n+2],1)
      else
        if ink then ink("surface_input") else ui.set(.14,.17,.22,1) end
      end
      ui.rect(left,top,math.max(1,dx-1),math.max(1,dy-1))
      if grid.channels==2 then
        if ink then ink("accent_action") else ui.set(.4,.9,1,1) end
        local cx,cy=left+dx*.5,top+dy*.5
        ui.line(cx,cy,cx+grid[n]*dx*.5,cy+grid[n+1]*dy*.5)
        ui.circle(cx,cy,1,true)
      end
    end
  end
  if click then
    local i,j=math.floor((ui.mouse_x-x)/dx),math.floor((ui.mouse_y-y)/dy)
    if i>=0 and i<grid.w and j>=0 and j<grid.h then commit((j*grid.w+i)*grid.channels+1) end
  end
end
return M
