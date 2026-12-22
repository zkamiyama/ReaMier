reaper={}
local controls=assert(loadfile("../tools/effect_controls.lua"))("test")
local function bool(s) return s=="true" end
local cases=0
for line in io.lines(assert(arg[1])) do
  local op,a,b,c,d=line:match("^(%S+) (%S+) (%S+) ?(%S*) ?(%S*)$")
  if op=="activate" then assert(controls.effectCatalogActivation(bool(a),bool(b),bool(c))==bool(d))
  else assert(op=="textRight" and controls.effectChoiceTextRight(tonumber(a))==tonumber(b)) end
  cases=cases+1
end
assert(cases==14)
local data=assert(loadfile("../tools/point_effects.lua"))()
local track=controls.effectCatalog(data,"",false)
local take=controls.effectCatalog(data,"",true)
assert(#track==#data+3 and #take==#track+1)
local seen={}
for _,entry in ipairs(take) do assert(not seen[entry.plugin]) seen[entry.plugin]=entry end
for _,name in ipairs({"Transform","Opacity","Brightness"}) do
  local id="reamier."..name:lower()
  assert(seen[id].command=="ADD_"..name:upper() and seen[id].name==name)
end
assert(seen["reamier.time_remap"].command=="ADD_TIME_REMAP")
assert(#controls.effectCatalog(data,"time remap",false)==0)
assert(controls.effectCatalog(data,"TIME REMAP",true)[1]==seen["reamier.time_remap"])
assert(#controls.effectCatalog(data,"[",true)==0)
assert(#controls.effectCatalog({seen["reamier.transform"],seen["reamier.transform"]},"",true)==4)
assert(controls.effectChoiceText("Auxiliary plate",6,utf8.len)=="Auxil…")
assert(controls.effectChoiceText("日本語素材",4,utf8.len)=="日本語…")
assert(controls.effectChoiceText("Short",5,utf8.len)=="Short")
local choices={"Repeated","Distinct"}
assert(table.concat(controls.choiceMenu(choices,1),"|")=="Repeated|!Distinct")
assert(choices[2]=="Distinct")
local p={}
assert(controls.sameSelection({p,1,2},{p,1,2}))
assert(not controls.sameSelection({p,1,2},{p,1,3}))
assert(not controls.sameSelection({p,1,2},{p,1}))
print("Effect catalog: 14 Lean→Lua cases, unique basic/SDK entries, scoped remap, literal search and checked choice")
