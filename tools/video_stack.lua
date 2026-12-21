-- SPDX-License-Identifier: GPL-3.0-or-later
-- Owner-local storage. Only stable IDs and numbers enter the RPP.
local M={}
function M.new(def,id)
  local e={id=id,def=def,enabled=true,params={}}
  for _,p in ipairs(def.values) do e.params[p.key]={base=p.initial,keys={},bridge="-"} end
  return e
end
local function num(v)
  assert(v and math.abs(v)<math.huge,"Invalid video curve number")
  return ("%.17g"):format(v)
end
function M.encode(stack)
  local a={"RM1"}
  for _,e in ipairs(stack) do
    a[#a+1]=table.concat({"E",e.id,e.def.plugin,e.enabled and 1 or 0}," ")
    for _,p in ipairs(e.def.values) do
      local c=e.params[p.key]
      a[#a+1]=table.concat({"P",p.key,num(c.base),c.bridge,#c.keys}," ")
      if c.target then
        assert(p.key=="map_track" and #c.keys==0 and c.bridge=="-" and c.target:match("^%S+$"))
        a[#a+1]="R "..c.target
      end
      for _,k in ipairs(c.keys) do a[#a+1]=num(k[1]).." "..num(k[2]) end
    end
  end
  return table.concat(a," ")
end
function M.decode(text,defs)
  if text=="" then return {} end
  local nextWord=text:gmatch("%S+")
  local function number()
    local n=tonumber(nextWord())
    num(n)
    return n
  end
  assert(nextWord()=="RM1","Unsupported video stack version")
  local stack,ids,links={},{},{}
  local e,seen
  for token in nextWord do
    if token=="E" then
      local id,plugin,on=nextWord(),nextWord(),nextWord()
      assert(not ids[id] and (on=="1" or on=="0"))
      ids[id]=true
      e=M.new(assert(defs[plugin],"Unknown video effect"),id)
      e.enabled=on=="1"
      seen={}
      stack[#stack+1]=e
    elseif token=="R" then
      assert(e and seen.map_track)
      local c=e.params.map_track
      assert(not c.target and c.bridge=="-" and #c.keys==0)
      c.target=assert(nextWord())
    else
      local name=nextWord()
      assert(token=="P" and e and not seen[name])
      seen[name]=true
      local c=assert(e.params[name])
      c.base,c.bridge=number(),nextWord()
      assert(not links[c.bridge])
      if c.bridge~="-" then links[c.bridge]=true end
      local n=assert(math.tointeger(number()))
      assert(n>=0)
      for i=1,n do
        local t,v=number(),number()
        assert(i==1 or c.keys[i-1][1]<t)
        c.keys[i]={t,v}
      end
    end
  end
  return stack
end
function M.find(c,t,exact)
  local a=c.keys
  local l,h=0,#a+1
  while h-l>1 do
    local m=(l+h)//2
    if a[m][1]<=t+(exact and 0 or 1e-8) then l=m else h=m end
  end
  return l,l>0 and math.abs(a[l][1]-t)<1e-7
end
function M.put(c,t,v)
  local i,here=M.find(c,t)
  if here then c.keys[i][2]=v else table.insert(c.keys,i+1,{t,v}) end
end
function M.eval(c,t,hold)
  local i=M.find(c,t,true)
  local a,b=c.keys[i],c.keys[i+1]
  if not a then return b and b[2] or c.base end
  if hold or not b then return a[2] end
  return a[2]+(b[2]-a[2])*(t-a[1])/(b[1]-a[1])
end
return M
