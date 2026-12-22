-- Compare the production Lua gate with the Lean oracle, separately from C++.
reaper={}
local impl=assert(loadfile("../tools/effect_controls.lua"))("test")
local count=0
for line in io.lines(arg[1]) do
  local a,b,c,d,result=line:match("^([01]) ([01]) ([01]) ([01]) ([01])$")
  assert(a and impl.numericCommit(a=="1",b=="1",c=="1",d=="1")== (result=="1"),line)
  count=count+1
end
assert(count==16)
print("16 numeric editor cases, 0 differences")
