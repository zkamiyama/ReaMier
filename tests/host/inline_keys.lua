-- Drive the real deferred inline editor through its keyboard path.
return function(frame,values)
  local function press(key) frame(-1,-1,0,key) end
  if values then
    local first=true
    for value in values:gmatch("[^,]+") do
      if not first then press(9) end
      first=false
      press(1)
      for _,code in utf8.codes(value) do press(code<128 and code or (117<<24)|code) end
    end
  end
  press(13)
  press(0)
end
