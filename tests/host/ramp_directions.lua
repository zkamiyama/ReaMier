local dirs=assert(loadfile("../tools/ramp_directions.lua"))()
local n=0
for line in io.lines(assert(arg[1])) do
  local before,after=line:match("^(%-?%d+) (%-?%d+)$")
  assert(dirs.reverse(tonumber(before))==tonumber(after),line)
  n=n+1
end
assert(n==27)
local function close(x,y) assert(math.abs(x-y)<1e-8) end
for _,case in ipairs({{1920,1080,29.35775354279127},{1080,1920,60.64224645720873},{500,500,45}}) do
  local w,h,theta=table.unpack(case)
  local expected={-90,-theta,0,theta}
  for i,b in ipairs(dirs.buttons) do
    local a,selected=dirs.choice(b,12.34,w,h)
    assert(not selected); close(a,expected[i])
    local opposite,active=dirs.choice(b,a,w,h)
    assert(active); close(opposite,dirs.reverse(a))
    close(dirs.choice(b,opposite,w,h),a)
  end
  close(dirs.choice(dirs.buttons[2],-theta+.0001,w,h),dirs.reverse(-theta))
end
assert(#dirs.buttons==4)
assert(not dirs.canvas("invalid"))
assert(not dirs.canvas("0 1080"))
assert(not dirs.canvas("9999999999 1080"))
assert(not dirs.choice(dirs.buttons[2],0,nil,nil))
assert(not dirs.choice(dirs.buttons[4],0,nil,nil))
assert(dirs.choice(dirs.buttons[1],-90,nil,nil)==90)
assert(dirs.choice(dirs.buttons[3],0,nil,nil)==-180)
print("27 Lean reversal cases and four independent forward/opposite/forward cycles, three aspects and unavailable dimensions")
