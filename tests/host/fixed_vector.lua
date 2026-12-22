local vec=assert(loadfile("../tools/fixed_vector.lua"))()
local rows=0
for line in io.lines(assert(arg[1])) do
  local a,b,k,c,d,s,e=line:match("^fixedVec (%d+) (%d+) (%d+) (%d) (%d) (%d) (%d)$")
  if a then
    assert(vec.route(tonumber(a),tonumber(b),tonumber(k),c=="1",d=="1",s=="1")==tonumber(e),line)
    rows=rows+1
  end
end
assert(rows==1440)
for fail=1,4 do
  local stored,begins,ends,writes={9,8,7,6},0,0,0
  local entries={{v=1},{v=2},{v=3},{v=4}}
  local valid=vec.transact(3,entries,{
    snapshot=function() return {table.unpack(stored)} end,
    begin=function() begins=begins+1 end,
    create=function(c)
      stored[c.v]=c.v
      if fail==c.v then error("simulated fourth-channel domain") end
    end,
    restore=function(before) stored=before end,
    publish=function() writes=writes+1 end,
    finish=function(ok) assert(not ok) ends=ends+1 end,
  })
  assert(not valid and begins==1 and ends==1 and writes==0 and table.concat(stored,",")=="9,8,7,6")
end
local original="<TRACK A\nFIXEDLANES 9 0 0 0 0\nREC 0 0 1 0 0 0 0 0\n<FXCHAIN\nFXID X\n<PARMENV 0\nACT 1\nVIS 0\nPT 2 .5 5 .2\n>\n>\n>\n"
local normalized=original:gsub("REC 0","LANEREC -1 -1 -1 0\nREC 0")
assert(vec.sameOwnerChunk(original,normalized,"TRACK"))
for _,bad in ipairs({
  normalized:gsub("LANEREC %-1 %-1 %-1 0","LANEREC 2 -1 -1 0"),
  normalized:gsub("FXID X","FXID Z"),
  normalized:gsub("VIS 0","VIS 1"),
  normalized:gsub("ACT 1","ACT 0"),
  normalized:gsub("PT 2","PT 3"),
  (original:gsub("FXID X","FIXEDLANES 9 0\nLANEREC -1 -1 -1 0\nREC 0\nFXID X")),
}) do assert(not vec.sameOwnerChunk(original,bad,"TRACK"),bad) end
assert(not vec.sameOwnerChunk(original,normalized,"ITEM"))
print("Fixed Vec: 1440 Lean/Lua routes plus all four synthetic RGBA rollback positions")
