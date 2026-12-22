-- Compare the production Lua gates and paint/hit columns to the Lean oracle.
reaper={}
local impl=assert(loadfile("../tools/effect_controls.lua"))("test")
local count,widths,envelopes,ladder,curves,offsets,duplicates,searchRows,nativeBounds=0,0,0,0,0,0,0,0,0
for line in io.lines(arg[1]) do
  local w,value,previous,nextKey,keyWidth=line:match("^width (%d+) (%d+) (%d+) (%d+) (%d+)$")
  local readOnly,offset=line:match("^propertyOffset ([01]) (%d+)$")
  local native,shown,result=line:match("^envelope ([01]) ([01]) ([01])$")
  local d,old,changed,ticks,residual=line:match("^ladder (%-?%d+) (%-?%d+) ([01]) (%-?%d+) (%-?%d+)$")
  local bound,active,legacy,keyAction,route=line:match("^curve ([01]) ([01]) ([01]) ([01]) (%l+)$")
  local readable,items,points,copy=line:match("^nativeDuplicate ([01]) (%d+) (%d+) ([01])$")
  local rowActive,searching,matched,visible=line:match("^searchRow ([01]) ([01]) ([01]) ([01])$")
  local eligible,target,linked,owns=line:match("^nativeBound ([01]) ([01]) ([01]) ([01])$")
  if eligible then
    assert(impl.nativeCurveBinding(eligible=="1",target=="1",linked=="1")==(owns=="1"),line)
    nativeBounds=nativeBounds+1
  elseif rowActive then
    assert(impl.searchRowVisible(rowActive=="1",searching=="1",matched=="1")==(visible=="1"),line)
    searchRows=searchRows+1
  elseif readable then
    assert(impl.nativeDuplicateAllowed(readable=="1",tonumber(items),tonumber(points))==(copy=="1"),line)
    duplicates=duplicates+1
  elseif readOnly then
    assert(impl.parameterOffset(readOnly=="1")==tonumber(offset),line)
    offsets=offsets+1
  elseif bound then
    assert(impl.numericCurveRoute(bound=="1",active=="1",legacy=="1",keyAction=="1")==route,line)
    curves=curves+1
  elseif native then
    assert(impl.toggleFxEnvelopeVisibility(native=="1",shown=="1")==(result=="1"),line)
    envelopes=envelopes+1
  elseif d then
    d,old,ticks,residual=tonumber(d),tonumber(old),tonumber(ticks),tonumber(residual)
    local n,r=impl.ladderPixels(d,old,changed=="1")
    assert(n==ticks and r==residual,line)
    assert((changed=="1" and n==0 and r==0) or
      (changed=="0" and 4*n+r==d+old and math.abs(r)<4),line)
    ladder=ladder+1
  elseif w then
    w,value,previous,nextKey=tonumber(w),tonumber(value),tonumber(previous),tonumber(nextKey)
    local compact,actual,prev,last,k=impl.controlColumns(w)
    assert(compact==(w<360) and actual==value and prev==previous and last==nextKey and k==tonumber(keyWidth),line)
    assert(actual+6<prev and prev+k+k==last and last+k+(compact and 6 or 8)==w,line)
    assert(16+40+(compact and 24 or 44)<=actual,line)
    widths=widths+1
  else
    local a,b,c,d,result=line:match("^([01]) ([01]) ([01]) ([01]) ([01])$")
    assert(a and impl.numericCommit(a=="1",b=="1",c=="1",d=="1")== (result=="1"),line)
    count=count+1
  end
end
assert(count==16 and widths==805 and envelopes==4 and ladder==1806 and curves==16 and offsets==2 and duplicates==24 and searchRows==8 and nativeBounds==8)
assert(impl.unitSuffix({key="rotation_degrees"},false)==" deg")
assert(impl.unitSuffix(nil,true)==" s" and impl.unitSuffix({key="unknown"},false)=="")
print("16 numeric editor cases, 4 envelope cases, 805 Effect Controls widths, 1806 ladder cases, 16 scalar curve routes, 24 Duplicate gates 8 search gates and 8 native eligibility gates, 0 differences")
