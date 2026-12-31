-- SPDX-License-Identifier: GPL-3.0-or-later
local token,action,submitted="1"
local nextValue,closed,active
local fake={
  open=function(title,fields)
    assert(title=="Config" and #fields==5)
    assert(fields[1].browse and fields[1].value=="D:/日本語/100%,|.mov")
    assert(fields[2].integer and fields[2].min==75 and fields[2].max==200 and fields[2].step==1)
    assert(fields[3].choices[1]=="Off" and fields[3].choices[2]=="On" and not fields[3].choiceText)
    assert(fields[4].choiceText and fields[4].choices[2]=="gpu")
    assert(fields[5].value=="")
    active={fields=fields}
    return active
  end,
  draw=function(s,g,key,unicode,click,palette)
    assert(s==active and g.w==490 and key==65 and unicode==65 and not click and palette)
    return closed,nextValue
  end
}
reaper={ReaMier_InlineSettings=function(op,id,data)
  if op=="poll" then assert(id=="controls") return token end
  assert(id==token)
  if op=="open" then
    return "Config\nPath\tD:/日本語/100%,|.mov\tfile\nScale\t100\tint\t1\t75\t200\nMode\t0\tindex\tOff\tOn\nBackend\tauto\tchoice\tauto\tgpu\nLook\t\ttext"
  end
  action,submitted=op,data
  if op=="apply" and data=="invalid" then return "Out of range" end
  token=""
  return ""
end}
local settings=assert(loadfile("tools/inline_settings.lua"))("test",fake)
local function step()
  return settings.draw({w=490,h=360,getchar=function() return 7 end},65,65,false,{})
end
assert(step() and not action)
closed,nextValue=true,{"invalid"}
assert(step() and active.error=="Out of range")
nextValue={"D:/日本語/フォント.mov","80","1","gpu",""}
assert(step() and action=="apply" and submitted==table.concat(nextValue,"\n"))
assert(not step())
token,closed,nextValue="2",true,nil
assert(step() and action=="cancel" and not step())
token,closed="3",false
assert(step())
settings.close()
assert(token=="" and action=="cancel")
print("Inline action forms keep fields on error and discard cancelled drafts")
