-- Compare the production Lua gates and paint/hit columns to the Lean oracle.
reaper={}
local impl=assert(loadfile("../tools/effect_controls.lua"))("test")
local count,widths,envelopes=0,0,0
for line in io.lines(arg[1]) do
  local w,value,previous,nextKey=line:match("^width (%d+) (%d+) (%d+) (%d+)$")
  local native,shown,result=line:match("^envelope ([01]) ([01]) ([01])$")
  if native then
    assert(impl.toggleFxEnvelopeVisibility(native=="1",shown=="1")==(result=="1"),line)
    envelopes=envelopes+1
  elseif w then
    w,value,previous,nextKey=tonumber(w),tonumber(value),tonumber(previous),tonumber(nextKey)
    local compact,actual,prev,last=impl.controlColumns(w)
    assert(compact==(w<360) and actual==value and prev==previous and last==nextKey,line)
    assert(actual+6<prev and prev+24+24==last and last+24+8==w,line)
    widths=widths+1
  else
    local a,b,c,d,result=line:match("^([01]) ([01]) ([01]) ([01]) ([01])$")
    assert(a and impl.numericCommit(a=="1",b=="1",c=="1",d=="1")== (result=="1"),line)
    count=count+1
  end
end
assert(count==16 and widths==805 and envelopes==4)
assert(impl.unitSuffix({key="rotation_degrees"},false)==" deg")
assert(impl.unitSuffix(nil,true)==" s" and impl.unitSuffix({key="unknown"},false)=="")
print("16 numeric editor cases, 4 envelope cases and 805 Effect Controls widths, 0 differences")
