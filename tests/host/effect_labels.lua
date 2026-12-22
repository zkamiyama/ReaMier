-- Deterministic per-owner storage only: no project or FX APIs are available here.
local mod=assert(loadfile("../tools/effect_labels.lua"))()
local a="private:{9DB0A2D9-D4C8-4407-BE77-40E49F9C8E63}"
local b="private:{FEF0BCB7-B14B-43F6-9AC6-2A991FE52159}"
local native="native:{9DB0A2D9-D4C8-4407-BE77-40E49F9C8E63}"
assert(mod.field=="P_EXT:ReaMier.effectLabels")
assert(#mod.palette==16 and mod.palette[1].name=="Red" and mod.palette[2].name=="Yellow"
  and mod.palette[3].name=="Aqua" and mod.palette[4].name=="Pink" and mod.palette[8].name=="Blue")
for _,p in ipairs(mod.palette) do
  assert(type(p.name)=="string" and #p.name>0 and not p.name:match("[|><#!]"))
  for _,v in ipairs({p.r,p.g,p.b}) do assert(v>=0 and v<=1) end
end
assert(mod.get(assert(mod.decode("")),a)==0)
assert(mod.get(nil,a)==0)
assert(mod.updated("",a,0)=="")
local originalPrivate="EL1|"..a.."=8"
assert(mod.updated("",a,8)==originalPrivate)
local stored=assert(mod.updated(originalPrivate,native,3))
assert(stored=="EL1|"..native.."=3|"..a.."=8","serialization must be flat and deterministic")
assert(mod.updated(stored,a,8)==stored)
local sameNames={{id=a,name="Opacity"},{id=b,name="Opacity"}}
local function uiLabels(order,blob)
  local map=assert(mod.decode(blob))
  return {mod.get(map,order[1].id),mod.get(map,order[2].id)}
end
local initial=uiLabels(sameNames,stored)
assert(initial[1]==8 and initial[2]==0,"a duplicate name or new instance cannot inherit its source label")
local reordered=uiLabels({sameNames[2],sameNames[1]},stored)
assert(reordered[1]==0 and reordered[2]==8,"label must follow the stable instance")
local second=assert(mod.updated(stored,b,4))
assert(mod.get(assert(mod.decode(second)),b)==4 and mod.get(assert(mod.decode(second)),a)==8)
assert(mod.get(assert(mod.decode(second)),native)==3,"native and private IDs must be disjoint")
local byOwner={track=stored,take=""}
byOwner.take=assert(mod.updated(byOwner.take,a,2))
assert(mod.get(assert(mod.decode(byOwner.take)),a)==2 and mod.get(assert(mod.decode(byOwner.track)),a)==8)
assert(mod.updated(mod.updated(mod.updated(second,a,0),b,0),native,0)=="")
local map=assert(mod.decode(stored))
assert(mod.get(map,b)==0 and mod.get(map,a)==8 and mod.get(map,native)==3)
for _,broken in ipairs({
  "EL2|"..a.."=8","EL1|","EL1||"..a.."=8","EL1|"..a.."=0","EL1|"..a.."=17",
  "EL1|"..a.."=08","EL1|"..a.."=8|"..a.."=16","EL1|"..a.."=8|",
  "EL1|private:日本語=1","EL1|private:bad/key=3","EL1|rogue:i=8","EL1|"..a.."=8\n",
  "EL1|private:"..("x"):rep(65).."=8",("X"):rep(40961),false
}) do
  assert(not mod.decode(broken),"accepted invalid payload")
  assert(not mod.updated(broken,a,3),"would overwrite unsupported or damaged owner data")
end
assert(not mod.updated(nil,a,2))
for _,bad in ipairs({-1,17,.25,math.huge,0/0,"1",false}) do assert(not mod.updated(stored,a,bad)) end
assert(not mod.updated(stored,"private:with|separator",1))
assert(not mod.updated(stored,"native:",1))
local many={"EL1"}
for i=1,512 do many[#many+1]=("private:test%03d=1"):format(i) end
local full=table.concat(many,"|")
assert(mod.get(assert(mod.decode(full)),"private:test512")==1)
assert(not mod.updated(full,"private:extra",1))
assert(not mod.decode(full.."|private:too-many=2"))
local freed=assert(mod.updated(full,"private:test001",0))
local replaced=assert(mod.updated(freed,"native:allowed",1))
assert(mod.get(assert(mod.decode(replaced)),"native:allowed")==1)

local cases=0
for line in io.lines(arg[1]) do
  local good,id,requested,slot,expected=line:match("^(%d+) (%d+) (%d+) (%d+) (%d+)$")
  assert(good,line)
  id,requested,slot,expected=tonumber(id),tonumber(requested),tonumber(slot),tonumber(expected)
  local keys={a,b,native}
  local raw=good=="1" and stored or "EL9|"..a.."=8"
  local write,err=mod.updated(raw,keys[id],requested)
  if good~="1" or requested>16 then assert(not write and err) else assert(write and not err) end
  -- Rejected edit retains the original storage; an older UI never rewrites an
  -- unreadable newer version. The oracle's initial value is independent of that.
  assert(mod.get(assert(mod.decode(write or stored)),keys[slot])==expected,line)
  cases=cases+1
end
assert(cases==324)
print("Effect labels: 324 Lean→Lua isolation/validation cases and stable-ID, malformed input, duplicate, scope and size tests passed")
