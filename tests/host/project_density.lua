reaper={}
local panel=assert(loadfile("tools/project_panel.lua"))("test")
local caseCount=0
for line in io.lines(assert(arg[1])) do
  local raw,expected=line:match("^density\t([^\t]*)\t(%d+)$")
  if raw then assert(panel.densityPitch(raw)==tonumber(expected))
  else
    local op,a,b,c,d,e=line:match("^(%w+) (%d+) (%d+) (%d+) (%d+) (%d+)$")
    a,b,c,d,e=tonumber(a),tonumber(b),tonumber(c),tonumber(d),tonumber(e)
    if op=="ready" then assert(panel.keyReady(a==1,b==1,c*4+d)==(e==1))
    elseif op=="target" then assert(panel.keyMove(a,b,c,d)==e)
    else assert(op=="reveal" and panel.keepVisible(a,b,c,d)==e) end
  end
  caseCount=caseCount+1
end
assert(caseCount==982)
print("Project density and keyboard: 982 model/Lua preference, focus and viewport cases passed")
