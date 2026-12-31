-- @description ReaMier Effect Controls
local r=reaper
local nativeGfx=gfx
local gfx=nativeGfx
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local wheels=assert(loadfile(directory.."color_wheel.lua"))()
local gridEditor=assert(loadfile(directory.."grid_editor.lua"))()
local selection=assert(loadfile(directory.."effect_selection.lua"))()
local toneEditor=assert(loadfile(directory.."tone_curve.lua"))()
local rampModel=assert(loadfile(directory.."ramp_v2.lua"))()
local rampDirections=assert(loadfile(directory.."ramp_directions.lua"))()
local rampEditor=assert(loadfile(directory.."ramp_editor.lua"))()
local pointCatalog=assert(loadfile(directory.."point_effects.lua"))()
local layouts=assert(loadfile(directory.."effect_ui.lua"))()
local appearance=assert(loadfile(directory.."ui_theme_tokens.lua"))()
local uiPalette=appearance.palette.dark
local function tintChannel(header,base,label)
  local amount=header and (uiPalette.tint_header or appearance.tint.header) or (uiPalette.tint_body or appearance.tint.body)
  return ((100-amount)*base+amount*label+50)//100
end
local function uiInk(role,face,label,header)
  local rgb=(face or uiPalette)[role]
  local red,green,blue=(rgb>>16)&255,(rgb>>8)&255,rgb&255
  if label then
    red=tintChannel(header,red,math.floor(label.r*255+.5))
    green=tintChannel(header,green,math.floor(label.g*255+.5))
    blue=tintChannel(header,blue,math.floor(label.b*255+.5))
  end
  gfx.set(red/255,green/255,blue/255,1)
end
local effectLabels=assert(loadfile(directory.."effect_labels.lua"))()
local pointByPlugin={}
local function loadPanels()
  local profile=r.GetResourcePath and (r.GetResourcePath().."/ReaMier/") or nil
  local errors={}
  for _,e in ipairs(pointCatalog) do
    layouts.attach(directory,e,profile)
    pointByPlugin[e.plugin]=e
    if e.layoutError then errors[#errors+1]=e.layoutError end
  end
  return errors
end
loadPanels()
local video=assert(loadfile(directory.."video_stack.lua"))()
local fixedVector=assert(loadfile(directory.."fixed_vector.lua"))()
local definitions={}
for id,e in pairs(pointByPlugin) do definitions[id]=e end
local function field(key,label,initial,low,high)
  return {key=key,label=label,initial=initial,low=low,high=high,choices={},native_curve=true}
end
local function basic(name,values)
  local plugin="reamier."..name:lower()
  definitions[plugin]={plugin=plugin,name=name,values=values}
end
basic("Transform",{field("translate_x","Position X",0,-16384,16384),field("translate_y","Position Y",0,-16384,16384),
  field("scale_x","Scale X",1,.01,16),field("scale_y","Scale Y",1,.01,16),field("rotation_degrees","Rotation",0,-3600,3600)})
definitions["reamier.transform"].fixed_vectors={[1]={kind="xy",label="Position",arity=2}}
for p=1,2 do definitions["reamier.transform"].values[p].vector_curve=true end
basic("Opacity",{field("value","Opacity",1,0,1)})
basic("Brightness",{field("gain","Gain",1,0,4)})
local function enumValue(param,v)
  if param and param.discrete then return math.floor(v+.5) end
  return v
end
local function numericTitle(param,value,ladder)
  -- In particular, every digit of Count and Columns must survive scrubbing.
  if param and param.kind=="integer" then return ("%.0f"):format(enumValue(param,value)) end
  return (ladder and "%.8g" or "%.5g"):format(value)
end
local function clamp(v,a,b) return math.max(a,math.min(v,b)) end
local function numericCommit(current,finished,valid,changed)
  return current and finished and valid and changed
end
-- A gesture born during playback may expire as the transport changes.
-- Existing edits begun while stopped retain their original Undo behavior.
local function panelFresh(beganPlaying,state)
  return not beganPlaying or state==1
end
local function staleGuide(before,after,changed,recording)
  return before~=after or changed or recording
end
-- Viewer release writes both axes through SetParam, which cannot edit a native envelope.
local function guideEditable(firstFree,secondFree)
  return firstFree and secondFree
end
local function playState(project)
  return r.GetPlayStateEx and r.GetPlayStateEx(project) or 0
end
-- Decimal ladder: one signed tick per four logical pixels. Rebase on a
-- rung change so choosing a different scale cannot change the value.
local function ladderPixels(delta,remainder,changed)
  if changed then return 0,0 end
  local distance=delta+remainder
  local ticks=(distance<0 and -1 or 1)*(math.abs(distance)//4)
  return ticks,distance-ticks*4
end
local ladderSteps={100,10,1,.1,.01,.001,.0001}
local function openLadder(w,h,mouseX,mouseY,range,discrete)
  local count=discrete and 3 or #ladderSteps
  local pitch=math.max(18,(gfx.texth or 14)+3)
  local width,footer=104,22
  local height=count*pitch+footer+2
  if width+4>w or height+4>h then return end
  local start=count
  local nominal=discrete and 1 or math.min(1,range/100)
  local scale=not discrete and nominal<.0001 and 10^math.floor(math.log(range,10)+2) or 1
  local steps={}
  for i=1,count do
    local step=ladderSteps[i]*scale
    if step>0 then
      steps[#steps+1]=step
      if start==count and nominal>=step then start=i end
    end
  end
  count=#steps
  if count==0 then return end
  start=math.min(start,count)
  height=count*pitch+footer+2
  return {x=clamp(mouseX+16,2,w-width-2),y=clamp(mouseY-(start-.5)*pitch,2,h-height-2),
    width=width,height=height,count=count,pitch=pitch,start=start,rung=start,steps=steps,
    originY=mouseY,lastX=math.floor(mouseX),remaining=0}
end
local function drawLadder(ladder,value,suffix)
  local x,y,w,h=ladder.x,ladder.y,ladder.width,ladder.height
  uiInk("surface_input")
  gfx.rect(x,y,w,h)
  uiInk("line_control")
  gfx.rect(x,y,w,h,0)
  for j=1,ladder.count do
    local top=y+1+(j-1)*ladder.pitch
    if j==ladder.rung then
      uiInk("state_selected")
      gfx.rect(x+1,top,w-2,ladder.pitch)
      uiInk("accent_action",uiPalette.selected)
      local mid=top+ladder.pitch//2
      gfx.line(x+8,mid,x+15,mid,1)
      gfx.line(x+w-15,mid,x+w-8,mid,1)
    else
      uiInk("text_primary")
    end
    gfx.x,gfx.y=x+17,top
    gfx.drawstr(("%g"):format(ladder.steps[j]),5,x+w-17,top+ladder.pitch)
  end
  local footer=y+1+ladder.count*ladder.pitch
  uiInk("line_control")
  gfx.line(x+1,footer,x+w-2,footer,1)
  uiInk("accent_action")
  gfx.x,gfx.y=x+3,footer+1
  gfx.drawstr(value..(suffix or ""),5,x+w-3,y+h-1)
end
-- Shared between paint and hit testing. Positions are in gfx logical coordinates.
local paramHeight=22
local function controlColumns(w)
  local compact=w<360
  local keyWidth=compact and 20 or 24
  local previous=w-(compact and 6 or 8)-3*keyWidth
  return compact,previous-(compact and 72 or 92),previous,previous+2*keyWidth,keyWidth
end
local function parameterOffset(readOnly) return readOnly and paramHeight or 0 end
local function solidRGB(raw)
  -- Match the complete compact JSON record written by host.cpp::create_layer
  -- and Set Solid Color. Other/generated/unknown metadata is not a Solid badge.
  local decimal=raw and raw:match('^{"kind":"solid","rgb":([0-9]+)}$')
  if not decimal or #decimal>8 then return end
  local rgb=tonumber(decimal)
  if rgb>0xffffff or tostring(rgb)~=decimal then return end
  return (rgb>>16)/255,((rgb>>8)&0xff)/255,(rgb&0xff)/255
end
-- Only flip the sole top-level VIS bit in a complete FX envelope chunk.
-- Preserve lane mode, selection, active/arm states and all event/nested bytes.
local function toggleFxEnvelopeVisibility(present,visible)
  if present then return not visible end
  return visible
end
local function flipEnvelopeVisibility(chunk)
  if type(chunk)~="string" then return end
  local depth,bitAt,bit,root=0,nil,nil,false
  local at=1
  for raw in (chunk.."\n"):gmatch("([^\n]*)\n") do
    local line=raw:gsub("\r$","")
    if line:match("^%s*<") then
      if depth==0 then
        if root or not line:match("^%s*<PARMENV[%s>]") then return end
        root=true
      end
      depth=depth+1
    elseif line:match("^%s*>%s*$") then
      if depth==0 then return end
      depth=depth-1
    elseif line:find("%S") then
      if depth==0 then return end
      if depth==1 and (line:match("^%s*VIS%s") or line:match("^%s*VIS$")) then
        if bitAt then return end
        local start,value=line:match("^%s*VIS%s+()([01])%s+[%d]+%s+[%d]+%s*$")
        if not start then return end
        bitAt,bit=at+start-1,value
      end
    end
    at=at+#raw+1
  end
  if not (root and depth==0 and bitAt) then return end
  local visible=toggleFxEnvelopeVisibility(true,bit=="1")
  return chunk:sub(1,bitAt-1)..(visible and "1" or "0")..chunk:sub(bitAt+1),visible
end
-- The explicit first key materializes a native curve. Editing static values never does.
local function numericCurveRoute(bound,active,legacy,keyAction)
  if bound then return active and "native" or "blocked" end
  return (legacy or keyAction) and "create" or "static"
end
local function nativeDuplicateAllowed(active, items, points)
  return active and items==0 and points>0
end
local function nativeCurveBinding(eligible,target,linked)
  return not not (eligible and not target and linked)
end
local function scalarNative(def,param)
  if not param or not param.native_curve then return false end
  if param.vector_curve then return true end
  local ui=def.ui
  if ui and ui.editor then return false end
  if ui then
    for _,pad in ipairs(ui.pads or {}) do
      if def.values[pad.x]==param or def.values[pad.y]==param then return false end
    end
    for _,wheel in ipairs(ui.wheels or {}) do
      for j=0,2 do if def.values[wheel.index+j]==param then return false end end
    end
  end
  local viewer=def.viewer or {}
  if type(viewer[param.key])=="string" then return false end
  for _,endPoint in pairs(viewer) do if endPoint==param.key then return false end end
  return true
end
local function ownedScalarCurves(stack)
  -- Decode into a transient model. Unsupported obsolete bindings do not own the
  -- FX that an old file references. Never touch those FX or write on panel open.
  for _,entry in ipairs(stack) do
    for _,param in ipairs(entry.def.values) do
      local curve=entry.params[param.key]
      if curve then
        if not nativeCurveBinding(param.native_curve,curve.target,curve.bridge~="-") or
            (param.vector_range_required and not curve.vector_range) then
          curve.bridge,curve.vector_range="-",nil
        elseif param.vector_range_required and (curve.vector_range[1]~=param.low or curve.vector_range[2]~=param.high) then
          curve.vector_blocked=true -- preserve the authored marker/receiver for a deliberate migration
        end
      end
    end
  end
  return stack
end
local function searchRowVisible(active,searching,matched)
  return active and (not searching or matched)
end
local function searchTextKey(text,selected,key,unicode,cap)
  local control=cap&(4|32)~=0
  if key==1 or (control and (key==65 or key==97)) then return text,true end
  if key==8 or key==127 then
    return selected and "" or text:sub(1,(utf8.offset(text,-1) or 1)-1),false
  end
  if control or cap&16~=0 then return text,selected end
  local char=unicode and unicode>0 and unicode or key
  if char>>24==string.byte("u") then char=char&0xffffff end
  if char<32 or (char>=127 and char<160) or char>0x10ffff
    or (char>=0xd800 and char<=0xdfff) then return text,selected end
  local nextText=(selected and "" or text)..utf8.char(char)
  if #nextText<=192 then return nextText,false end
  return text,selected
end
local function unitSuffix(param,timeRemap)
  if timeRemap then return " s" end
  if param and (param.kind=="angle" or param.key=="rotation_degrees") then return " deg" end
  return ""
end
local function localTime(cursor,start,rate) return (cursor-start)*rate end
local function projectTime(t,start,rate) return start+t/rate end
local function defaults(kind,p)
  if kind=="Time Remap" then return 0 end
  return (kind=="Transform" and p~=2 and p~=3) and 0 or 1
end
local basicCatalog={
  {name="Transform",plugin="reamier.transform",group="Basic",command="ADD_TRANSFORM"},
  {name="Opacity",plugin="reamier.opacity",group="Basic",command="ADD_OPACITY"},
  {name="Brightness",plugin="reamier.brightness",group="Basic",command="ADD_BRIGHTNESS"},
  {name="Time Remap",plugin="reamier.time_remap",group="Basic / Time",command="ADD_TIME_REMAP"},
}
local function effectCatalog(entries,query,take)
  local result,seen={},{}
  query=query:lower()
  local function append(entry,visible)
    if not seen[entry.plugin] then
      seen[entry.plugin]=true
      if visible and (entry.group.." "..entry.name):lower():find(query,1,true) then result[#result+1]=entry end
    end
  end
  for i,entry in ipairs(basicCatalog) do append(entry,i<4 or take) end
  for _,entry in ipairs(entries) do append(entry,true) end
  return result
end
local function sameSelection(first,second)
  if #first~=#second then return false end
  for n,owner in ipairs(first) do if second[n]~=owner then return false end end
  return true
end
local function effectCatalogActivation(sameScope,shown,requested)
  return sameScope and shown and requested
end
local function effectChoiceTextRight(right) return math.max(0,right-18) end
local function effectChoiceText(title,width,measure)
  if not measure or measure(title)<=width then return title end
  local suffix="…"
  if measure(suffix)>width then return "" end
  while title~="" and measure(title..suffix)>width do
    title=title:sub(1,(utf8.offset(title,-1) or 1)-1)
  end
  return title..suffix
end
local function choiceMenu(options,current)
  local checked={}
  for n,label in ipairs(options) do checked[n]=(current==n-1 and "!" or "")..label end
  return checked
end
local function trackChoiceTitle(options,index,missing)
  if missing then return "Missing track" end
  local title=options[index+1]
  if not title then return "Video index "..index end
  return title:gsub("^%d+  ","")
end

-- A 256-sample Hann window. Preserve the original eight logarithmic bins.
local function analyze(samples,spectrum,bands)
  bands=bands or 8
  local values={}
  if not spectrum then
    local span=256//bands
    for band=1,bands do
      local peak=0
      for i=(band-1)*span+1,band*span do
        if math.abs(samples[i])>math.abs(peak) then peak=samples[i] end
      end
      values[band]=clamp(peak,-1,1)
    end
    return values
  end
  local re,im={},{}
  for j=0,255 do
    local k=0
    for shift=0,7 do k=(k<<1)|((j>>shift)&1) end
    re[k],im[k]=samples[j+1]*(1-math.cos(2*math.pi*j/256)),0
  end
  for level=1,8 do
    local half=1<<(level-1)
    for i=0,half-1 do
      local a=-math.pi*i/half
      local c,s=math.cos(a),math.sin(a)
      for j=i,255,2*half do
        local k=j+half
        local u,v=re[k]*c-im[k]*s,re[k]*s+im[k]*c
        re[j],im[j],re[k],im[k]=re[j]+u,im[j]+v,re[j]-u,im[j]-v
      end
    end
  end
  local bins={1,2,4,8,16,32,64,100}
  for band=1,bands do
    local peak=0
    local left,right=(band-1)*128//bands+1,band*128//bands
    if bands==8 then left,right=bins[band],bins[band] end
    for k=left,right do peak=math.max(peak,re[k]^2+im[k]^2) end
    values[band]=math.min(1,math.sqrt(peak)/(right==128 and bands==128 and 256 or 128))
  end
  return values
end
local function curvePoints(a,b,c)
  return {0,math.min(a,b,c),math.min(b,c),c,1}
end
-- Match effect.slang: bounded harmonic tangents shared by adjacent Auto segments.
-- The 1.5 secant cap keeps the Bézier controls ordered, even with uneven stop spacing.
local toneTangent,toneCubic=toneEditor.tangent,toneEditor.cubic
local function toneValue(points,x)
  x=clamp(x,0,1)*4
  local i=math.min(math.floor(x)+1,4)
  local a,b=points[i],points[i+1]
  local d=b-a
  return toneCubic(a,b,i>1 and toneTangent(a-points[i-1],d) or d,
    i<4 and toneTangent(d,points[i+2]-b) or d,x-(i-1))
end
local function rampValue(a,b,c,p,x)
  if x<p then return a+(b-a)*x/p end
  return b+(c-b)*(x-p)/(1-p)
end
local function graph(name,x,y,width,get,set,click)
  local height=name=="Curves" and 110 or 32
  local mx,my=gfx.mouse_x-x,gfx.mouse_y-y
  local hit=click and mx>=0 and mx<=width and my>=0 and my<=height
  uiInk("surface_input")
  gfx.rect(x,y,width,height)
  if name=="Curves" then
    local points=curvePoints(get(0),get(1),get(2))
    for j=1,3 do
      uiInk("line_divider")
      gfx.line(x+j*width/4,y,x+j*width/4,y+height)
      gfx.line(x,y+j*height/4,x+width,y+j*height/4)
    end
    uiInk("accent_action")
    local steps=4*math.ceil(width/8)
    local last=y+height
    for n=1,steps do
      local t=n/steps
      local nextY=y+height*(1-toneValue(points,t))
      gfx.line(x+(n-1)*width/steps,last,x+t*width,nextY)
      last=nextY
    end
    for j=1,3 do gfx.circle(x+j*width/4,y+height*(1-points[j+1]),4,true) end
    if hit then set(clamp(math.floor(4*mx/width+.5),1,3)-1,1-my/height) end
  else
    local pivot=name=="Gradient Map" and get(9) or .5
    local channels={}
    for j=0,2 do
      if name=="Gradient Map" then channels[j]={get(j),get(j+3),get(j+6)}
      else
        local a,b=get(j+4),get(j+7)
        channels[j]={a,(a+b)/2,b}
      end
    end
    for k=0,width-1 do
      local function color(j)
        local c=channels[j]
        return rampValue(c[1],c[2],c[3],pivot,k/(width-1))
      end
      gfx.set(color(0),color(1),color(2),1)
      gfx.rect(x+k,y,1,height)
    end
    if name=="Gradient Map" then
      gfx.set(0,0,0,1)
      gfx.rect(x+width*pivot-2,y,5,height)
      gfx.set(1,1,1,1)
      gfx.rect(x+width*pivot-1,y,3,height)
      if hit then set(9,clamp(mx/width,.01,.99)) end
    end
  end
end
local function makeStops(name,get,id)
  local a={}
  local function add(x,r,g,b)
    a[#a+1]={id=id(""),x=math.floor(x*1000000+.5),r=r,g=g,b=b}
  end
  if name=="Beam" or name=="Particles" then
    local n=name=="Beam" and 5 or 8
    for j=0,1 do
      add(j,get(n),get(n+1),get(n+2))
      a[#a].size=1
      a[#a].opacity=name=="Beam" and 1 or 1-j
    end
  elseif name=="False Color" then
    for n=0,8 do
      local function channel(i) return clamp(1.5-math.abs(n/2-i),0,1) end
      add(n/8,channel(3),channel(2),channel(1))
    end
  elseif name=="Curves" then
    for j,v in ipairs(curvePoints(get(0),get(1),get(2))) do
      add((j-1)/4,v,v,v)
      a[j].auto=j<5 or nil
    end
  elseif name=="Gradient Map" then
    add(0,get(0),get(1),get(2))
    add(get(9),get(3),get(4),get(5))
    add(1,get(6),get(7),get(8))
  else
    add(0,get(4),get(5),get(6))
    add(1,get(7),get(8),get(9))
  end
  return a
end
local function fraction(p,t)
  if not p.outgoing then return t end
  local r=1-t
  return t*(3*r*(r*p.outgoing+t*p.incoming)/1e6+t*t)
end
local function stopChannel(a,lo,key,t)
  local p,q=a[lo],a[lo+1]
  local v,w=p[key],q[key]
  if not p.auto then return v+(w-v)*fraction(p,t) end
  local dx=q.x-p.x
  local d=(w-v)/dx
  local before,after=a[lo-1],a[lo+2]
  local l=before and toneTangent((v-before[key])/(p.x-before.x),d) or d
  local r=after and toneTangent(d,(after[key]-w)/(after.x-q.x)) or d
  return toneCubic(v,w,l*dx,r*dx,t)
end
local function sampleStops(a,x)
  local lo,hi=1,#a
  while hi-lo>1 do
    local mid=(lo+hi)//2
    if a[mid].x<=x then lo=mid else hi=mid end
  end
  local p,q=a[lo],a[hi]
  local t=clamp((x-p.x)/(q.x-p.x),0,1)
  return stopChannel(a,lo,"r",t),stopChannel(a,lo,"g",t),stopChannel(a,lo,"b",t),hi
end
local function customGraph(a,curve,x,y,width,height,click,edit,form)
  uiInk("surface_input")
  gfx.rect(x,y,width,height)
  if curve then
    for j,key in ipairs({"r","g","b"}) do
      gfx.set(j==1 and 1 or .3,j==2 and 1 or .3,j==3 and 1 or .3,1)
      for n=2,#a do
        local p,q=a[n-1],a[n]
        local steps=(p.auto or p.outgoing) and math.max(2,math.ceil((q.x-p.x)*width/2e6)) or 1
        local xx,yy=x+p.x*width/1e6,y+(1-p[key])*height
        for m=1,steps do
          local t=m/steps
          local nx=x+(p.x+(q.x-p.x)*t)*width/1e6
          local ny=y+(1-stopChannel(a,n-1,key,t))*height
          gfx.line(xx,yy,nx,ny)
          xx,yy=nx,ny
        end
      end
    end
  else
    for k=0,width-1 do
      local red,green,blue=sampleStops(a,k*1e6/(width-1))
      gfx.set(red,green,blue,1)
      gfx.rect(x+k,y,1,height)
    end
  end
  local at=math.floor((gfx.mouse_x-x)*1e6/width+.5)
  local near,dist=nil,7
  for j,k in ipairs(a) do
    local xx=x+k.x*width/1e6
    gfx.set(0,0,0,1)
    gfx.circle(xx,y+height-5,5,true)
    gfx.set(1,1,1,1)
    gfx.circle(xx,y+height-5,3,true)
    local d=math.abs(gfx.mouse_x-xx)
    if d<dist then near,dist=j,d end
  end
  if not click or at<0 or at>1e6 or gfx.mouse_y<y or gfx.mouse_y>=y+height then return end
  local red,green,blue,index=sampleStops(a,at)
  if near then
    gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
    local pick=gfx.showmenu("Edit stop|"..(near>1 and near<#a and "Remove stop" or "#Remove stop")..
      (near<#a and "|Linear|Smooth|Bezier handles..."..(curve and "|Auto curve" or "") or ""))
    if pick>=3 then
      local k=a[near]
      local u,v
      if pick==4 then u,v=0,1000000
      elseif pick==5 then
        form.numbers("Bezier to next stop","Outgoing,Incoming",
          {(k.outgoing or 333333)/1e6,(k.incoming or 666667)/1e6},function(values)
            if values[1]>values[2] then return "Outgoing must not exceed Incoming" end
            edit("Change stop interpolation",function()
              k.outgoing,k.incoming,k.auto=math.floor(values[1]*1e6+.5),math.floor(values[2]*1e6+.5),nil
            end)
          end,0,1)
        return
      end
      edit("Change stop interpolation",function()
        k.outgoing,k.incoming=u,v
        k.auto=pick==6 or nil
      end)
      return
    end
    if pick==2 then edit("Remove stop",function() table.remove(a,near) end) return end
    if pick~=1 then return end
    local k=a[near]
    at,red,green,blue,index=k.x,k.r,k.g,k.b,near
  elseif curve then
    red=1-(gfx.mouse_y-y)/height
    green,blue=red,red
  end
  local values={at/1e6,red,green,blue}
  local labels="Position,Red,Green,Blue"
  if a[1].size then
    local function interp(key)
      if near then return a[index][key] end
      local l,r=a[index-1],a[index]
      return l[key]+(r[key]-l[key])*fraction(l,(at-l.x)/(r.x-l.x))
    end
    values[5],values[6]=interp("size"),interp("opacity")
    labels=labels..",Size,Opacity"
  end
  form.numbers("Stop (0 to 1)",labels,values,function(fields)
    local pos,cr,cg,cb=table.unpack(fields)
    local tick=math.floor(pos*1e6+.5)
    local left,right=a[index-1],a[near and index+1 or index]
    if (left and tick<=left.x) or (right and tick>=right.x) or
       (not left and tick~=0) or (not right and tick~=1000000) then
      return "Keep endpoints fixed and positions in order"
    end
    edit("Edit stop",function()
      local k={id=near and a[index].id or r.genGuid(""),x=tick,r=cr,g=cg,b=cb,size=fields[5],opacity=fields[6]}
      if near then
        k.outgoing,k.incoming,k.auto=a[index].outgoing,a[index].incoming,a[index].auto
        a[index]=k
      else
        k.auto=curve and left and left.auto or nil
        table.insert(a,index,k)
      end
    end)
  end,0,1)
end
-- Bake only on explicit edits. The renderer never calls the host font API.
local captionMask=assert(loadfile(directory.."caption_mask.lua"))()
local function sampledRGB(raw)
  local space,a,b,c=raw:match("^(%a+%d*) (%S+) (%S+) (%S+)$")
  if not space or not ({linear=true,srgb=true,rec709=true,acescg=true})[space] then return end
  local channels={tonumber(a),tonumber(b),tonumber(c)}
  for j=1,3 do
    local v=channels[j]
    if not v or not (math.abs(v)<math.huge) then return end
  end
  return channels,space
end
local function mapMenu(host,limit)
  local list,ids={"0  Effect input"},{}
  for i=0,host.CountTracks(0)-1 do
    local t=host.GetTrack(0,i)
    if select(2,host.GetSetMediaTrackInfo_String(t,"P_EXT:ReaMier.kind","",false))=="video" then
      local _,name=host.GetTrackName(t)
      if host.GetTrackGUID then ids[#list]=host.GetTrackGUID(t) end
      list[#list+1]=#list.."  "..name:gsub("[|%c]"," ")
      if #list>limit then break end
    end
  end
  return list,ids
end
local function siblingStages(host,current,defs)
  local labels,refs={},{}
  local function append(kind,owner,text)
    if not owner or not text or text=="" then return end
    local ok,list=pcall(video.decode,text,defs)
    if not ok then return end
    for n,e in ipairs(list) do
      labels[#labels+1]=(kind.." / "..n.."  "..e.def.name):gsub("[|%c]"," ")
      refs[#refs+1]="@node:"..owner.."|"..e.id
    end
  end
  local below=false
  for n=0,host.CountTracks(0)-1 do
    local t=host.GetTrack(0,n)
    if t==current then below=true
    elseif below and host.GetParentTrack(t)==host.GetParentTrack(current) and
           select(2,host.GetSetMediaTrackInfo_String(t,"P_EXT:ReaMier.kind","",false))=="video" and
           host.GetMediaTrackInfo_Value(t,"B_MUTE")==0 then
      local label=(n+1).."  "..select(2,host.GetTrackName(t))
      local field="P_EXT:ReaMier.videoStack"
      append(label,host.GetTrackGUID(t),select(2,host.GetSetMediaTrackInfo_String(t,field,"",false)))
      for j=0,host.CountTrackMediaItems(t)-1 do
        local take=host.GetActiveTake(host.GetTrackMediaItem(t,j))
        if take then
          local _,owner=host.GetSetMediaItemTakeInfo_String(take,"GUID","",false)
          append(label.." / "..(j+1).."  "..host.GetTakeName(take),owner,
            select(2,host.GetSetMediaItemTakeInfo_String(take,field,"",false)))
        end
      end
    end
  end
  return labels,refs
end
local function toHSV(red,green,blue)
  local v=math.max(red,green,blue)
  local d=v-math.min(red,green,blue)
  if d==0 then return 0,0,v end
  local h
  if v==red then h=((green-blue)/d)%6
  elseif v==green then h=(blue-red)/d+2
  else h=(red-green)/d+4 end
  return h*60,d/v,v
end
local function fromHSV(h,s,v)
  local h6=(h%360)/60
  local c=v*s
  local x=c*(1-math.abs(h6%2-1))
  local m=v-c
  local a=({{c,x,0},{x,c,0},{0,c,x},{0,x,c},{x,0,c},{c,0,x}})[math.floor(h6)+1]
  return a[1]+m,a[2]+m,a[3]+m
end
local function rgb(values,index)
  if not values[index+2] then return false end
  local key=values[index].key
  if key=="red" or key:match("_red$") then
    return values[index+1].key==key:gsub("red$","green") and values[index+2].key==key:gsub("red$","blue")
  end
  local prefix=key:match("^(.*_)r$")
  return prefix and values[index+2] and values[index+1].key==prefix.."g"
    and values[index+2].key==prefix.."b"
end
if ...=="test" then
  -- Standalone graph test facades supply their own gfx after loading this file.
  local function live(fn)
    return function(...) gfx=_G.gfx return fn(...) end
  end
  return {tintChannel=tintChannel,captionMask=captionMask,siblingStages=siblingStages,sampledRGB=sampledRGB,toHSV=toHSV,fromHSV=fromHSV,makeStops=makeStops,sampleStops=sampleStops,customGraph=live(customGraph),mapMenu=mapMenu,rgb=rgb,curvePoints=curvePoints,toneValue=toneValue,graph=live(graph),rampValue=rampValue,effectCatalog=effectCatalog,choiceMenu=choiceMenu,sameSelection=sameSelection,
    effectChoiceTextRight=effectChoiceTextRight,effectChoiceText=effectChoiceText,effectCatalogActivation=effectCatalogActivation,analyze=analyze,defaults=defaults,clamp=clamp,localTime=localTime,projectTime=projectTime,
  panelFresh=panelFresh,staleGuide=staleGuide,guideEditable=guideEditable,
  pointByPlugin=pointByPlugin,enumValue=enumValue,numericTitle=numericTitle,numericCommit=numericCommit,ladderPixels=ladderPixels,controlColumns=controlColumns,
  unitSuffix=unitSuffix,flipEnvelopeVisibility=flipEnvelopeVisibility,toggleFxEnvelopeVisibility=toggleFxEnvelopeVisibility,
  numericCurveRoute=numericCurveRoute,nativeDuplicateAllowed=nativeDuplicateAllowed,searchRowVisible=searchRowVisible,searchTextKey=searchTextKey,scalarNative=scalarNative,nativeCurveBinding=nativeCurveBinding,
  ownedScalarCurves=ownedScalarCurves,parameterOffset=parameterOffset} end
local easing=...=="easing" and assert(loadfile(directory.."easing_panel.lua"))()
local form={
  editor=assert(loadfile(directory.."inline_editor.lua"))(),
  fonts=assert(loadfile(directory.."font_picker.lua"))(),
  settings=not easing and assert(loadfile(directory.."inline_settings.lua"))()
}
-- Callbacks retain only a draft until the project, owner and cursor have been
-- rechecked. No Undo block spans a defer, including a font scan or a drag.
function form.open(title,fields,callback,state)
  local f=selection.poll(r,form.selection)
  if not f.target or playState(f.project)&4~=0 then return end
  form.active={state=state or form.editor.open(title,fields,gfx.mouse_x,gfx.mouse_y),
    font=state~=nil,apply=callback,frame=f,cursor=r.GetCursorPosition()}
end
function form.text(label,value,apply)
  form.open(label,{{label=label,value=value}},function(values) return apply(values[1]) end)
end
function form.numbers(title,labels,values,apply,low,high,step,integer)
  local fields={}
  local function at(v,n) if type(v)=="table" then return v[n] end return v end
  for label in labels:gmatch("[^,]+") do
    local n=#fields+1
    fields[n]={label=label,value=("%.17g"):format(values[n]),min=at(low,n),max=at(high,n),
      step=at(step,n) or .01,integer=integer}
  end
  form.open(title,fields,function(raw)
    for j,v in ipairs(raw) do raw[j]=tonumber(v) end
    return apply(raw)
  end)
end
function form.paint()
  local input=form.input
  local a=form.active
  if not a or not input then return end
  local live=selection.poll(r,form.selection)
  local valid=selection.current(a.frame,live) and a.cursor==r.GetCursorPosition()
  if not valid or playState(live.project)&4~=0 then form.active=nil return end
  gfx.mouse_wheel=input.wheel
  local done,value
  if a.font then
    done,value=form.fonts.draw(a.state,gfx,input.key,input.unicode,input.click,uiInk,uiPalette)
  else
    done,value=form.editor.draw(a.state,gfx,input.key,input.unicode,input.click,uiPalette)
  end
  gfx.mouse_wheel=0
  if done then
    form.active=nil
    live=selection.poll(r,form.selection)
    if form.editor.canApply(a==input.owner,a.frame.project==live.project,
        selection.current(a.frame,live) and a.cursor==r.GetCursorPosition(),value~=nil,
        not live.project or playState(live.project)&4~=0) then
      local errorMessage=a.apply(value)
      if type(errorMessage)=="string" then
        a.state.error=errorMessage
        form.active=a
      end
    end
  end
end
local rampUI={states={}}
local selectionState=selection.new()
form.selection=selectionState
local clipboard,drag,numeric,colorPick,colorEditor,toneDrag
local colorExpanded={}
local toneSelection={}
local tipLabel,tipTime,tipShown
local function hoverTip(label)
  if not (r.TrackCtl_SetToolTip and r.time_precise and gfx.clienttoscreen) then return end
  if label~=tipLabel then
    if tipShown then r.TrackCtl_SetToolTip("",0,0,false) end
    tipLabel,tipTime,tipShown=label,r.time_precise(),false
  end
  if label and not tipShown and r.time_precise()-tipTime>=.45 then
    local x,y=gfx.clienttoscreen(gfx.mouse_x+10,gfx.mouse_y+18)
    r.TrackCtl_SetToolTip(label,x,y,true)
    tipShown=true
  end
end
local folded,scroll,query,wasDown,last={},0,"",false
local searchFocus,searchSelected=false,false
local addCatalog
local wasRightDown,wasMiddle=false,false
local envTarget,envProject,envRevision
local envVisibility={}
local section="ReaMier.Controls"
local guide,overlay
local function cancelColorPick()
  if not colorPick then return end
  if r.GetExtState(section,"viewerPick")==colorPick.token then
    r.SetExtState(section,"viewerPick","",false)
  end
  if r.GetExtState(section,"viewerPickReply"):sub(1,#colorPick.token+1)==colorPick.token.." " then
    r.SetExtState(section,"viewerPickReply","",false)
  end
  colorPick=nil
end
local lastScrub,nativeScrub,scrubPulse="",false,0
local function scrub(request,step)
  -- Renew even while stationary. Windows can sample intervening mouse moves,
  -- but only this loop may commit a value or extend the preview lifetime.
  if step and request~="" and r.ReaMier_ViewerScrub then
    local wire=request..(" %d %.17g"):format(math.floor(nativeGfx.mouse_x),step/gfx.uiScale())
    nativeScrub=r.ReaMier_ViewerScrub(wire)
    if nativeScrub then request="" end
  elseif nativeScrub then
    r.ReaMier_ViewerScrub("")
    nativeScrub=false
  end
  if request~="" then
    scrubPulse=scrubPulse+1
    r.SetExtState(section,"scrubPulse",tostring(scrubPulse),false)
  elseif lastScrub~="" then
    r.SetExtState(section,"scrubPulse","",false)
  end
  if request~=lastScrub then
    r.SetExtState(section,"scrub",request,false)
    lastScrub=request
  end
end
local function clearOverlay()
  if overlay then r.SetExtState(section,"overlay","",false) overlay=nil end
end
local function clearGuide()
  if guide then
    r.SetExtState(section,"guide","",false)
    r.SetExtState(section,"guideBinding","",false)
    r.SetExtState(section,"commit","",false)
    guide=nil
  end
end
-- The default slot lives only in this panel. A changed Viewer release is the
-- first operation allowed to allocate a real effect and write the stack.
local defaultTransform=video.new(definitions["reamier.transform"],"@transform")
local function pointEnabled(entry,j,pos)
  local def=entry.def
  local a,b=def.values[j],def.values[j+1]
  return entry.enabled and a and b and def.viewer and def.viewer[a.key]==b.key and
    guideEditable(entry.params[a.key].bridge=="-",entry.params[b.key].bridge=="-") and
    layouts.active(entry,a.key,pos,video.eval) and layouts.active(entry,b.key,pos,video.eval)
end
local function spatial(entry)
  if not entry or not entry.enabled then return false end
  if entry.def==defaultTransform.def then return true end
  for _,axis in pairs(entry.def.viewer or {}) do
    if type(axis)=="string" then return true end
  end
  return false
end
local function transformParts(entry)
  local function free(j) return entry.params[entry.def.values[j].key].bridge=="-" end
  return {free(1) and free(2),free(3) and free(4),free(5)}
end
local openPanel,scaling=assert(loadfile(directory.."workspace.lua"))("layout")
local panelVisible,savePanel
local running=easing and "running.easing" or "controls"
if easing then
  panelVisible,savePanel=openPanel("easing","ReaMier Easing",388,464)
  r.SetExtState("ReaMier.UI","layout2.Video.easing.hidden","0",true)
else
  panelVisible,savePanel=openPanel("controls","ReaMier Effect Controls",490,520)
end
local refreshScale
scaling=scaling or assert(loadfile(directory.."effect_panel_scale.lua"))()
gfx,refreshScale=scaling.new(nativeGfx,r,true)
refreshScale()
gfx.setfont(1,"Arial",14)
r.SetExtState("ReaMier.UI",running,"1",false)
r.atexit(function()
  if not easing then form.settings.close() cancelColorPick() scrub("") clearOverlay() clearGuide() end
  hoverTip(nil)
  r.SetExtState("ReaMier.UI",running,"",false)
  savePanel()
  gfx.quit()
end)
local function action(name)
  local cmd=r.NamedCommandLookup("_REAMIER_"..name)
  if cmd>0 then r.Main_OnCommand(cmd,0) end
end
local function editTransaction(proj,name,f)
  r.Undo_BeginBlock2(proj)
  local ok,msg=pcall(f)
  r.Undo_EndBlock2(proj,"ReaMier: "..name,-1)
  r.UpdateArrange()
  if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(ok and 1 or 2) end
  if not ok then r.ShowMessageBox(tostring(msg),"Effect Controls",0) end
  return ok
end
-- The operation belongs to the media item. The active take owns its effects.
-- Keep the menu order stable for keyboard navigation and saved projects.
local mergeModes={
  "over","under","plus","minus","from","multiply","screen","difference","min","max",
  "in","out","atop","xor","mask","stencil","copy","average","divide","exclusion",
  "geometric","hard-light","overlay","soft-light","conjoint-over","disjoint-over",
  "matte","color-burn","color-dodge","hypot"
}
local function mergeTitle(key)
  return (key:gsub("^%l",string.upper):gsub("%-(%l)",function(c) return " "..c:upper() end))
end
local function mergeMenu(item,w,row,edit,mayEdit)
  local key="P_EXT:ReaMier.merge"
  local function readMode()
    local _,mode=r.GetSetMediaItemInfo_String(item,key,"",false)
    return mode and mode~="" and mode or "over"
  end
  local mode=readMode()
  local width=math.min(152,w//2)
  if not row(w-width,25,width,mergeTitle(mode),false,"choice",24,nil,
      "Layer merge mode: "..mergeTitle(mode)..". A is this layer, B is the image below.") then return end
  local options={}
  for i,token in ipairs(mergeModes) do
    options[i]=(token==mode and "!" or "")..mergeTitle(token)
  end
  gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
  local nextMode=mergeModes[gfx.showmenu(table.concat(options,"|"))]
  if not nextMode or nextMode==mode or not mayEdit() or readMode()~=mode then return end
  edit("Layer merge / "..mergeTitle(nextMode),function()
    assert(r.GetSetMediaItemInfo_String(item,key,nextMode,true),"Cannot change the layer merge mode")
    r.UpdateItemInProject(item)
  end)
end
local function loop()
  if not panelVisible() then selection.reset(selectionState) addCatalog=nil cancelColorPick() clearGuide() colorEditor=nil toneDrag=nil rampUI.drag=nil searchFocus=false hoverTip(nil) scrub("") return end
  local key,unicode=gfx.getchar()
  if key<0 then
    if easing then r.SetExtState("ReaMier.UI","layout2.Video.easing.hidden","1",true) end
    selection.reset(selectionState)
    clearGuide()
    addCatalog=nil
    cancelColorPick()
    toneDrag=nil
    rampUI.drag=nil
    numeric=nil scrub("")
    hoverTip(nil) return
  end
  local flags=gfx.getchar(65537)
  local hidden=flags>=0 and flags&1~=0 and flags&4==0
  if hidden then clearGuide() end
  if easing and hidden then
    -- Keep an inactive dock tab out of the project and envelope APIs.
    easing.cancelDrag()
    hoverTip(nil)
    wasDown=gfx.mouse_cap&1~=0
    gfx.update() r.defer(loop) return
  end
  uiPalette=appearance.read(r)
  if not form.active and key==27 then cancelColorPick() colorEditor=nil toneDrag=nil rampUI.drag=nil end
  if refreshScale() then
    if easing then easing.cancel() end
    -- Do not commit a gesture that began in a different physical viewport.
    if numeric and numeric.phase~="text" then numeric=nil end
    drag,toneDrag,rampUI.drag=nil,nil,nil
    if colorEditor then colorEditor.drag=nil end
  end
  local toneSeen=false
  rampUI.seen=false
  local cap=gfx.mouse_cap
  local leftDown,middle=cap&1~=0,cap&64~=0
  local middleClick=middle and not wasMiddle and cap&3==0 and key~=27
  local previousLadder=numeric and numeric.phase=="ladder"
  local down=leftDown and not middle and not previousLadder and not wasMiddle
  local click=down and not wasDown
  local rightDown=cap&2~=0
  local rightClick=rightDown and not wasRightDown and not previousLadder and not wasMiddle and not middle
  wasDown,wasMiddle,wasRightDown=leftDown,middle,rightDown
  local w,h=gfx.w,gfx.h
  form.input=nil
  if form.settings and form.settings.draw(gfx,key,unicode,click,uiPalette) then
    form.active,numeric,drag,colorEditor,toneDrag,rampUI.drag=nil,nil,nil,nil,nil,nil
    cancelColorPick() clearGuide() scrub("") hoverTip(nil)
    gfx.update() r.defer(loop) return
  end
  if form.active then
    form.input={owner=form.active,key=key,unicode=unicode,click=click,wheel=gfx.mouse_wheel}
    key,unicode,cap,gfx.mouse_wheel=0,nil,0,0
    down,click,rightDown,rightClick,middle,middleClick=false,false,false,false,false,false
    numeric,drag,searchFocus=nil,nil,false
  end
  if previousLadder then
    local flags=gfx.getchar(65537)
    local lostFocus=flags>0 and flags&1~=0 and flags&6~=6
    if lostFocus or cap&3~=0 or w~=numeric.panelWidth or h~=numeric.panelHeight then numeric=nil end
    gfx.mouse_wheel=0
  elseif middle and numeric then
    numeric=nil -- mid-gesture left/text edits cannot be committed by MMB
  end
  if numeric and (key==27 or (click and (gfx.mouse_x<numeric.left or gfx.mouse_x>=numeric.right
      or gfx.mouse_y<numeric.y or gfx.mouse_y>=numeric.y+numeric.height))) then numeric=nil end
  local tooltip
  local function row(x,y,width,title,highlight,style,height,icon,tip,shift,face)
    height=height or 24
    if width<1 or y<0 or y>=h or x>=w or x+width<=0 then return false end
    local right=math.min(x+width,w)
    x=math.max(0,x)
    local hit=gfx.mouse_x>=x and gfx.mouse_x<right and gfx.mouse_y>=y and gfx.mouse_y<math.min(y+height,h)
    local hover=style~="context" and style~="disabled" and hit
    if hit and not down and (hover or tip) then tooltip=tip end
    local input=style=="field" or style=="choice" or style=="search" or style=="tone-tab" or
      style=="active-field" or style=="error-field"
    local editing=style=="active-field" or style=="error-field"
    -- The host precomputes a separate ink for each Docker face. A bright
    -- selected tab may share no readable text color with the dark canvas.
    face=highlight and style~="disabled" and uiPalette.selected or hover and uiPalette.hover or
      style=="heading" and uiPalette.raised or face
    if input then
      uiInk(highlight and "state_selected" or hover and "state_hover" or "surface_input")
      gfx.rect(x+1,y+2,math.max(0,right-x-2),height-4)
      if editing then
        uiInk(style=="error-field" and "status_error" or "state_focus",face)
        gfx.rect(x+1,y+2,math.max(0,right-x-2),height-4,0)
      end
    elseif style=="key" and highlight then
      uiInk("state_selected")
      gfx.rect(x+2,y+1,math.max(0,right-x-4),height-2)
    elseif hover or (highlight and icon~="fx" and style~="disabled") or style=="heading" or style=="context" then
      uiInk(highlight and "state_selected" or hover and "state_hover" or
        style=="context" and "surface_app" or "surface_raised")
      gfx.rect(x,y,right-x,height-1)
    end
    local accent=style=="field" or style=="choice" or editing or (style=="key" and highlight)
    uiInk(style=="error-field" and "status_error" or style=="disabled" and "text_secondary" or
      accent and "accent_action" or "text_primary",face)
    if icon and right-x>=16 then
      local cx,cy=(x+right)//2+(shift or 0),y+height//2
      if icon=="left" or icon=="right" then
        uiInk("line_control",face)
        local dir=icon=="left" and -1 or 1
        gfx.line(cx-2*dir,cy-4,cx+2*dir,cy,1)
        gfx.line(cx+2*dir,cy,cx-2*dir,cy+4,1)
      elseif icon=="down" then
        gfx.line(cx-4,cy-2,cx,cy+2,1)
        gfx.line(cx,cy+2,cx+4,cy-2,1)
      elseif icon=="stopwatch" then
        if style=="disabled" then uiInk("line_control",face)
        elseif highlight then uiInk("accent_action",face)
        else uiInk("text_secondary",face) end
        gfx.circle(cx,cy+1,5,false)
        gfx.line(cx,cy+1,cx+2,cy-1,1)
        gfx.line(cx,cy-4,cx,cy-7,1)
        gfx.line(cx-2,cy-7,cx+2,cy-7,1)
      elseif icon=="key" then
        if highlight then gfx.triangle(cx-4,cy,cx,cy-4,cx+4,cy,cx,cy+4) end
        gfx.line(cx-4,cy,cx,cy-4,1)
        gfx.line(cx,cy-4,cx+4,cy,1)
        gfx.line(cx+4,cy,cx,cy+4,1)
        gfx.line(cx,cy+4,cx-4,cy,1)
      elseif icon=="fx" then
        -- Keep the checkbox state distinguishable without relying on color.
        local bx=cx
        if highlight then
          uiInk("state_selected") gfx.rect(bx-6,cy-6,13,13)
        end
        uiInk("line_control",face) gfx.rect(bx-6,cy-6,13,13,0)
        if highlight then
          uiInk("accent_action",face)
          gfx.line(bx-3,cy,bx-1,cy+2,1)
          gfx.line(bx-1,cy+2,bx+3,cy-3,1)
        end
      elseif icon=="graph" then
        if style=="disabled" then uiInk("line_control",face)
        elseif highlight then uiInk("accent_action",face)
        else uiInk("text_secondary",face) end
        gfx.line(cx-6,cy-5,cx-6,cy+5,1)
        gfx.line(cx-6,cy+5,cx+6,cy+5,1)
        gfx.line(cx-4,cy+2,cx,cy-2,1)
        gfx.line(cx,cy-2,cx+2,cy,1)
        gfx.line(cx+2,cy,cx+6,cy-4,1)
      elseif icon=="pipette" then
        if style=="disabled" then uiInk("line_control",face)
        elseif highlight then uiInk("accent_action",face)
        else uiInk("text_secondary",face) end
        gfx.line(cx-5,cy+5,cx-4,cy+2,1)
        gfx.line(cx-4,cy+2,cx+2,cy-4,1)
        gfx.line(cx-5,cy+5,cx-2,cy+4,1)
        gfx.line(cx-2,cy+4,cx+4,cy-2,1)
        gfx.line(cx+1,cy-5,cx+5,cy-1,1)
        gfx.line(cx+2,cy-4,cx+5,cy-7,1)
        gfx.line(cx+4,cy-2,cx+7,cy-5,1)
        gfx.line(cx+5,cy-7,cx+7,cy-5,1)
      elseif icon=="clear" then
        gfx.line(cx-4,cy-4,cx+4,cy+4,1)
        gfx.line(cx+4,cy-4,cx-4,cy+4,1)
      elseif icon=="more" then
        for j=-1,1 do gfx.circle(cx+j*4,cy,1,1,1) end
      elseif icon=="grip" then
        for j=-1,1 do
          gfx.circle(cx-2,cy+j*4,1,1,1)
          gfx.circle(cx+2,cy+j*4,1,1,1)
        end
      end
    elseif right-x>=9 then
      local textRight=style=="choice" and effectChoiceTextRight(right) or right-4
      gfx.x,gfx.y=x+5,y+3
      if gfx.x<textRight then
        local text=style=="choice" and effectChoiceText(title,textRight-gfx.x-1,gfx.measurestr) or title
        gfx.drawstr(text,style=="tone-tab" and 1 or (style=="field" or editing) and 2 or 0,textRight,y+height-1)
      end
      if style=="choice" and right-x>=22 then
        local cy=y+height//2
        uiInk("line_control",face)
        gfx.triangle(right-12,cy-2,right-5,cy-2,right-8,cy+2)
      end
    end
    return hover and click and style~="disabled"
  end
  local function divider(y)
    if y>=0 and y<h then uiInk("line_divider") gfx.rect(0,y,w,1) end
  end
  uiInk("surface_panel") gfx.rect(0,0,w,h)
  if flags>=0 and flags&7==7 then
    uiInk("state_focus") gfx.rect(0,0,w,2)
  end
  if w<220 then
    selection.reset(selectionState)
    clearGuide()
    cancelColorPick()
    searchFocus=false
    addCatalog=nil
    numeric,drag=nil,nil
    scrub("")
    row(0,0,w,easing and "Widen Easing" or "Widen Effect Controls",false,"context")
    hoverTip(nil)
    gfx.update() r.defer(loop) return
  end
  -- Observe before any blocking popup. REAPER enumeration is a batch
  -- snapshot, not a click-order event stream.
  local frame=selection.poll(r,selectionState)
  if last~=frame.ownerEpoch then
    if easing then easing.cancel() end
    form.active=nil
    scroll,colorExpanded,last=0,{},frame.ownerEpoch
    folded,toneSelection={},{}
    numeric,drag,toneDrag,rampUI.drag=nil,nil,nil,nil
    addCatalog,colorEditor=nil,nil
    cancelColorPick() clearGuide() clearOverlay() scrub("")
  end
  if drag and drag.epoch~=frame.epoch then drag=nil end
  -- Keep search wide instead of competing with three text buttons.
  if row(w-34,0,34,"",true,nil,nil,"more","Panel options") then
    gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
    local pick=gfx.showmenu("Dock / Float|FX Chain|Reload UI")
    local live=selection.poll(r,selectionState)
    if pick==1 then local d=gfx.dock(-1) gfx.dock(d~1)
    elseif pick==2 and selection.current(frame,live) then
      local show=r[(frame.take and "TakeFX_" or "TrackFX_").."Show"]
      if show then show(frame.target,0,1) end
    elseif pick==3 then
      clearGuide()
      clearOverlay()
      local errors=loadPanels()
      if #errors>0 then r.ShowMessageBox(table.concat(errors,"\n"),"Invalid layouts",0) end
    end
    if live.epoch~=frame.epoch or live.project~=frame.project or live.revision~=frame.revision then
      hoverTip(nil)
      gfx.update() r.defer(loop) return
    end
  end
  if not easing then
    local clearX=w-64
    if searchFocus then
      local flags=gfx.getchar(65537)
      if flags>0 and flags&1~=0 and flags&6~=6 then searchFocus=false end
    end
    if click then
      searchFocus=not addCatalog and gfx.mouse_x>=4 and gfx.mouse_x<clearX and gfx.mouse_y>=0 and gfx.mouse_y<24
      searchSelected=false
      if searchFocus then numeric=nil end
    end
    if searchFocus then
      if key==27 then query,scroll,searchFocus="",0,false
      elseif key==13 or key==9 then searchFocus=false
      else
        local nextText,selected=searchTextKey(query,searchSelected,key,unicode,cap)
        if nextText~=query then query,scroll=nextText,0 end
        searchSelected=selected
      end
      key=0 -- Search owns its keystrokes; numeric entry must not edit.
    end
    local right=query~="" and clearX or w-38
    if click and query=="" and gfx.mouse_x>=clearX and gfx.mouse_x<right and gfx.mouse_y>=0 and gfx.mouse_y<24 then
      searchFocus,searchSelected,numeric=true,false,nil
    end
    local searchLabel=query=="" and "Find parameter..." or query
    if searchFocus and not searchSelected then searchLabel=query.."|" end
    if searchFocus and gfx.measurestr then
      while #searchLabel>1 and gfx.measurestr(searchLabel)>right-14 do
        local nextChar=utf8.offset(searchLabel,2)
        if not nextChar then break end
        searchLabel=searchLabel:sub(nextChar)
      end
    end
    row(4,0,right-4,searchLabel,searchFocus and searchSelected,"search",24,nil,"Type to filter parameters")
    if searchFocus then
      uiInk("state_focus") gfx.rect(5,2,right-6,20,0)
    end
    if query~="" and row(clearX,0,w-38-clearX,"",false,nil,24,"clear","Clear parameter filter") then
      query,scroll,searchFocus,searchSelected="",0,true,false
    end
  end
  local filter=query:lower()
  local item,track,take,target=frame.item,frame.track,frame.take,frame.target
  if not target then
    addCatalog=nil
    cancelColorPick()
    clearOverlay()
    clearGuide()
    numeric=nil
    scrub("")
    row(0,25,w,frame.reason or "Select a Video item or track",false,"context",24,nil,frame.reason)
    hoverTip(tooltip)
    gfx.update() r.defer(loop) return
  end
  local prefix=take and "TakeFX_" or "TrackFX_"
  local function fx(op,...) return r[prefix..op](target,...) end
  local _,solo=r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.solo","",false)
  local name=take and r.GetTakeName(take) or select(2,r.GetTrackName(track))
  local marker=solo=="1" and "[VIDEO SOLO] " or ""
  local metadata=take and select(2,r.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.layer","",false))
  local red,green,blue=solidRGB(metadata)
  if easing then
    row(0,0,w-34,(take and "Take   " or "Track   ")..name,false,"context")
  elseif red then
    row(0,25,w,"",false,"context")
    uiInk("line_control") gfx.rect(8,31,16,12)
    gfx.set(red,green,blue,1) gfx.rect(9,32,14,10)
    row(24,25,w-24,marker.."Solid   "..name,false,"context")
  else
    local kind=metadata=='{"kind":"text"}' and "Text" or metadata=='{"kind":"shape"}' and "Shape"
    row(0,25,w,marker..(kind or (take and "Take" or "Track")).."   "..name,false,"context")
  end
  local start=item and r.GetMediaItemInfo_Value(item,"D_POSITION") or 0
  local rate=take and r.GetMediaItemTakeInfo_Value(take,"D_PLAYRATE") or 1
  local pos=localTime(r.GetCursorPosition(),start,rate)
  local ext=take and r.GetSetMediaItemTakeInfo_String or r.GetSetMediaTrackInfo_String
  local field="P_EXT:ReaMier.videoStack"
  local function read() return select(2,ext(target,field,"",false)) or "" end
  local original=read()
  local function mayEdit()
    -- Revalidate before the first possible mutation, not at save() after
    -- native receiver/envelope changes. Intra-transaction revisions are expected.
    return selection.current(frame,selection.poll(r,selectionState)) and read()==original
  end
  local function edit(name,f)
    if not mayEdit() then return false end
    return editTransaction(frame.project,name,f)
  end
  if take and item and not easing and not (metadata or ""):match('"kind"%s*:%s*"adjustment"')
     and not (metadata or ""):match('"kind"%s*:%s*"null"') then
    mergeMenu(item,w,row,edit,mayEdit)
  end
  local function readLabels()
    local ok,raw=ext(target,effectLabels.field,"",false)
    -- REAPER reports false for an absent P_EXT key on an otherwise valid owner.
    if not ok then return (raw==nil or raw=="") and "" or nil end
    return raw
  end
  local labelRaw=readLabels()
  local labelMap=effectLabels.decode(labelRaw)
  local function labelKey(entry)
    return entry.private and ("private:"..entry.index.id) or ("native:"..entry.key)
  end
  local function labelColor(entry)
    return effectLabels.palette[effectLabels.get(labelMap,labelKey(entry))]
  end
  local function chooseLabel(entry)
    if not labelMap then
      r.ShowMessageBox("Effect label metadata could not be read. No labels were changed.","Effect Controls",0)
      return
    end
    local key=labelKey(entry)
    local current=effectLabels.get(labelMap,key)
    local menu={current==0 and "!None" or "None"}
    for i,color in ipairs(effectLabels.palette) do menu[i+1]=(current==i and "!" or "")..color.name end
    gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
    local selected=gfx.showmenu(table.concat(menu,"|"))
    if selected<1 or selected>#menu then return end
    local updated,err=effectLabels.updated(labelRaw,key,selected-1)
    if not updated then
      r.ShowMessageBox(err or "Effect label could not be saved.","Effect Controls",0)
      return
    end
    if updated==labelRaw then return end
    if not mayEdit() or (not entry.private and fx("GetFXGUID",entry.index)~=entry.key) then return end
    if readLabels()~=labelRaw then return end
    edit("Set effect label",function()
      local wrote=ext(target,effectLabels.field,updated,true)
      if not wrote or readLabels()~=updated then
        assert(ext(target,effectLabels.field,labelRaw,true),"Could not restore effect labels")
        assert(readLabels()==labelRaw,"Could not verify restored effect labels")
        error("Effect label was not saved")
      end
      labelRaw,labelMap=updated,effectLabels.decode(updated)
      if item then r.UpdateItemInProject(item) end
      if r.MarkProjectDirty then r.MarkProjectDirty(r.EnumProjects(-1,"")) end
    end)
  end
  local function selectedVideoOwners(project)
    -- Keep the command's actual selection precedence: eligible takes, otherwise
    -- eligible tracks. Store pointer identity/order, not display names/counts.
    local owners={project}
    local function isVideo(t)
      return t and select(2,r.GetSetMediaTrackInfo_String(t,"P_EXT:ReaMier.kind","",false))=="video"
    end
    for j=0,r.CountSelectedMediaItems(project)-1 do
      local candidate=r.GetSelectedMediaItem(project,j)
      local active=candidate and r.GetActiveTake(candidate)
      if active and isVideo(r.GetMediaItemTrack(candidate)) then owners[#owners+1]=active end
    end
    if #owners==1 then
      for j=0,r.CountSelectedTracks(project)-1 do
        local t=r.GetSelectedTrack(project,j)
        if isVideo(t) then owners[#owners+1]=t end
      end
    end
    return owners
  end
  local numericSeen=false
  local request,scrubStep=""
  local function editScope()
    local project=r.EnumProjects(-1,"")
    local revision=r.GetProjectStateChangeCount and r.GetProjectStateChangeCount(project)
    return project,revision
  end
  local function currentNumeric(n)
    local project,revision=editScope()
    return n.target==target and n.project==project and n.revision==revision
      and n.epoch==frame.epoch and n.original==original and n.pos==pos
      and (n.beganPlaying==nil or n.phase=="text" or panelFresh(n.beganPlaying,playState(project)))
  end
  if numeric and not currentNumeric(numeric) then numeric=nil end
  if colorPick and not currentNumeric(colorPick) then cancelColorPick() end
  if colorEditor and (not currentNumeric(colorEditor) or colorEditor.cursor~=r.GetCursorPosition()) then
    colorEditor=nil
  end
  local pickedSeen,editorSeen=false,false
  local function numericField(left,y,width,id,value,lo,hi,param,commit,definition,instance,suffix,prefix,height,dragRange)
    height=height or 24
    local active=numeric and numeric.id==id and numeric
    local title=numericTitle(param,value)
    local function preview(candidate)
      if definition and param and active.revision then
        local owner=frame.takeID or frame.trackID
        local id=frame.itemID or owner
        request=table.concat({active.revision,item and "clip" or "track",id,owner,
          instance or "-",definition.plugin,param.key,("%.17g"):format(candidate)}," ")
      end
    end
    if active then
      numericSeen=true
      active.left,active.right,active.y,active.height=left,left+width,y,height
      if active.phase=="press" or active.phase=="drag" then
        if down then
          local dx=gfx.mouse_x-active.last
          if active.phase=="drag" or math.abs(gfx.mouse_x-active.press)>=3 then
            active.phase="drag"
            active.last=gfx.mouse_x
            local cap=gfx.mouse_cap
            local step=param and param.discrete and .1 or math.min(1,(dragRange or hi-lo)/250)
            if param and not param.discrete then scrubStep=step end
            if cap&4~=0 then step=step*.1
            elseif cap&8~=0 then step=step*10 end
            active.value=clamp(active.value+dx*step,lo,hi)
            preview(clamp(enumValue(param,active.value),lo,hi))
          end
        elseif active.phase=="drag" then
          scrub("")
          local v=clamp(enumValue(param,active.value),lo,hi)
          numeric=nil
          if numericCommit(currentNumeric(active),true,true,v~=value) then commit(v) end
          return
        else
          active.phase="text"
        end
      end
      if active.phase=="ladder" then
        local ladder=active.ladder
        if y<0 or y+height>h or left<0 or left+width>w or active.initial~=value then
          numeric=nil
          return
        end
        if not middle then
          local v=clamp(enumValue(param,active.value),lo,hi)
          numeric=nil
          if numericCommit(currentNumeric(active),true,true,v~=value) then commit(v) end
          return
        end
        local rung=clamp(ladder.start+math.floor((gfx.mouse_y-ladder.originY)/ladder.pitch+.5),1,ladder.count)
        local x=math.floor(gfx.mouse_x)
        local ticks,remaining=ladderPixels(x-ladder.lastX,ladder.remaining,rung~=ladder.rung)
        ladder.rung,ladder.lastX,ladder.remaining=rung,x,remaining
        active.value=clamp(active.value+ticks*ladder.steps[rung],lo,hi)
        local v=clamp(enumValue(param,active.value),lo,hi)
        if v~=value then preview(v) end
        title=numericTitle(param,v,true)
      elseif active.phase=="text" then
        if key==13 then
          local v=tonumber(active.text)
          if v and math.abs(v)<math.huge then
            v=clamp(enumValue(param,v),lo,hi)
            numeric=nil
            if numericCommit(currentNumeric(active),true,true,v~=value) then commit(v) end
            return
          end
          active.invalid=true
        elseif key==8 or (key>=32 and key<=126 and string.char(key):match("^[%d%.%+%-eE]$")) then
          if active.replace then active.text="" active.replace=false end
          if key==8 then active.text=active.text:sub(1,-2)
          elseif #active.text<40 then active.text=active.text..string.char(key) end
          active.invalid=false
        end
        title=(active.invalid and "! " or "")..active.text.."|"
      elseif active.phase=="drag" then
        title=numericTitle(param,clamp(enumValue(param,active.value),lo,hi))
      end
    end
    local mouseX,mouseY=gfx.mouse_x,gfx.mouse_y
    local hit=mouseX>=left and mouseX<left+width and mouseY>=y and mouseY<y+height
    local units=(not active or active.phase~="text") and (suffix or "") or ""
    local visible=(prefix or "")..title..units
    if units~="" and gfx.measurestr and gfx.measurestr(visible)>width-9 then
      visible=(prefix or "")..title
    end
    local editing=active and active.phase=="text"
    local leftClick=row(left,y,width,visible,editing,
      editing and (active.invalid and "error-field" or "active-field") or "field",height,nil,"Click to type; drag sideways; middle-drag for Value Ladder"..(suffix and suffix~="" and (" / Unit:"..suffix) or ""))
    local ladder
    if not numeric and middleClick and hit and y>=0 and y+height<=h and left>=0 and left+width<=w
        and math.abs(value)<math.huge and lo<hi and hi-lo<math.huge then
      ladder=openLadder(w,h,mouseX,mouseY,dragRange or hi-lo,param and param.discrete)
    end
    if (leftClick and not active) or ladder then
      local project,revision=editScope()
      numeric={id=id,target=target,project=project,revision=revision,epoch=frame.epoch,original=original,pos=pos,
        beganPlaying=playState(project)==1,
        left=left,right=left+width,y=y,height=height,press=mouseX,last=mouseX,phase=ladder and "ladder" or "press",
        value=value,text=tostring(value),replace=true,ladder=ladder,initial=value,
        panelWidth=w,panelHeight=h,suffix=suffix}
      numericSeen=true
    end
  end
  -- The graph has no background edits. Its decoded stack is immutable until
  -- a transaction, when the cache must be evicted even if saving fails.
  local stack
  if easing and easing.raw==original and easing.pos==pos then
    stack=easing.stack
  else
    stack=ownedScalarCurves(video.decode(original,definitions,pos))
    if easing then easing.raw,easing.pos,easing.stack=original,pos,stack end
  end
  if overlay then
    local exists=false
    for _,entry in ipairs(stack) do
      if entry.id==overlay.id and entry.enabled then exists=true end
    end
    if not exists or overlay.target~=target or overlay.project~=r.EnumProjects(-1,"") then clearOverlay() end
  end
  local trackOptions,trackIds
  local function projectTracks()
    if not trackIds then trackOptions,trackIds=mapMenu(r,512) end
    return trackOptions,trackIds
  end
  local function resolve(c)
    projectTracks()
    local found
    for n,id in ipairs(trackIds) do
      if id==c.target then
        if found then return nil end
        found=n
      end
    end
    return found
  end
  local function save()
    assert(read()==original,"Video effects changed. Retry the edit.")
    for _,entry in ipairs(stack) do video.updateShape(entry,pos) end
    local text=video.encode(stack)
    if text==original then return end
    if not ext(target,field,text,true) or read()~=text then
      assert(ext(target,field,original,true) and read()==original,"Could not restore video stack after write failure")
      error("Could not persist video stack. Edit cancelled.")
    end
    original=text
    if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(8) end
    if item then r.UpdateItemInProject(item) end
    r.MarkProjectDirty(r.EnumProjects(-1,""))
  end
  local function change(name,f)
    return edit(name,function() f() save() end)
  end
  local function addEffect(def)
    local e=video.new(def,r.genGuid(""))
    if def.plugin=="reamier.curves" then e.tones=toneEditor.neutral(r.genGuid) end
    stack[#stack+1]=e
    return e
  end
  local bridgePlugin="ReaMier/video_control_v1.jsfx"
  local remap=take and select(2,ext(target,"P_EXT:ReaMier.timeRemap","",false))
  local bridgeIndex
  local function link(c)
    if c.bridge=="-" or c.bridge==remap or c.vector_blocked then return end
    if not bridgeIndex then
      bridgeIndex={}
      for j=0,fx("GetCount")-1 do
        local guid=fx("GetFXGUID",j)
        if guid and guid~="" then
          local ok,id=fx("GetNamedConfigParm",j,"fx_ident")
          if bridgeIndex[guid]~=nil or not ok or id~=bridgePlugin then bridgeIndex[guid]=false
          else bridgeIndex[guid]=j end
        end
      end
    end
    return bridgeIndex[c.bridge] or nil
  end
  local nativeFX=fx
  local function bridgeEnvelope(j,create)
    if j==nil then return end
    if take then
      if r.TakeFX_GetEnvelope then return nativeFX("GetEnvelope",j,0,create) end
    elseif r.GetFXEnvelope then return r.GetFXEnvelope(track,j,0,create) end
  end
  local function activeBridge(j,env)
    if j==nil or not env or not r.GetSetEnvelopeInfo_String then return false end
    if not nativeFX("GetEnabled",j) or nativeFX("GetOffline",j) then return false end
    local ok,state=r.GetSetEnvelopeInfo_String(env,"ACTIVE","",false)
    return ok and state=="1"
  end
  local function normalize(param,value)
    assert(type(value)=="number" and value>=param.low and value<=param.high,"Legacy key outside parameter range")
    return (value-param.low)/(param.high-param.low)
  end
  local function evaluateBridge(env,param)
    local n,v=r.Envelope_Evaluate(env,pos,48000,1)
    if n<0 or type(v)~="number" or not (math.abs(v)<math.huge) then return end
    local norm=r.ScaleFromEnvelopeMode(r.GetEnvelopeScalingMode(env),v)
    if type(norm)~="number" or not (math.abs(norm)<math.huge) then return end
    return clamp(enumValue(param,param.low+clamp(norm,0,1)*(param.high-param.low)),param.low,param.high)
  end
  local function getNativePoint(env,index)
    if not env or index<0 then return end
    local ok,t,v,shape,tension,selected=r.GetEnvelopePoint(env,index)
    if ok then return t,v,shape,tension,selected end
  end
  if easing then
    local project,revision=editScope()
    local transport=playState(project)
    local function current()
      local now,rev=editScope()
      return project==now and revision==rev and playState(project)==transport and (transport&4)==0
        and localTime(r.GetCursorPosition(),start,rate)==pos and mayEdit()
    end
    local function native(c)
      local j=link(c)
      local env=bridgeEnvelope(j,false)
      if activeBridge(j,env) and r.CountAutomationItems(env)==0 then
        return env,r.CountEnvelopePoints(env)
      end
    end
    easing.draw{
      gfx=gfx,host=r,form=form,ink=uiInk,row=row,stack=stack,raw=original,target=target,epoch=frame.epoch,
      pos=pos,duration=item and r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate or math.huge,
      transport=transport,playhead=(transport&1)~=0 and localTime(r.GetPlayPositionEx(project),start,rate) or nil,
      click=click,down=down,escape=key==27,cancel=middle or rightDown or (flags>0 and flags&1~=0 and flags&6~=6),
      revision=revision,recording=(transport&4)~=0,native=native,
      commit=function(f)
        if not current() then return false end
        easing.stack,easing.raw=nil,nil
        return change("Edit keyframe easing",f)
      end,
      setNative=function(s,index,shape,tension)
        if not current() then return end
        bridgeIndex=nil
        local env,count=native(s.curve)
        if env~=s.env or count~=s.count then return end
        edit("Edit REAPER keyframe easing",function()
          local t,v,prior,amount,selected=getNativePoint(env,index)
          assert(t and r.SetEnvelopePoint(env,index,nil,nil,shape,tension,nil,false),"Envelope edit failed")
          local tt,vv,after,actual,sel=getNativePoint(env,index)
          if t~=tt or v~=vv or shape~=after or math.abs(actual-tension)>1e-6 or sel~=selected then
            assert(r.SetEnvelopePoint(env,index,t,v,prior,amount,selected,false),"Cannot restore keyframe")
            error("Envelope edit could not be verified")
          end
          if item then r.UpdateItemInProject(item) end
          r.MarkProjectDirty(project)
        end)
      end
    }
    form.paint()
    hoverTip(tooltip)
    gfx.update() r.defer(loop) return
  end
  local function nativeAt(env)
    if not env then return -1,false end
    local index=r.GetEnvelopePointByTime(env,pos+1e-8)
    local t=getNativePoint(env,index)
    return index,t and math.abs(t-pos)<1e-7 or false
  end
  local function assertLocalTime()
    assert(not item or (rate>0 and pos>=0 and pos<=r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate),"Cursor outside item")
  end
  local function prepareNative(entry,param,curve,keys,fallback,stage,onAppend)
    assert(read()==original,"Video effects changed. Retry the edit.")
    assert(curve.bridge=="-" and not curve.target and #keys>0,"Invalid native curve transition")
    assert(not video.hasEase(curve),"Keep custom easing in ReaMier or reset segments to Linear before publishing.")
    normalize(param,fallback)
    -- Prevalidate every key before adding the proxy: non-finite/out-of-range
    -- keys or indistinguishable times cannot be migrated losslessly.
    local prior
    for _,key in ipairs(keys) do
      assert(math.abs(key[1])<math.huge and (not prior or key[1]>prior),"Invalid key time")
      prior=key[1]
      normalize(param,key[2])
    end
    local count=nativeFX("GetCount")
    local j,at=count,count
    if take then j=nativeFX("AddByName",bridgePlugin,-1)
    else
      -- The host's Audio Gate must remain last. Inserting a Vec receiver after
      -- it would let the periodic host reconciler add a separate Reorder FX Undo.
      if param.vector_curve then
        for i=0,count-1 do
          if select(2,nativeFX("GetNamedConfigParm",i,"fx_ident"))=="org.reamier.audio-gate.v1" then
            assert(i==count-1,"Wait for the Video track's Audio Gate to settle at the end of the FX chain")
            at=i
          end
        end
      end
      j=nativeFX("AddByName",bridgePlugin,false,at==count and -1 or -1000-at)
    end
    assert(j==at and nativeFX("GetCount")==count+1,"Could not create a ReaMier Video Control")
    bridgeIndex=nil
    local priorKeys,priorBase,priorRange=curve.keys,curve.base,curve.vector_range
    local ok,msg=pcall(function()
      assert(select(2,nativeFX("GetNamedConfigParm",j,"fx_ident"))==bridgePlugin,"Unexpected native control")
      local guid=nativeFX("GetFXGUID",j)
      assert(guid and guid~="","Native control has no identifier")
      if onAppend then onAppend(guid) end
      nativeFX("SetNamedConfigParm",j,"renamed_name",entry.def.name.." / "..param.label)
      assert(nativeFX("SetParam",j,0,normalize(param,fallback)),"Cannot set native control")
      nativeFX("EndParamEdit",j,0)
      local env=assert(bridgeEnvelope(j,true),"Cannot create native envelope")
      assert(activeBridge(j,env) and r.CountAutomationItems(env)==0,"Native envelope unavailable")
      local count=r.CountEnvelopePoints(env)
      assert(count<=1,"Unexpected content in new native envelope")
      local mode=r.GetEnvelopeScalingMode(env)
      local defaultShape=param.hold and 1 or 0
      for index,key in ipairs(keys) do
        local shape,tension=key[3] or defaultShape,key[4] or 0
        local value=r.ScaleToEnvelopeMode(mode,normalize(param,key[2]))
        if index==1 and count==1 then
          -- REAPER won't delete the last implicit t=0 point. Move it instead.
          assert(r.SetEnvelopePoint(env,0,key[1],value,shape,tension,false,true),"Could not replace implicit native key")
        else
          assert(r.InsertEnvelopePoint(env,key[1],value,shape,tension,false,true),"Could not create native key")
        end
      end
      r.Envelope_SortPoints(env)
      assert(r.CountEnvelopePoints(env)==#keys,"Incomplete native curve")
      for index,key in ipairs(keys) do
        local t,v,shape,tension=getNativePoint(env,index-1)
        assert(t and math.abs(t-key[1])<=1e-9 and shape==(key[3] or defaultShape)
          and math.abs(tension-(key[4] or 0))<=1e-7
          and math.abs(r.ScaleFromEnvelopeMode(mode,v)-normalize(param,key[2]))<=1e-9,"Native key did not round-trip")
      end
      curve.bridge,curve.keys,curve.base=guid,{},fallback
      if param.vector_range_required then curve.vector_range={param.low,param.high} end
      if not stage then save() end
    end)
    if not ok then
      curve.bridge,curve.keys,curve.base,curve.vector_range="-",priorKeys,priorBase,priorRange
      assert(nativeFX("Delete",j),"Could not remove incomplete native control: "..tostring(msg))
      bridgeIndex=nil
      error(msg)
    end
    return j
  end
  local function editNative(param,curve,j,env,index,here,value,nextValue)
    assertLocalTime()
    bridgeIndex=nil
    assert(read()==original and link(curve)==j and bridgeEnvelope(j,false)==env and activeBridge(j,env),
      "REAPER envelope changed. Retry the edit.")
    assert(r.CountAutomationItems(env)==0,"Edit automation items in Arrange")
    local count=r.CountEnvelopePoints(env)
    if nextValue==nil and here and count==1 then
      -- Discard only our verified single-point bridge, preserving that value
      -- as the ordinary slider value and giving Undo one operation to restore.
      local old,oldKeys,oldBase,oldRange=curve.bridge,curve.keys,curve.base,curve.vector_range
      local before=original
      curve.bridge,curve.keys,curve.base,curve.vector_range="-",{},value,nil
      save()
      if not nativeFX("Delete",j) then
        curve.bridge,curve.keys,curve.base,curve.vector_range=old,oldKeys,oldBase,oldRange
        assert(ext(target,field,before,true) and read()==before,"Could not restore original curve binding")
        original=before
        error("Could not remove native envelope. The original binding was restored.")
      end
      bridgeIndex=nil
      return
    end
    local readOK,chunk=r.GetEnvelopeStateChunk(env,"",false)
    assert(readOK and chunk~="","Could not snapshot native envelope")
    local old=curve.keys
    local ok,msg=pcall(function()
      local oldT,_,oldShape,oldTension,oldSelected=getNativePoint(env,index)
      if nextValue==nil and here then
        assert(r.DeleteEnvelopePointEx(env,-1,index),"Could not remove native key")
        assert(r.CountEnvelopePoints(env)==count-1,"Native key deletion did not round-trip")
      else
        local mode=r.GetEnvelopeScalingMode(env)
        local newValue=r.ScaleToEnvelopeMode(mode,normalize(param,nextValue or value))
        local expectTime=here and oldT or pos
        local expectShape=here and oldShape or (param.hold and 1 or 0)
        if here then
          assert(r.SetEnvelopePoint(env,index,nil,newValue,nil,nil,nil,true),"Could not update native key")
        else
          assert(r.InsertEnvelopePoint(env,pos,newValue,expectShape,0,false,true),"Could not insert native key")
        end
        r.Envelope_SortPoints(env)
        local index,at=nativeAt(env)
        local t,v,shape,tension,selected=getNativePoint(env,index)
        assert(at and t and math.abs(t-expectTime)<=1e-9 and math.abs(v-newValue)<=1e-9 and shape==expectShape
          and (not here or (tension==oldTension and selected==oldSelected))
          and r.CountEnvelopePoints(env)==count+(here and 0 or 1),"Native key did not round-trip")
      end
      if #old>0 then curve.keys={} save() end
      if item then r.UpdateItemInProject(item) end
      if r.MarkProjectDirty then r.MarkProjectDirty(r.EnumProjects(-1,"")) end
    end)
    if not ok then
      curve.keys=old
      assert(r.SetEnvelopeStateChunk(env,chunk,true),"Could not restore native envelope: "..tostring(msg))
      error(msg)
    end
  end
  local function deleteOwnedCurve(c)
    local j=link(c)
    if j then assert(fx("Delete",j)) bridgeIndex=nil end
    c.bridge,c.vector_range="-",nil
  end
  local timeIndex
  local secondsOps={GetParam=true,GetParamName=true,SetParam=true,EndParamEdit=true,GetEnvelope=true}
  local hostFX=fx
  fx=function(op,i,p,v,...)
    if type(i)~="table" then
      if i==nil then return hostFX(op) end
      if i==timeIndex and p==0 and secondsOps[op] then p=1 end
      if p==nil then return hostFX(op,i) end
      if v==nil then return hostFX(op,i,p) end
      return hostFX(op,i,p,v,...)
    end
    if op=="GetEnabled" then return i.enabled end
    if op=="GetNumParams" then return #i.def.values end
    local d=i.def.values[p+1]
    local c=i.params[d.key]
    if op=="GetParamName" then return true,d.label end
    if op=="GetParam" and c.target then return resolve(c) or c.base,d.low,d.high end
    if op=="GetParam" then return video.eval(c,pos,d.hold),d.low,d.high end
    if op=="SetParam" then
      assert(c.bridge=="-","Edit the automated value at its numeric field or in Arrange")
      c.target=nil
      if #c.keys==0 then c.base=v else video.put(c,pos,v) end
    elseif op~="EndParamEdit" then error("Unknown effect operation "..op) end
  end
  local function duplicateEffect(entry,n)
    local copy=video.decode(video.encode(stack),definitions,pos)[n]
    copy.id=r.genGuid("")
    local plans={}
    for _,param in ipairs(entry.def.values) do
      local curve=entry.params[param.key]
      if curve.bridge~="-" then
        local j=link(curve)
        local env=bridgeEnvelope(j,false)
        local active=activeBridge(j,env)
        local count=active and r.CountEnvelopePoints(env) or 0
        assert(nativeDuplicateAllowed(active,active and r.CountAutomationItems(env) or 0,count),
          "Duplicate is unavailable for missing, inactive or unsupported envelopes, including automation items.")
        local mode=r.GetEnvelopeScalingMode(env)
        local keys={}
        for index=0,count-1 do
          local t,v,shape,tension=getNativePoint(env,index)
          assert(t,"Could not read the source envelope")
          local normalized=r.ScaleFromEnvelopeMode(mode,v)
          assert(normalized>=0 and normalized<=1,"Could not represent the source envelope value")
          keys[#keys+1]={t,param.low+normalized*(param.high-param.low),shape,tension}
        end
        local fallback=assert(evaluateBridge(env,param),"Could not evaluate the source envelope")
        local visible
        if param.vector_curve then
          local ok,chunk=r.GetEnvelopeStateChunk(env,"",false)
          local replacement,after
          if ok then replacement,after=flipEnvelopeVisibility(chunk) end
          assert(replacement,"Could not read vector envelope visibility")
          visible=not after
        end
        local dest=copy.params[param.key]
        dest.bridge,dest.vector_range="-",nil
        plans[#plans+1]={param=param,curve=dest,keys=keys,fallback=fallback,visible=visible}
      end
    end
    -- Keep the project stack unchanged until every independent receiver is ready.
    local created={}
    local inserted=false
    local ok,msg=pcall(function()
      for _,plan in ipairs(plans) do
        local index=prepareNative(copy,plan.param,plan.curve,plan.keys,plan.fallback,true)
        created[#created+1]=index
        if plan.visible~=nil then
          local env=assert(bridgeEnvelope(index,false),"Could not read duplicated vector envelope")
          local ok,chunk=r.GetEnvelopeStateChunk(env,"",false)
          local replacement,after
          if ok then replacement,after=flipEnvelopeVisibility(chunk) end
          assert(replacement,"Could not read duplicated vector visibility")
          if after==plan.visible then
            assert(r.SetEnvelopeStateChunk(env,replacement,true),"Could not preserve vector envelope visibility")
            local exists,stored=r.GetEnvelopeStateChunk(env,"",false)
            local check,flipped
            if exists then check,flipped=flipEnvelopeVisibility(stored) end
            assert(check and flipped~=plan.visible,"Vector envelope visibility did not round-trip")
          end
        end
      end
      table.insert(stack,n+1,copy)
      inserted=true
      save()
    end)
    if not ok then
      if inserted then table.remove(stack,n+1) end
      for index=#created,1,-1 do
        assert(nativeFX("Delete",created[index]),"Could not remove incomplete duplicate: "..tostring(msg))
      end
      bridgeIndex=nil
      error(msg)
    end
  end
  local function snapshotValues(entry,n,title)
    assert(read()==original,"Video effects changed. Retry the edit.")
    local snapshot=video.decode(video.encode(stack),definitions,pos)[n]
    local nextClipboard={kind=title,targets={},caption=snapshot.caption,path=snapshot.path,stops=snapshot.stops,tones=snapshot.tones,
      grid=snapshot.grid,weights=snapshot.weights,ghosts=snapshot.ghosts,ramp=snapshot.ramp}
    for index,param in ipairs(entry.def.values) do
      local curve=entry.params[param.key]
      local value=fx("GetParam",entry,index-1)
      if curve.bridge~="-" then
        local j=link(curve)
        local env=bridgeEnvelope(j,false)
        value=assert(activeBridge(j,env) and evaluateBridge(env,param),"Could not read the active native envelope")
      end
      nextClipboard[index]=value
      nextClipboard.targets[index]=curve.target
    end
    return nextClipboard
  end
  local function setScalar(entry,param,curve,value,j,env,index,here,keyAction,nextValue)
    local route=numericCurveRoute(curve.bridge~="-",env~=nil,#curve.keys>0,keyAction)
    if route=="blocked" then error("Native envelope is missing or inactive") end
    if route=="native" then
      return editNative(param,curve,j,env,index,here,value,nextValue)
    elseif route=="static" then
      curve.base=nextValue
      return save()
    end
    assertLocalTime()
    if video.hasEase(curve) then
      local at,exists=video.find(curve,pos)
      if keyAction and exists then table.remove(curve.keys,at)
      else video.put(curve,pos,nextValue or value) end
      return save()
    end
    local staged={keys={}}
    for k,key in ipairs(curve.keys) do staged.keys[k]={key[1],key[2]} end
    local at,exists=video.find(staged,pos)
    if keyAction and exists then table.remove(staged.keys,at)
    else video.put(staged,pos,nextValue or value) end
    if #staged.keys==0 then
      curve.base,curve.keys=value,{}
      return save()
    end
    prepareNative(entry,param,curve,staged.keys,value)
  end
  local function showGuide(entry,index,path,automatic)
    if hidden or not entry or not entry.enabled or not (path or spatial(entry)) then clearGuide() return end
    local transform=entry.def==defaultTransform.def
    if automatic==nil then automatic=not path and not index end
    local indices={}
    if path then
      if not entry.path then clearGuide() return end
      for j=1,4 do
        if entry.params[entry.def.values[j].key].bridge~="-" then clearGuide() return end
      end
      for j in ipairs(entry.path) do indices[j]=j end
    elseif not transform then
      -- Automatic selection uses definition order. Explicit View makes the
      -- clicked pair slot one, preserving its existing drag binding.
      if index and pointEnabled(entry,index+1,pos) then indices[1]=index end
      for j in ipairs(entry.def.values) do
        if j-1~=index and #indices<64 and pointEnabled(entry,j,pos) then indices[#indices+1]=j-1 end
      end
      if #indices==0 then clearGuide() return end
    end
    local owner=take and select(2,ext(target,"GUID","",false)) or r.GetTrackGUID(track)
    if not owner or owner=="" then clearGuide() return end
    guide={target=target,epoch=frame.epoch,project=frame.project,id=entry.id,def=entry.def,
      virtual=entry==defaultTransform,path=path,indices=indices,index=not path and indices[1],
      -- Selection follows the edit cursor. Explicit View can still arm the playback worker.
      original=original,pos=pos,automatic=automatic,token=(automatic and "auto:" or "")..r.genGuid(""),
      revision=select(2,editScope()),state=playState(frame.project)}
    local fields={guide.token,owner.."|"..entry.id}
    local binding={}
    if transform then
      fields[3]="@transform"
      for _,editable in ipairs(transformParts(entry)) do fields[#fields+1]=editable and 1 or 0 end
    else
      binding[1]=guide.token
      for _,p in ipairs(indices) do
        for c=0,1 do
          if path then
            local center,scale=fx("GetParam",entry,c),fx("GetParam",entry,c+2)*.5
            fields[#fields+1]=center+entry.path[p][c+1]*scale
            binding[#binding+1]=("vertex_%d -16 16 %.17g %.17g"):format((p-1)*6+c,center,scale)
          else
            local d=entry.def.values[p+c+1]
            fields[#fields+1]=fx("GetParam",entry,p+c)
            binding[#binding+1]=("%s %.17g %.17g 0 1"):format(d.key,d.low,d.high)
          end
        end
      end
    end
    r.SetExtState(section,"commit","",false)
    r.SetExtState(section,"guideBinding",table.concat(binding," "),false)
    r.SetExtState(section,"guide",table.concat(fields," "),false)
  end
  local function refreshGuide()
    if not guide then return end
    if target~=guide.target or guide.epoch~=frame.epoch or r.EnumProjects(-1,"")~=guide.project then
      clearGuide() return
    end
    local entry=guide.virtual and defaultTransform
    for _,i in ipairs(stack) do
      if i.def==guide.def and (guide.virtual or i.id==guide.id) then entry=i break end
    end
    if not entry or not entry.enabled then clearGuide() return end
    local msg=r.GetExtState(section,"commit")
    local state=playState(frame.project)
    local recording=state&4~=0
    local transform=entry.def==defaultTransform.def
    local changed=guide.revision~=frame.revision or (guide.state&4)~=(state&4) or transform and state~=guide.state
    if original~=guide.original or pos~=guide.pos or staleGuide(guide.state==1,state==1,changed,recording) then
      -- Rebuild handles and permissions when a numeric edit, Undo, seek or
      -- transport transition invalidates the old release token.
      if msg~="" then r.SetExtState(section,"commit","",false) end
      if not recording or guide.state&4==0 then showGuide(entry,guide.index,guide.path,guide.automatic) end
      return
    end
    if msg=="" then return end
    r.SetExtState(section,"commit","",false)
    -- A new panel press can change the active control later in this tick.
    -- Never apply a queued release from the previous control in that gap.
    if click or middleClick or rightClick then return end
    local token,a,b,slot=msg:match("^(%S+) (%S+) (%S+) ?(%d*)$")
    a,b=tonumber(a),tonumber(b)
    if token~=guide.token or not a or not b or not (math.abs(a)<math.huge and math.abs(b)<math.huge) then return end
    local ok
    if transform then
      slot=tonumber(slot)
      if state&5~=0 or not slot or slot<1 or slot>6 then return end
      if item and (rate<=0 or pos<0 or pos>=r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate) then return end
      local part=slot==1 and 1 or slot==6 and 3 or 2
      if not transformParts(entry)[part] then return end
      local start=(part-1)*2
      local values=part==3 and {a} or {a,b}
      local different=false
      for j,value in ipairs(values) do
        local param=entry.def.values[start+j]
        if value<param.low or value>param.high then return end
        if value~=fx("GetParam",entry,start+j-1) then different=true end
      end
      if not different then return end
      ok=change("Transform in Viewer",function()
        if entry==defaultTransform then entry=addEffect(entry.def) end
        for j,value in ipairs(values) do fx("SetParam",entry,start+j-1,value) end
      end)
    else
      local p=guide.indices[slot=="" and 1 or tonumber(slot)]
      if not p then return end
      ok=change("Move control point",function()
        for c,value in ipairs({a,b}) do
          if guide.path then
            local center=fx("GetParam",entry,c-1)
            local size=fx("GetParam",entry,c+1)
            assert(size~=0,"Cannot move a vertex on a zero-size path")
            entry.path[p][c]=clamp(2*(value-center)/size,-16,16)
          else
            local d=entry.def.values[p+c]
            fx("SetParam",entry,p+c-1,clamp(value,d.low,d.high))
          end
        end
      end)
    end
    if ok then showGuide(entry,guide.index,guide.path,guide.automatic) else clearGuide() end
  end
  refreshGuide()
  local function bakeAudio(i)
    local internal=type(i)=="table"
    local options,tracks={},{}
    for n=0,r.CountTracks(0)-1 do
      local t=r.GetTrack(0,n)
      local _,name=r.GetTrackName(t)
      local mark=internal and i.audio==r.GetTrackGUID(t) and "!" or ""
      options[#options+1]=mark..(n+1).."  "..name:gsub("[|%c]"," ")
      tracks[#tracks+1]=t
    end
    gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
    local source=tracks[gfx.showmenu(table.concat(options,"|"))]
    if not source then return end
    local bands=8
    if internal then
      bands=({8,16,32,64,128})[gfx.showmenu("8 bands|16 bands|32 bands|64 bands|128 bands")]
      if not bands then return end
      for j=0,(i.bands or 8)-1 do
        assert(i.params["band_"..j].bridge=="-","Audio bands cannot carry native numeric curves")
      end
      if bands<(i.bands or 8) and r.ShowMessageBox("Remove higher bands and their keys for the entire effect?","Audio Display",4)~=6 then return end
    end
    if not mayEdit() or (r.ValidatePtr2 and not r.ValidatePtr2(frame.project,source,"MediaTrack*")) then return end
    local left,right=r.GetSet_LoopTimeRange(false,false,0,0,false)
    if item then left=math.max(left,start) right=math.min(right,start+r.GetMediaItemInfo_Value(item,"D_LENGTH")) end
    assert(right>left and rate>0,"Select a time range within the target")
    local fps=r.TimeMap_curFrameRate(0)
    assert(fps>0 and (right-left)*fps<=100000 and math.ceil((right-left)*fps)*bands<=8000000,"Choose a shorter time selection")
    local spectrum=fx("GetParam",i,0)>.5
    local accessor=assert(r.CreateTrackAudioAccessor(source))
    local frames={}
    local success,msg=pcall(function()
      local buffer=r.new_array(256)
      for j=0,math.ceil((right-left)*fps)-1 do
        local t=left+j/fps
        buffer.clear()
        assert(r.GetAudioAccessorSamples(accessor,24000,1,t,256,buffer)>=0,"Audio read failed")
        frames[#frames+1]={localTime(t,start,rate),analyze(buffer.table(),spectrum,bands)}
      end
    end)
    r.DestroyAudioAccessor(accessor)
    assert(success,msg)
    local commit=internal and change or edit
    commit("Bake audio bands",function()
      if internal then video.audio(i,r.GetTrackGUID(source),bands) end
      for band=1,bands do
        if type(i)=="table" then
          local c=i.params["band_"..(band-1)]
          assert(c.bridge=="-","Audio bands cannot carry native numeric curves")
          local keys={}
          local a,b=localTime(left,start,rate),localTime(right,start,rate)
          for _,k in ipairs(c.keys) do if k[1]<a or k[1]>=b then keys[#keys+1]=k end end
          for _,f in ipairs(frames) do keys[#keys+1]={f[1],f[2][band]} end
          table.sort(keys,function(x,y) return x[1]<y[1] end)
          c.keys=keys
        else
        local param=band+5
        local env
        if take then env=fx("GetEnvelope",i,param,true)
        else env=r.GetFXEnvelope(track,i,param,true) end
        assert(env,"Cannot create audio envelope")
        r.DeleteEnvelopePointRange(env,localTime(left,start,rate),localTime(right,start,rate))
        for _,frame in ipairs(frames) do
          assert(r.InsertEnvelopePoint(env,frame[1],(frame[2][band]+1)*.5,0,0,false,true))
        end
        r.Envelope_SortPoints(env)
        end
      end
    end)
  end
  local function bakeAudioSafe(i)
    local ok,message=pcall(bakeAudio,i)
    if not ok then r.ShowMessageBox(tostring(message),"Audio Display",0) end
  end
  local count=fx("GetCount")
  local entries,found={},{}
  for i=0,count-1 do
    if remap and remap~="" and fx("GetFXGUID",i)==remap and
        select(2,fx("GetNamedConfigParm",i,"fx_ident"))=="ReaMier/video_control_v1.jsfx" then
      timeIndex=i
      entries[#entries+1]={index=i,key=remap,title="Time Remap",params=1}
    end
  end
  for n,e in ipairs(stack) do
    found[e.def.name]=true
    entries[#entries+1]={private=true,order=n,index=e,key=e.id,title=(e.caption and "Text" or e.def.name),point=e.def,params=#e.def.values}
  end
  if addCatalog and (addCatalog.target~=target or addCatalog.project~=frame.project or addCatalog.epoch~=frame.epoch) then addCatalog=nil end
  if row(w-80,50,76,"Easing",r.GetExtState("ReaMier.UI","running.easing")=="1","tone-tab",24,nil,
      "Open the Easing panel") then action("SHOW_EASING") end
  if row(4,50,w-86,addCatalog and "Close effect search" or "+ Add effect...",true,nil,nil,nil,
      addCatalog and "Close effect search (Esc)" or "Search and add an effect") then
    if addCatalog then addCatalog=nil
    else
      local project,revision=editScope()
      addCatalog={target=target,project=project,revision=revision,epoch=frame.epoch,original=original,owners=selectedVideoOwners(project),
        query="",offset=0,active=1}
      searchFocus=false
      numeric,drag,toneDrag,colorEditor=nil,nil,nil,nil
      cancelColorPick() scrub("")
      key=0
    end
  end
  divider(74)
  if addCatalog then
    local state=addCatalog
    local firstY,pitch=122,23
    local slots=math.max(0,(h-firstY)//pitch)
    local up,downKey=key==30064,key==1685026670 -- REAPER gfx up/down
    local nextText,selected=state.query,state.selected
    if not up and not downKey then nextText,selected=searchTextKey(state.query,state.selected,key,unicode,cap) end
    if nextText~=state.query then state.query,state.offset,state.active=nextText,0,1 end
    state.selected=selected
    local matches=effectCatalog(pointCatalog,state.query,take~=nil)
    local n=#matches
    if (up or downKey) and n>0 then
      state.active=clamp(state.active+(up and -1 or 1),1,n)
      state.offset=clamp(state.offset,state.active-slots,state.active-1)
    end
    state.offset=clamp(state.offset-gfx.mouse_wheel//120*3,0,math.max(0,n-slots))
    gfx.mouse_wheel=0
    local caption=state.query=="" and "Find effect..." or state.query
    while #caption>1 and gfx.measurestr and gfx.measurestr(caption)>w-24 do
      caption=caption:sub(utf8.offset(caption,2) or #caption)
    end
    row(4,78,w-8,caption,state.selected,"search",24,nil,"Type to search by effect name or category")
    uiInk("state_focus") gfx.rect(5,80,w-10,20,0)
    if key==27 then addCatalog=nil end
    local scope=take and "Selected video items" or "Selected video tracks"
    local selectedEntry=matches[state.active]
    local targetHint=selectedEntry and not selectedEntry.command and "Displayed owner" or scope
    row(4,102,w-8,n==0 and "No matching effects" or (("%d results  /  %s"):format(n,targetHint)),false,"context",19)
    local pick=nil
    local resultWidth=n>slots and w-17 or w-8
    for j=1,slots do
      local index=state.offset+j
      local entry=matches[index]
      if not entry then break end
      local label=entry.name.."   /   "..entry.group
      local help=entry.name.." — "..(entry.command and scope or "Displayed owner")
      local pressed=row(4,firstY+(j-1)*pitch,resultWidth,label,index==state.active,nil,pitch,nil,help)
      if pressed or (key==13 and not nextText:find("[\128-\255]") and index==state.active) then pick=entry end
    end
    if n>slots and slots>0 then
      local length=slots*pitch
      local thumb=math.max(10,length*slots//n)
      uiInk("line_divider") gfx.rect(w-9,firstY,3,length)
      uiInk("line_control") gfx.rect(w-9,firstY+(length-thumb)*state.offset//(n-slots),3,thumb)
    end
    -- A scroll that moves the active result out of view cannot activate a hidden row.
    if pick then
      addCatalog=nil
      local project,revision=editScope()
      local same=project==state.project and state.epoch==frame.epoch and revision==state.revision
        and state.original==original and mayEdit()
      if same and pick.command then same=sameSelection(state.owners,selectedVideoOwners(project)) end
      if effectCatalogActivation(same,true,key~=27) then
        if pick.command then
          clearGuide()
          action(pick.command)
        else
          local added
          if change("Add "..pick.name,function() added=addEffect(pick) end) then showGuide(added) end
        end
      end
    end
    hoverTip(tooltip)
    gfx.update() r.defer(loop) return
  end
  scroll=math.max(0,scroll-gfx.mouse_wheel//120*50) gfx.mouse_wheel=0
  local y=76-scroll
  -- Unchanged defaults are virtual. Merely selecting a clip must not dirty the RPP.
  local fields={Transform={"Position X","Position Y","Scale X","Scale Y","Rotation"},Opacity={"Opacity"}}
  local compact,valueX,prevX,nextX,keyWidth=controlColumns(w)
  local matches=0
  local function labelMatches(label) return label:lower():find(filter,1,true)~=nil end
  local function clickedRows(top,bottom)
    return click and gfx.mouse_x>=0 and gfx.mouse_x<w and gfx.mouse_y>=math.max(76,top) and gfx.mouse_y<math.min(h,bottom)
  end
  local function guideTitle(entry)
    local active=guide and guide.id==entry.id
    return active,active and "Hide Viewer controls" or "Show Viewer controls"
  end
  for _,kind in ipairs({"Transform","Opacity"}) do
    local labels=fields[kind]
    local present=filter==""
    for _,label in ipairs(labels) do if labelMatches(label) then present=true break end end
    if not found[kind] and present then
      local entry=kind=="Transform" and defaultTransform
      if y>=76 then
        local active,tip
        if entry then active,tip=guideTitle(entry) end
        if row(0,y,w,kind.."   /   Default",active,"heading",24,nil,tip) then
          if active then clearGuide() else showGuide(entry) end
        end
        divider(y+23)
      end
      y=y+25
      for n,label in ipairs(labels) do
        if labelMatches(label) then
          matches=matches+1
          local definition=definitions["reamier."..kind:lower()]
          local param=definition.values[n]
          local unified=scalarNative(definition,param)
          local valueY=y
          if y>=76 and y<h then
            if clickedRows(y,y+paramHeight) then showGuide(entry) end
            local left=unified and valueX or w-108
            local width=unified and (prevX-valueX-6) or 108
            row(16,y,left-20,label,false,nil,paramHeight,nil,label)
            local initial=defaults(kind,n-1)
            numericField(left,valueY,width,"default:"..kind..":"..n,initial,param.low,param.high,param,function(value)
              change("Set "..label,function()
                local i=addEffect(definition)
                fx("SetParam",i,n-1,value)
                fx("EndParamEdit",i,n-1)
              end)
            end,definition,nil,unitSuffix(param,false),nil,paramHeight)
            if unified and row(prevX+keyWidth,valueY,keyWidth,"",false,"key",paramHeight,"key","Add first keyframe") then
              edit("Add first key",function()
                assertLocalTime()
                local entry=addEffect(definition)
                prepareNative(entry,param,entry.params[param.key],{{pos,initial}},initial)
              end)
              scrub("")
              gfx.update() r.defer(loop) return
            end
          end
          y=y+(compact and paramHeight or 25)
        end
      end
    end
  end
  local function header(e,enabled)
    local hasGrip=not e.private
    local arrow=hasGrip and 24 or 0
    local color=labelColor(e)
    uiInk(uiPalette.raised and "surface_raised" or "surface_app",nil,color,true)
    gfx.rect(0,y,w,paramHeight)
    local grip=hasGrip and row(0,y,24,"",false,nil,paramHeight,"grip","Drag effect to reorder",nil,uiPalette.raised)
    local collapsed=filter=="" and folded[e.key]
    local fold=row(arrow,y,24,"",false,filter~="" and "disabled" or nil,paramHeight,collapsed and "right" or "down",
      filter~="" and "Expanded while filtering" or (collapsed and "Expand effect" or "Collapse effect"),nil,uiPalette.raised)
    local bypass=row(arrow+24,y,26,"",enabled,nil,paramHeight,"fx",enabled and "Bypass effect" or "Enable effect",nil,uiPalette.raised)
    local titleX=arrow+(color and 66 or 51)
    local controls=e.private and spatial(e.index)
    local active,tip=false,e.title
    if controls then active,tip=guideTitle(e.index) end
    local name=row(titleX,y,w-titleX-34,e.title,active,nil,paramHeight,nil,tip,nil,uiPalette.raised)
    if color then gfx.set(color.r,color.g,color.b,1) gfx.rect(arrow+54,y+7,8,8) end
    local more=row(w-34,y,34,"",false,nil,paramHeight,"more","Effect options",nil,uiPalette.raised)
    if name then
      if controls and not active then showGuide(e.index) else clearGuide() end
    end
    if filter=="" and (fold or name and not controls) then folded[e.key]=not folded[e.key] end
    uiInk("line_divider") gfx.rect(0,y+paramHeight,w,1)
    return bypass,more,grip
  end
  local function graphButton(x,y,envelope,private,width)
    if y>=h then return end
    local supported=envelope and r.GetEnvelopeStateChunk and r.SetEnvelopeStateChunk
    local revision
    if supported then
      local project
      project,revision=editScope()
      if envTarget~=target or envProject~=project or envRevision~=revision then
        envTarget,envProject,envRevision,envVisibility=target,project,revision,{}
      end
    end
    if supported and (envVisibility[envelope]==nil or revision==nil) then
      local ok,chunk=r.GetEnvelopeStateChunk(envelope,"",false)
      local changed,willShow
      if ok then changed,willShow=flipEnvelopeVisibility(chunk) end
      envVisibility[envelope]=changed and (willShow and "hidden" or "visible") or false
    end
    local state=supported and envVisibility[envelope]
    local label
    if state=="visible" then label="Hide envelope in Arrange"
    elseif state=="hidden" then label="Show envelope in Arrange"
    elseif private and not envelope then label="This control uses internal keys only"
    else label="No editable native envelope in Arrange" end
    if not row(x,y,width or 44,"",state=="visible",not state and "disabled" or nil,paramHeight,"graph",label) then return end
    -- Read current state rather than applying the cached display value.
    local ok,chunk=r.GetEnvelopeStateChunk(envelope,"",false)
    if not ok then envVisibility[envelope]=nil return end
    local updated,visible=flipEnvelopeVisibility(chunk)
    if not updated then envVisibility[envelope]=nil return end
    edit(visible and "Show FX envelope" or "Hide FX envelope",function()
      assert(r.SetEnvelopeStateChunk(envelope,updated,true),"Could not change envelope visibility")
      envVisibility[envelope]=visible and "visible" or "hidden"
      if r.TrackList_AdjustWindows then r.TrackList_AdjustWindows(false) end
      if item then r.UpdateItemInProject(item) end
    end)
  end
  local function parameterActive(e,p,widget)
    if not e.private then return true end
    local i=e.index
    if not layouts.active(i,i.def.values[p+1].key,pos,video.eval) then return false end
    if i.tones and p<3 then return false end
    if i.ramp and ((widget=="map" and p<=9) or (widget=="ramp" and p>=4 and p<=9)) then return false end
    if i.stops and ((widget=="curve" and p<3) or (widget=="map" and p<10) or
        (widget=="ramp" and p>=4 and p<=9) or
        (widget=="profile" and e.point.values[p+1].key:match("^color_"))) then return false end
    return not ((i.caption and p<2) or (i.path and p==4) or (i.weights and p>=2) or (i.grid and p<9*i.grid.channels))
  end
  local function visibleColor(e,p,widget)
    return parameterActive(e,p,widget) and parameterActive(e,p+1,widget) and parameterActive(e,p+2,widget)
  end
  local function colorContext()
    local project,revision=editScope()
    return {target=target,project=project,revision=revision,epoch=frame.epoch,original=original,pos=pos,cursor=r.GetCursorPosition()}
  end
  -- Portable, explicitly seeded swatch editor. The display-space gamut is
  -- only the editing surface, never a substitute for the exact stored RGB.
  local function editorRGB(hue,saturation,value)
    local k=(hue%1)*6
    local m=value*(1-saturation)
    local n=value*(1-saturation*(k%1))
    local q=value*(1-saturation*(1-k%1))
    local sector=math.floor(k)
    if sector==0 then return value,q,m elseif sector==1 then return n,value,m
    elseif sector==2 then return m,value,q elseif sector==3 then return m,n,value
    elseif sector==4 then return q,m,value else return value,m,n end
  end
  local function seedEditor(editor,values)
    -- Positive HDR is a wider working interval, not a display transfer.
    -- Negative values have no HSV representation and remain in the RGB fields.
    editor.scale=math.max(1,values[1],values[2],values[3])
    local a,b,c=clamp(values[1]/editor.scale,0,1),clamp(values[2]/editor.scale,0,1),clamp(values[3]/editor.scale,0,1)
    local value=math.max(a,b,c)
    local delta=value-math.min(a,b,c)
    editor.s,editor.v=value>0 and delta/value or 0,value
    if delta==0 then return end
    if value==a then editor.h=((b-c)/delta%6)/6
    elseif value==b then editor.h=((c-a)/delta+2)/6
    else editor.h=((a-b)/delta+4)/6 end
  end
  local colorEditorHeight=204
  local function drawColorEditor(y,title,editor,values,minimum,maximum,apply)
    if y<76 or y>=h then return end
    editorSeen=true
    local x,top,svWidth,svHeight=10,y+6,w-56,79
    if svWidth<42 then return end
    local hx,hw=x+svWidth+8,26
    local function inside(left,width)
      return gfx.mouse_x>=left and gfx.mouse_x<left+width and gfx.mouse_y>=top
        and gfx.mouse_y<math.min(top+svHeight,h)
    end
    if click and inside(x,svWidth) then editor.drag="sv"
    elseif click and inside(hx,hw) then editor.drag="h" end
    if not down then editor.drag=nil end
    local function setDraft(rgb)
      for j=1,3 do
        if not rgb[j] or not (math.abs(rgb[j])<math.huge) then editor.validation="Enter finite R, G and B values" return end
        if rgb[j]~=values[j] and (rgb[j]<minimum[j] or rgb[j]>maximum[j]) then
          editor.validation=("%s must be in [%g, %g]"):format(("RGB"):sub(j,j),minimum[j],maximum[j])
          return
        end
      end
      editor.validation=nil
      editor.draft=(rgb[1]~=values[1] or rgb[2]~=values[2] or rgb[3]~=values[3]) and rgb or nil
    end
    if editor.drag then
      local yy=clamp((gfx.mouse_y-top)/(svHeight-1),0,1)
      if editor.drag=="h" then editor.h=yy
      else
        editor.s=clamp((gfx.mouse_x-x)/(svWidth-1),0,1)
        editor.v=1-yy
      end
      local draft={editorRGB(editor.h,editor.s,editor.v)}
      for j=1,3 do
        draft[j]=draft[j]*editor.scale
        if math.abs(draft[j]-math.max(values[j],0))<=1e-12*editor.scale then draft[j]=values[j] end
      end
      setDraft(draft)
    end
    uiInk("surface_raised")
    gfx.rect(0,y,w,colorEditorHeight-2)
    if gfx.gradrect then
      -- Each one-pixel line is an exact constant-value gradient, avoiding
      -- quantized HSV cells while retaining the same pointer coordinates.
      local red,green,blue=editorRGB(editor.h,1,1)
      for j=0,svHeight-1 do
        local value=1-j/(svHeight-1)
        local scale=value/(svWidth-1)
        gfx.gradrect(x,top+j,svWidth,1,value,value,value,1,
          (red-1)*scale,(green-1)*scale,(blue-1)*scale,0,0,0,0,0)
      end
    else
      for j=0,11 do
        for k=0,19 do
          local r,g,b=editorRGB(editor.h,k/19,1-j/11)
          gfx.set(r,g,b,1)
          gfx.rect(x+k*svWidth/20,top+j*svHeight/12,svWidth/20+1,svHeight/12+1)
        end
      end
    end
    for j=0,svHeight-1 do
      local red,green,blue=editorRGB(j/(svHeight-1),1,1)
      gfx.set(red,green,blue,1)
      gfx.rect(hx,top+j,hw,1)
    end
    local cx=x+editor.s*(svWidth-1)
    local cy=top+(1-editor.v)*(svHeight-1)
    gfx.set(0,0,0,1) gfx.circle(cx,cy,4,false)
    gfx.set(1,1,1,1) gfx.circle(cx,cy,3,false)
    local hy=top+(editor.h%1)*(svHeight-1)
    gfx.line(hx-2,hy,hx+hw+2,hy)
    local rgb=editor.draft or values
    local label=editor.linear and "Scene-linear working RGB" or
      editor.which and "Normalized ramp RGB" or "Effect-native RGB"
    local a,b,status,detail=nil,nil,editor.which and "Normalized ramp RGB" or "Effect RGB (unmanaged)",""
    if editor.linear then
      local response=r.ReaMier_HdrColorChips and r.ReaMier_HdrColorChips(editor.project,
        ("%.17g %.17g %.17g %.17g %.17g %.17g"):format(values[1],values[2],values[3],rgb[1],rgb[2],rgb[3])) or "viewer"
      local mode,space,left,right,ev,gamma,info=response:match("^(%a+) (%S+) (%x+) (%x+) (%S+) (%S+)\n([^%c]+)$")
      if mode and #left==6 and #right==6 then
        a,b=tonumber(left,16),tonumber(right,16)
        label=space.." RGB"
        status=mode=="ocio" and "Viewer OCIO • SDR preview" or mode=="raw" and "Viewer Raw • SDR preview" or
          mode=="reference" and "sRGB reference • direct Viewer" or "Viewer sRGB • SDR preview"
        detail=info.." • EV "..ev.." • Gamma "..gamma
      else
        status=({pending="Waiting for current Viewer",error="Viewer transform unavailable",
          rgb="Use the Viewer A/RGB view",viewer="Open the current unlocked Viewer"})[response] or "Display preview unavailable"
      end
    end
    local chipsY=top+svHeight+6
    local columns=(w-20)/2
    local function chip(left,width,color,canvas)
      if color then
        gfx.set((color>>16)/255,((color>>8)&255)/255,(color&255)/255,1)
      elseif not editor.linear then
        gfx.set(clamp(canvas[1],0,1),clamp(canvas[2],0,1),clamp(canvas[3],0,1),1)
      else uiInk("surface_input") end
      gfx.rect(left,chipsY,width,13)
      if editor.linear and not color then
        uiInk("line_control")
        for j=3,width-6,8 do gfx.line(left+j,chipsY+11,left+j+4,chipsY+2,1) end
      end
    end
    chip(x,columns-2,a,values)
    chip(x+columns,columns-2,b,rgb)
    row(x,chipsY+14,columns,"Original",false,"context",16)
    row(x+columns,chipsY+14,columns,"Current",false,"context",16)
    row(x,chipsY+30,w-20,status,false,"context",16,nil,detail~="" and status.." / "..detail or status)
    row(x,chipsY+46,w-20,editor.validation or (detail~="" and detail or label),false,"context",16,nil,label)
    local rgbY=chipsY+62
    local btnY=rgbY+22
    local slot=(w-12)/3
    for j=1,3 do
      local channel=("RGB"):sub(j,j)
      if row(6+(j-1)*slot,rgbY,slot,("%s %.6g"):format(channel,rgb[j]),false,"field",20,nil,
          ("%s %s = %.17g"):format(label,channel,rgb[j])) then
        form.numbers(title.." "..channel,channel,{rgb[j]},function(values)
          local draft={rgb[1],rgb[2],rgb[3]}
          draft[j]=values[1]
          setDraft(draft)
          if not editor.validation then seedEditor(editor,draft) end
        end)
      end
    end
    local rgbEdit=row(6,btnY,slot,"RGB...",false,"field",20,nil,"Enter precise RGB values")
    local accept=row(6+slot,btnY,slot,"Apply",editor.draft~=nil,"field",20,nil,"Apply color once")
    local cancel=row(6+2*slot,btnY,slot,"Cancel",false,"field",20,nil,"Discard color draft")
    if rgbEdit then
      form.numbers(title.." RGB","Red,Green,Blue",rgb,function(draft)
        setDraft(draft)
        if not editor.validation then seedEditor(editor,draft) end
      end)
    end
    if cancel then colorEditor=nil
    elseif (accept or key==13) and not editor.validation then
      colorEditor=nil
      if editor.draft then apply(editor.draft,editor) end
    end
  end
  local Vec={}
  function Vec.context()
    return colorContext()
  end
  function Vec.current(scope)
    return scope.revision~=nil and currentNumeric(scope) and mayEdit() and
      read()==scope.original and scope.cursor==r.GetCursorPosition() and
      (not r.GetPlayStateEx or (r.GetPlayStateEx(scope.project)&5)==0)
  end
  function Vec.inspect(entry,start,spec)
    local list,seen={},{}
    local bound,keyed,legacy=0,0,0
    local safe=true
    for j=1,spec.arity do
      local d=entry.def.values[start+j]
      local c=d and entry.params[d.key]
      if not c or not d.vector_curve then return {},0,0,0,false end
      local value=video.eval(c,pos,d.hold)
      local idx,env,at,count,point
      local linked=c.bridge~="-"
      if c.target or not (math.abs(value)<math.huge) then safe=false end
      if linked then
        bound=bound+1
        idx=link(c)
        env=bridgeEnvelope(idx,false)
        if seen[c.bridge] or not activeBridge(idx,env) or not r.CountAutomationItems or
            r.CountAutomationItems(env)~=0 then safe=false
        else
          seen[c.bridge]=true
          count=r.CountEnvelopePoints(env)
          if count<1 then safe=false end
          local atIndex
          atIndex,at=nativeAt(env)
          if at then
            keyed=keyed+1
            point={getNativePoint(env,atIndex)}
            point.index=atIndex
            if not point[1] or point[2]==nil or point[3]==nil or point[4]==nil then safe=false end
          end
          local evaluated=evaluateBridge(env,d)
          if evaluated~=nil then value=evaluated else safe=false end
        end
      elseif #c.keys>0 then legacy=legacy+1 end
      if not (math.abs(value)<math.huge) or value<d.low or value>d.high then safe=false end
      list[j]={param=d,curve=c,value=value,bound=linked,env=env,here=not not at,count=count,point=point}
    end
    return list,bound,keyed,legacy,safe
  end
  function Vec.journal(scope,label)
    local project=scope.project
    local object,kind,getChunk,setChunk
    if item then object,kind,getChunk,setChunk=item,"ITEM",r.GetItemStateChunk,r.SetItemStateChunk
    else object,kind,getChunk,setChunk=track,"TRACK",r.GetTrackStateChunk,r.SetTrackStateChunk end
    local before=original
    local compensations={}
    return {
      compensate=function(fn) compensations[#compensations+1]=fn end,
      snapshot=function()
        if not getChunk or not setChunk or not Vec.current(scope) then return end
        local valid,chunk=getChunk(object,"",false)
        if not valid or type(chunk)~="string" or #chunk>2*1024*1024 or
            not chunk:match("^<"..kind.."[%s{]") or not chunk:match("[\r\n]>[\r\n]*$") then return end
        return chunk
      end,
      begin=function() r.Undo_BeginBlock2(project) end,
      restore=function(chunk)
        local function matches()
          local valid,restored=getChunk(object,"",false)
          return valid and fixedVector.sameOwnerChunk(chunk,restored,kind)
        end
        -- REAPER can rewrite unrelated owner details during Set*StateChunk
        -- (even on no-op errors). Roll back narrow operations first and audit
        -- the entire owner before falling back to the full snapshot.
        if not matches() then
          for i=#compensations,1,-1 do pcall(compensations[i]) end
          if not matches() then
            assert(setChunk(object,chunk,false),"Could not restore native vector owner")
            assert(matches(),"Restored vector owner does not match the snapshot")
          end
        end
        original=before
        bridgeIndex=nil
      end,
      finish=function(success)
        r.Undo_EndBlock2(project,success and ("ReaMier: "..label) or "",success and -1 or 0)
        if item then r.UpdateItemInProject(item) end
        r.UpdateArrange()
      end,
    }
  end
  function Vec.owned(entry)
    for _,param in ipairs(entry.def.values) do
      if param.vector_curve and entry.params[param.key].bridge~="-" then return true end
    end
    return false
  end
  function Vec.removeEffect(entry,index,scope)
    if not Vec.current(scope) then return end
    local curves={}
    for _,c in pairs(entry.params) do
      if c.bridge~="-" then
        local n=link(c)
        if not n then r.ShowMessageBox("Resolve the missing component receiver before removing this effect.","Fixed vector",0) return end
        curves[#curves+1]=c
      end
    end
    local ok,msg=fixedVector.atomic(Vec.journal(scope,"Remove "..entry.def.name),function()
      for _,c in ipairs(curves) do
        local n=assert(link(c),"Component receiver changed")
        assert(nativeFX("Delete",n),"Could not delete component receiver")
        bridgeIndex=nil
      end
      table.remove(stack,index)
      save()
    end)
    if not ok then r.ShowMessageBox(msg,"Fixed vector",0) end
  end
  function Vec.act(entry,start,spec,scope,clock,values)
    if not Vec.current(scope) then return false end
    local list,bound,keyed,legacy,safe=Vec.inspect(entry,start,spec)
    if values and #values~=spec.arity then return false end
    local changed=false
    for j,c in ipairs(list) do
      local v=values and values[j] or c.value
      if type(v)~="number" or not (math.abs(v)<math.huge) or v<c.param.low or v>c.param.high then return false end
      c.next=v
      changed=changed or c.next~=c.value
    end
    if not clock and legacy>0 then safe=false end
    local route=fixedVector.route(spec.arity,bound,keyed,clock,changed,safe)
    if route==0 or route==1 then return false end
    if route==2 then
      change("Set "..spec.label,function()
        for _,c in ipairs(list) do c.curve.base=c.next end
      end)
      return true
    end
    if item and (rate<=0 or pos<0 or pos>r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate) then return false end
    -- Validate every legacy point before allocating the first receiver.
    if route==3 then
      for _,c in ipairs(list) do
        if not c.bound then
          local prior
          for _,k in ipairs(c.curve.keys) do
            if not (math.abs(k[1])<math.huge) or (prior and k[1]<=prior) or
                not (k[2]>=c.param.low and k[2]<=c.param.high) then return false end
            prior=k[1]
          end
        end
      end
    end
    local label=(route==4 and "Remove "..spec.label.." key" or route==3 and "Key "..spec.label or "Set "..spec.label)
    local function stable(c)
      local idx=link(c.curve)
      local env=bridgeEnvelope(idx,false)
      assert(env==c.env and activeBridge(idx,env) and r.CountAutomationItems(env)==0 and
        r.CountEnvelopePoints(env)==c.count,"Native vector envelope changed")
      return idx,env
    end
    local function verifyPoint(env,point,expectCount,value,shape,tension,selected)
      r.Envelope_SortPoints(env)
      local n,found=nativeAt(env)
      local t,v,sh,tn,sel=getNativePoint(env,n)
      assert(found and t and math.abs(t-point)<=1e-9 and v and math.abs(v-value)<=1e-9 and
        sh==shape and tn==tension and sel==selected and r.CountEnvelopePoints(env)==expectCount,
        "Vector key did not round-trip")
    end
    local transaction=Vec.journal(scope,label)
    local operations={
      remove=function(c)
        local idx,env=stable(c)
        local point=assert(c.point)
        if c.count==1 then
          assert(nativeFX("Delete",idx),"Could not remove final vector receiver")
          bridgeIndex=nil
          c.curve.bridge,c.curve.keys,c.curve.base,c.curve.vector_range="-",{},c.value,nil
        else
          assert(r.DeleteEnvelopePointEx(env,-1,point.index),"Could not remove vector key")
          r.Envelope_SortPoints(env)
          local _,found=nativeAt(env)
          assert(not found and r.CountEnvelopePoints(env)==c.count-1,"Vector key deletion did not round-trip")
        end
      end,
      upsert=function(c,value)
        local _,env=stable(c)
        local mode=r.GetEnvelopeScalingMode(env)
        local native=r.ScaleToEnvelopeMode(mode,normalize(c.param,value))
        local point=c.point
        transaction.compensate(function()
          bridgeIndex=nil
          local current=assert(bridgeEnvelope(link(c.curve),false),"Could not find staged vector envelope")
          local n,found=nativeAt(current)
          if point then
            assert(found and r.SetEnvelopePoint(current,n,point[1],point[2],point[3],point[4],point[5],true),"Could not restore vector key")
          elseif found then
            assert(r.DeleteEnvelopePointEx(current,-1,n),"Could not remove inserted vector key")
          end
          r.Envelope_SortPoints(current)
        end)
        if point then
          assert(r.SetEnvelopePoint(env,point.index,nil,native,nil,nil,nil,true),"Could not update vector key")
          verifyPoint(env,point[1],c.count,native,point[3],point[4],point[5])
        else
          local shape=c.param.hold and 1 or 0
          assert(r.InsertEnvelopePoint(env,pos,native,shape,0,false,true),"Could not insert vector key")
          verifyPoint(env,pos,c.count+1,native,shape,0,false)
        end
      end,
      create=function(c)
        local staged={keys={}}
        for n,k in ipairs(c.curve.keys) do staged.keys[n]={k[1],k[2]} end
        video.put(staged,pos,c.value)
        prepareNative(entry,c.param,c.curve,staged.keys,c.value,true,function(guid)
          transaction.compensate(function()
            bridgeIndex=nil
            local index=link({bridge=guid})
            if index then
              assert(nativeFX("Delete",index),"Could not remove staged vector receiver")
              bridgeIndex=nil
            end
          end)
        end)
      end,
      publish=save,
    }
    for name,operation in pairs(operations) do transaction[name]=operation end
    local ok,msg=fixedVector.transact(route,list,transaction)
    if not ok then r.ShowMessageBox(msg,"Fixed vector",0) end
    return ok
  end
  function Vec.key(entry,start,spec,x,y,list,bound,keyed,safe)
    local title=spec.label
    local hint=not safe and ("Unavailable: check "..title.." components in Arrange") or
      (keyed==spec.arity and ("Remove "..title.." key at cursor") or ("Key "..title.." at cursor"))..
      (" (%d/%d here, %d native)"):format(keyed,spec.arity,bound)
    local pressed=row(x,y,24,"",keyed==spec.arity,not safe and "disabled" or nil,paramHeight,"stopwatch",hint)
    if pressed and safe then
      colorEditor=nil
      cancelColorPick()
      Vec.act(entry,start,spec,Vec.context(),true)
      return true
    end
    return false
  end
  function Vec.xy(e,p,spec,y,key)
    local list,bound,keyed,legacy,safe=Vec.inspect(e.index,p,spec)
    local expanded=colorExpanded[key]~=false
    local editable=safe and legacy==0 and (bound==0 or bound==spec.arity)
    local open=row(0,y,22,"",false,nil,paramHeight,expanded and "down" or "right","Show separate X and Y controls")
    local label=row(22,y,w-116,spec.label,false,nil,paramHeight,nil,"Show separate X and Y controls")
    if open or label then expanded=not expanded colorExpanded[key]=expanded end
    if Vec.key(e.index,p,spec,w-96,y,list,bound,keyed,safe) then return expanded,true end
    local text=list[1] and list[2] and ("%.3g, %.3g"):format(list[1].value,list[2].value) or "XY"
    if row(w-68,y,65,text,false,editable and "field" or "disabled",paramHeight,nil,
        editable and "Edit both coordinates together" or "Complete the vector's component receivers with its clock") and
        editable then
      local scope=Vec.context()
      form.numbers(spec.label.." XY","X,Y",{list[1].value,list[2].value},function(values)
        Vec.act(e.index,p,spec,scope,false,values)
      end,nil,nil,.1)
      return expanded,true
    end
    return expanded,false
  end
  local function drawColor(e,p,title,key,expanded,color,spec,sceneLinear)
    local i=e.index
    local values,minimum,maximum={},{},{}
    local animated=false
    for j=1,3 do
      local k=p+j-1
      local d=e.point.values[k+1]
      local curve=i.params[d.key]
      values[j],minimum[j],maximum[j]=fx("GetParam",i,k)
      local linkIndex=curve.bridge~="-" and link(curve)
      if linkIndex then
        local env=bridgeEnvelope(linkIndex,false)
        if activeBridge(linkIndex,env) then values[j]=evaluateBridge(env,d) or values[j] end
      end
      animated=animated or curve.bridge~="-" or #curve.keys>0 or curve.target~=nil
    end
    local group,bound,keyed,legacy,safe
    if spec then group,bound,keyed,legacy,safe=Vec.inspect(i,p,spec) end
    local editable=(spec and safe and legacy==0 and (bound==0 or bound==spec.arity)) or (not spec and not animated)
    local function apply(channels,context)
      if spec then return Vec.act(i,p,spec,context,false,channels) end
      -- Modal dialog and Viewer input can change the active tab or owner before
      -- we receive RGB. Never commit against the formerly selected effect.
      if animated or not currentNumeric(context) or context.cursor~=r.GetCursorPosition()
          or not mayEdit() or read()~=context.original then return end
      local changed=false
      for j=1,3 do
        local v=channels[j]
        if not v or not (math.abs(v)<math.huge) then return end
        if v~=values[j] then channels[j]=clamp(v,minimum[j],maximum[j]) end
        changed=changed or channels[j]~=values[j]
      end
      if changed then
        change("Set "..title,function()
          for j=1,3 do
            local k=p+j-1
            fx("SetParam",i,k,channels[j])
            fx("EndParamEdit",i,k)
          end
        end)
      end
    end
    local picking=colorPick and colorPick.key==key
    if picking then
      pickedSeen=true
      local prefix=colorPick.token.." "
      local message=r.GetExtState(section,"viewerPickReply")
      if message:sub(1,#prefix)==prefix then
        local context=colorPick
        local sample=message:sub(#prefix+1)
        if sceneLinear then sample=r.ReaMier_DecodeViewerSample and r.ReaMier_DecodeViewerSample(sample) or "" end
        local channels=sampledRGB(sample)
        cancelColorPick()
        if channels then apply(channels,context) end
        picking=false
      end
    end
    local swatch,eye=w-79,w-37
    if color then
      uiInk("surface_panel",nil,color,false)
      gfx.rect(0,y,w,paramHeight)
    end
    local expandTip=animated and "Expand RGB components and their existing keyframes" or "Expand RGB components"
    local fold=row(0,y,22,"",false,nil,paramHeight,expanded and "down" or "right",expandTip)
    local name=row(22,y,swatch-22-(spec and 24 or 0),title..(animated and "  [Keys]" or ""),false,nil,paramHeight,nil,expandTip)
    if spec and Vec.key(i,p,spec,swatch-24,y,group,bound,keyed,safe) then return expanded,0,true end
    if fold or name then colorEditor=nil colorExpanded[key]=not expanded return not expanded,0 end
    local editing=colorEditor and colorEditor.key==key
    local swatchPress=row(swatch,y,39,"",editing,"field",paramHeight,nil,
      not editable and expandTip or "Open the seeded color editor")
    uiInk("line_control") gfx.rect(swatch+3,y+2,33,paramHeight-4)
    gfx.set(clamp(values[1],0,1),clamp(values[2],0,1),clamp(values[3],0,1),1)
    gfx.rect(swatch+4,y+3,31,paramHeight-6)
    if swatchPress then
      if not editable then colorEditor=nil colorExpanded[key]=not expanded return not expanded,0 end
      cancelColorPick()
      if editing then colorEditor=nil
      else
        local context=spec and Vec.context() or colorContext()
        context.key,context.h,context.linear=key,0,sceneLinear
        seedEditor(context,values)
        colorEditor=context
      end
    end
    local canPick=editable and r.ReaMier_BeginViewerPick and r.genGuid and (not sceneLinear or r.ReaMier_DecodeViewerSample)
    local tip=not editable and "Use each animated RGB channel separately" or
      (picking and "Click a pixel in the ReaMier Viewer, or click again to cancel" or "Sample from the active ReaMier Viewer")
    if row(eye,y,32,"",picking,not canPick and "disabled" or nil,paramHeight,"pipette",tip) and canPick then
      colorEditor=nil
      cancelColorPick()
      if not picking then
        local context=spec and Vec.context() or colorContext()
        local token=r.genGuid("")
        if context.revision~=nil and r.ReaMier_BeginViewerPick(context.project,token) then
          context.token,context.key=token,key
          colorPick=context pickedSeen=true
        else
          r.ShowMessageBox("Open the ReaMier Viewer on the active project, pause playback and turn off Viewer Lock.","Viewer eyedropper",0)
        end
      end
    end
    if colorEditor and colorEditor.key==key then
      local active=colorEditor
      drawColorEditor(y+paramHeight,title,colorEditor,values,minimum,maximum,apply)
      return expanded,colorEditorHeight,spec and active~=colorEditor
    end
    return expanded,0
  end
  local function drawRamp(e,y)
    local i=e.index
    local project,revision=editScope()
    local data=i.ramp
    if rampUI.owner~=target or rampUI.project~=project then
      rampUI.owner,rampUI.project,rampUI.states=target,project,{}
    end
    local state=rampUI.states[e.key]
    if not state then
      state={}
      rampUI.states[e.key]=state
    end
    local function warn(message) state.warning=message end
    local function sample(shape,count,at)
      if not r.ReaMier_RampPreview then return "" end
      local packed=i.def.plugin.." "..rampEditor.packet(shape,pos,rampModel)
      return r.ReaMier_RampPreview(project,packed,count,at) or ""
    end
    if not data then
      if y>=76 and row(12,y,w-24,"Use Color Ramp editor",false,"field",24,nil,
          "Convert normalized stops explicitly; existing projects are not migrated automatically.") then
        local authored
        for _,record in ipairs(video.decode(original,definitions,pos)) do
          if record.id==i.id then authored=record break end
        end
        local upgraded,message=rampEditor.upgrade(authored or i,function(key)
          for j,d in ipairs(i.def.values) do
            if d.key==key then return (fx("GetParam",i,j-1)) end
          end
        end,r.genGuid,rampModel)
        if upgraded and sample(upgraded,1,.5)=="" then
          upgraded,message=nil,"Install a matching native extension before changing the ramp format."
        end
        if upgraded then
          change("Use Color Ramp editor",function() i.ramp,i.stops=upgraded,nil end)
          data=upgraded
          state.warning=nil
        else warn(message) end
      end
      if not data then
        if state.warning then
          if y+24>=76 then row(12,y+24,w-24,state.warning,false,"context",24,nil,state.warning) end
          return y+50,false
        end
        return y+26,false
      end
      y=y+26
    end
    local point,index=rampModel.find(data,state.selected)
    if not point then point,index=data.points[1],1 state.selected=point.id end
    local selected=point.id
    local endpoint=index==1 or index==#data.points
    local at,rgb=rampModel.at(point,pos)
    local scope=colorContext()
    local function stage(candidate,name)
      if not currentNumeric(scope) or scope.cursor~=r.GetCursorPosition() then
        warn("The selected owner or edit cursor changed. Retry the edit.")
        return false
      end
      local ok,message=rampModel.validate(candidate)
      if not ok then warn(message) return false end
      if not change(name,function() i.ramp=candidate end) then
        warn("Selection or effects changed. Retry the edit.")
        return false
      end
      data=candidate
      state.warning=nil
      return true
    end
    local function track(kind,value,keyAction)
      local actual=kind=="x" and at or rgb
      if not keyAction and rampModel.same(actual,value) then return end
      local ok=pcall(function()
        if keyAction or #point[kind.."Keys"]>0 then assertLocalTime() end
      end)
      if not ok then warn("Place the edit cursor inside the item to change a key.") return end
      local candidate=rampModel.copy(data)
      local nextPoint=rampModel.find(candidate,selected)
      if kind=="x" then value=math.floor(value+.5) end
      if not rampModel.change(nextPoint,kind,pos,value,keyAction) then warn("64 keys per track maximum") return end
      return stage(candidate,kind=="x" and "Edit ramp position" or "Edit ramp color")
    end
    local left,width,height=16,w-32,26
    local draft
    if rampUI.drag and rampUI.drag.id==i.id then
      local f=rampUI.drag
      local flags=gfx.getchar(65537)
      local blurred=flags>0 and flags&1~=0 and flags&6~=6
      if not currentNumeric(f) or f.y~=y or f.width~=width or selected~=f.selected or middle or rightClick or
          blurred or f.cursor~=r.GetCursorPosition() or y+height+8<76 or y>=h then
        rampUI.drag=nil
      else
        rampUI.seen=true
        if math.abs(gfx.mouse_x-f.press)>=3 then f.moved=true end
        if f.moved then
          local x=math.floor(at+(gfx.mouse_x-f.press)*rampModel.unit/width+.5)
          draft=rampModel.copy(data)
          local ok=rampModel.change(rampModel.find(draft,selected),"x",pos,x,false)
          if not ok or not rampModel.validate(draft) then draft=nil end
          if not down then
            if draft then track("x",x,false)
            else warn("Position tracks would cross or collide, or a track limit would be exceeded.") end
          end
        end
        if not down then rampUI.drag=nil end
      end
    end
    if click and not rampUI.drag and not numeric and not searchFocus and
        gfx.mouse_x>=left-5 and gfx.mouse_x<left+width+6 and
        gfx.mouse_y>=math.max(76,y) and gfx.mouse_y<math.min(y+height+9,h) then
      local nearest=rampEditor.nearest(data,gfx.mouse_x-left,width,pos,selected,rampModel)
      if nearest then
        state.selected=nearest.id
        if colorEditor and colorEditor.which==e.key..":ramp" then colorEditor=nil end
        local _,n=rampModel.find(data,nearest.id)
        if n>1 and n<#data.points then
          local f=colorContext()
          f.id,f.selected,f.y,f.width,f.press=i.id,nearest.id,y,width,gfx.mouse_x
          rampUI.drag,rampUI.seen=f,true
        end
      elseif gfx.mouse_y<y+height then
        local x=math.floor(clamp((gfx.mouse_x-left)/width,0,1)*rampModel.unit+.5)
        local val=sample(data,1,x/rampModel.unit)
        local a,b,c=val:match("^RGB (%S+) (%S+) (%S+)$")
        local color={tonumber(a),tonumber(b),tonumber(c)}
        if not color[1] or not color[2] or not color[3] then
          warn("Native ramp preview unavailable. No point was added.")
        elseif #data.points>=rampModel.maxPoints then warn("64 points maximum")
        else
          local n=2
          while n<#data.points and rampModel.at(data.points[n],pos)<x do n=n+1 end
          local candidate=rampModel.copy(data)
          local added=rampModel.point(r.genGuid(""),x,color)
          -- A held segment stays held when it is split. Curved segments may
          -- change shape on insertion; the new point starts on the curve.
          if candidate.points[n-1].basis==1 then added.basis=1 end
          table.insert(candidate.points,n,added)
          if stage(candidate,"Add ramp point") then
            state.selected=added.id
            if colorEditor and colorEditor.which==e.key..":ramp" then colorEditor=nil end
          end
        end
      end
    end
    if y+height+9>=76 and y<h then
      local shown=draft or data
      local packet=i.def.plugin.." "..rampEditor.packet(shown,pos,rampModel)
      local count=math.max(2,math.min(512,math.floor(width)))
      local tag=packet.."|"..count.."|"..tostring(revision)
      if state.previewTag~=tag then
        local result=r.ReaMier_RampPreview and r.ReaMier_RampPreview(project,packet,count,0) or ""
        state.preview=type(result)=="string" and #result==6*count and result or ""
        state.previewTag=tag
      end
      rampEditor.paint(gfx,left,y,width,height,76,h,state.preview,shown,pos,state.selected,rampModel,uiInk)
    end
    y=y+37
    if y>=76 then
      local modeLabel=({"RGB","OKLCH"})[data.mode+1]
      local split=(w-24)*.54
      if row(12,y,split,"Space: "..modeLabel,false,"choice",24,nil,"Spatial color interpolation; time keys remain linear RGB.") then
        gfx.x,gfx.y=12,y+24
        local picked=gfx.showmenu((data.mode==0 and "!" or "").."RGB|"..(data.mode==1 and "!" or "").."OKLCH")
        if picked>0 and picked-1~=data.mode then
          local c=rampModel.copy(data)
          c.mode=picked-1
          if sample(c,1,.5)=="" then warn("Color interpolation is unavailable for the active working profile.")
          else stage(c,"Change ramp interpolation space") end
        end
      end
      if row(12+split,y,w-24-split,"Remove point",false,endpoint and "disabled" or "field",24,nil,
          endpoint and "Endpoint positions are fixed" or "Remove selected point and its two tracks") and not endpoint then
        local c=rampModel.copy(data)
        table.remove(c.points,index)
        if stage(c,"Remove ramp point") then
          state.selected=c.points[index-1].id
          if colorEditor and colorEditor.which==e.key..":ramp" then colorEditor=nil end
        end
      end
    end
    y=y+24
    if y>=76 then
      row(12,y,75,"Position",false,"context",24,nil,"Normalized position. Endpoints cannot move.")
      if endpoint then row(87,y,w-125,("%.5g"):format(at/rampModel.unit),false,"disabled")
      else
        numericField(87,y,w-125,e.key..":ramp:x:"..selected,at/rampModel.unit,0,1,nil,
          function(v) track("x",v*rampModel.unit,false) end,nil,nil,nil,nil,24)
      end
      local here=rampModel.key(point.xKeys,pos)~=nil
      if row(w-36,y,24,"",here,endpoint and "disabled" or "key",24,"key",
          here and "Remove Position key at cursor" or "Set Position key at cursor") and not endpoint then track("x",at,true) end
    end
    y=y+24
    local which=e.key..":ramp"
    local open=colorEditor and colorEditor.which==which and colorEditor.point==selected
    if y>=76 then
      if row(12,y,w-50,open and "Point Color" or "Point Color…",false,"choice",24,nil,
          "Edit the selected point’s grouped normalized RGB") then
        if open then colorEditor=nil
        else
          colorEditor=colorContext()
          colorEditor.which,colorEditor.point,colorEditor.h=which,selected,0
          seedEditor(colorEditor,rgb)
        end
      end
      if y+20<h then
        gfx.set(rgb[1],rgb[2],rgb[3],1)
        gfx.rect(w-87,y+6,25,12)
      end
      local here=rampModel.key(point.rgbKeys,pos)~=nil
      if row(w-36,y,24,"",here,"key",24,"key",
          here and "Remove Color key at cursor" or "Set Color key at cursor") then track("rgb",rgb,true) end
    end
    y=y+24
    if colorEditor and colorEditor.which==which and colorEditor.point==selected then
      drawColorEditor(y,"Ramp Point",colorEditor,rgb,{0,0,0},{1,1,1},function(c,context)
        if currentNumeric(context) and context.cursor==r.GetCursorPosition() and state.selected==selected then track("rgb",c,false) end
      end)
      y=y+colorEditorHeight
    end
    if y>=76 then
      local last=index==#data.points
      local basis=point.basis==0 and "Linear" or point.basis==1 and "Hold" or point.u==0 and point.v==rampModel.unit and "Smooth" or "Bézier"
      if row(12,y,w-24,last and "Interpolation: end" or "Interpolation: "..basis,false,last and "disabled" or "choice",
          24,nil,"The selected point sets interpolation to the next point.") and not last then
        gfx.x,gfx.y=12,y+24
        local pick=gfx.showmenu("Linear|Hold|Smooth|Bézier handles…")
        if pick>0 then
          local c=rampModel.copy(data)
          local q=rampModel.find(c,selected)
          if pick==4 then
            form.numbers("Outgoing Bézier","First Y handle,Second Y handle",{q.u/rampModel.unit,q.v/rampModel.unit},function(v)
              if v[1]>v[2] then return "First handle must not exceed second" end
              q.basis,q.u,q.v=2,math.floor(v[1]*rampModel.unit+.5),math.floor(v[2]*rampModel.unit+.5)
              if q.basis~=point.basis or q.u~=point.u or q.v~=point.v then stage(c,"Edit ramp interpolation") end
            end,0,1)
          else
            q.basis=pick==1 and 0 or pick==2 and 1 or 2
            if pick==3 then q.u,q.v=0,rampModel.unit end
          end
          if q.basis~=point.basis or q.u~=point.u or q.v~=point.v then stage(c,"Edit ramp interpolation") end
        end
      end
    end
    y=y+24
    local message=state.warning or (state.preview=="" and "Native preview unavailable" or "Preview: sRGB reference")
    if y>=76 then row(12,y,w-24,message,false,"context",21,nil,message) end
    return y+24,true
  end
  local function drawRampDirections(entry,y)
    if y<76 or y>=h then return end
    local curve=entry.params.angle_deg
    if not curve or entry.def.values[1].key~="angle_deg" then return end
    local current=fx("GetParam",entry,0)
    local function canvasSize()
      return rampDirections.canvas(r.ReaMier_GetCompositionSize and r.ReaMier_GetCompositionSize(frame.project))
    end
    local width,height=canvasSize()
    local editable=curve.bridge=="-" and not curve.target and
      (#curve.keys==0 or not item or (rate>0 and pos>=0 and pos<=r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate))
    local left,pitch=72,math.min(43,(w-84)//4)
    row(12,y,60,"Direction",false,"context",24,nil,
      "Four directions. Click the same arrow again to reverse it. Diagonals use the render aspect.")
    for n,button in ipairs(rampDirections.buttons) do
      local left=left+(n-1)*pitch
      local candidate,selected,direction,opposite=rampDirections.choice(button,current,width,height)
      local available=editable and candidate~=nil
      local tip=direction and (direction.." ("..("%.3g°"):format(candidate).."). Click again for "..opposite:lower()..".")
        or button.name..": Composition render size unavailable."
      if not editable then tip=tip.." Angle is not editable at this time." end
      local pick=row(left,y,pitch,"",selected,not available and "disabled" or selected and "tone-tab" or "field",24,nil,tip)
      uiInk(not available and "text_disabled" or selected and "accent_action" or "text_primary",
        available and (selected and uiPalette.selected or
          gfx.mouse_x>=left and gfx.mouse_x<left+pitch and gfx.mouse_y>=y and gfx.mouse_y<y+24 and uiPalette.hover))
      rampDirections.draw(gfx,left+pitch*.5,y+12,button.dx,button.dy)
      if pick and available then
        if not button.angle then
          local freshW,freshH=canvasSize()
          candidate=rampDirections.choice(button,current,freshW,freshH)
        end
        if candidate and not rampDirections.same(current,candidate) then
          change("Set Gradient Ramp direction",function() fx("SetParam",entry,0,candidate) end)
        end
      end
    end
  end
  local editorUndo=edit
  local function draw(e)
    local i=e.index
    local ui=e.point and e.point.ui
    local widget=ui and ui.editor
    local parameters=math.min(fx("GetNumParams",i),e.params)
    local rampDirection=e.private and i.def.plugin=="reamier.gradient_ramp"
    local directionMatch=rampDirection and filter~="" and labelMatches("Direction")
    local rampMatch=e.private and i.ramp and filter~="" and
      (labelMatches("Color Ramp") or labelMatches("Point Color") or labelMatches("Position") or labelMatches("Interpolation"))
    local filteredLabels
    if filter~="" then
      filteredLabels={}
      for p=0,parameters-1 do
        local _,label=fx("GetParamName",i,p,"")
        if searchRowVisible(parameterActive(e,p,widget),true,label and labelMatches(label)) then
          filteredLabels[p]=label
        end
      end
      local colorMatch=false
      if e.private and ui and ui.colors then
        for j,title in pairs(ui.colors) do
          if labelMatches(title) and visibleColor(e,j-1,widget) then colorMatch=true break end
        end
      end
      if not directionMatch and not rampMatch and not colorMatch and not next(filteredLabels) then return end
    end
    local color=labelColor(e)
    local edit=e.private and change or edit
    local enabled=fx("GetEnabled",i)
    if e.private then
      local n=e.order
      if y>=76 then
        local bypass,more=header(e,enabled)
        if bypass then
          clearGuide()
          edit("Toggle FX",function() i.enabled=not enabled end)
        end
        if more then
          gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
          local audio=e.point and e.point.editor=="audio"
          local vectorMenu=Vec.owned(i) and Vec.context() or nil
          local pick=gfx.showmenu("Duplicate|Remove|Move up|Move down|Copy values|Paste values"..
            (audio and "|Bake audio" or "").."|Label color...")
          if pick>0 and not mayEdit() then return true end
          if pick==(audio and 8 or 7) then chooseLabel(e)
          elseif pick==5 then
            local ok,result=pcall(snapshotValues,i,n,e.title)
            if ok then clipboard=result else r.ShowMessageBox(tostring(result),"Effect Controls",0) end
          elseif pick==1 then
            -- This operation owns its transaction and final stack write.
            if not vectorMenu or Vec.current(vectorMenu) then
              editorUndo("Duplicate "..e.title,function() duplicateEffect(i,n) end)
            end
            return true
          elseif pick==2 and vectorMenu then
            Vec.removeEffect(i,n,vectorMenu)
            return true
          elseif pick==7 and audio then
            bakeAudioSafe(i)
            return true
          elseif pick>0 then
            edit("Edit "..e.title,function()
              if pick==2 then
                table.remove(stack,n)
                save()
                for _,c in pairs(i.params) do deleteOwnedCurve(c) end
              elseif pick==3 and n>1 then stack[n],stack[n-1]=stack[n-1],i
              elseif pick==4 and n<#stack then stack[n],stack[n+1]=stack[n+1],i
              elseif pick==6 then
                assert(clipboard and clipboard.kind==e.title and #clipboard==e.params,"Copy from the same effect type and band count")
                -- The modern editor has independent keys, not clipboard
                -- value snapshots. Do not change shape format through paste.
                assert(not i.ramp and not clipboard.ramp,"Use Duplicate to carry a Color Ramp and its keys")
                i.caption=clipboard.caption
                i.path=clipboard.path
                i.stops,i.grid,i.weights,i.ghosts=clipboard.stops,clipboard.grid,clipboard.weights,clipboard.ghosts
                if i.tones or clipboard.tones then
                  local wasTone=i.tones~=nil
                  i.tones=clipboard.tones
                  if wasTone~=(i.tones~=nil) then i.frames=nil end
                end
                for j,v in ipairs(clipboard) do
                  fx("SetParam",i,j-1,v)
                  local c=i.params[i.def.values[j].key]
                  if #c.keys==0 and clipboard.targets then c.target=clipboard.targets[j] end
                end
              end
            end)
            return true
          end
        end
      end
    elseif y>=76 then
      local bypass,more,grip=header(e,enabled)
      if grip then drag={target=target,epoch=frame.epoch,revision=frame.revision,key=e.key,y=gfx.mouse_y} end
      if drag and not down and gfx.mouse_y>=y and gfx.mouse_y<y+paramHeight and drag.target==target and drag.revision==frame.revision then
        for _,other in ipairs(entries) do
          if other.key==drag.key and other.index~=i then
            edit("Move FX",function() fx(take and "CopyToTake" or "CopyToTrack",other.index,target,i,true) end)
            drag=nil
            return true
          end
        end
      end
      if bypass then edit("Toggle FX",function() fx("SetEnabled",i,not enabled) end) end
      if more then
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local audio=e.point and e.point.editor=="audio"
        local pick=gfx.showmenu("Open|Duplicate|Remove|Move up|Move down|Copy values|Paste values"..
          (audio and "|Bake audio (replace bands in time selection)" or "").."|Label color...")
        if pick>0 and not mayEdit() then return true end
        if pick==(audio and 9 or 8) then chooseLabel(e) pick=0 end
        if audio and pick==8 then bakeAudioSafe(i) return true end
        if pick==6 then
          clipboard={kind=e.title}
          for n=1,e.params do clipboard[n]=fx("GetParam",i,n-1) end
        elseif pick==7 then
          if clipboard and clipboard.kind==e.title then
            edit("Paste values",function()
              for n,val in ipairs(clipboard) do fx("SetParam",i,n-1,val) fx("EndParamEdit",i,n-1) end
            end)
          else r.ShowMessageBox("Copy values from the same effect type first","Effect Controls",0) end
        end
        if pick==2 and e.title=="Time Remap" then return end
        if pick==1 then fx("Show",i,3)
        elseif pick==3 then edit("Remove FX",function() if fx("Delete",i) then ext(target,"P_EXT:ReaMier.timeRemap","",true) end end) return true
        elseif pick==2 or pick==4 or pick==5 then
          local dest=pick==2 and i+1 or pick==4 and i-1 or i+1
          if dest>=0 and (pick==2 or dest<count) then
            edit("Arrange FX",function() fx(take and "CopyToTake" or "CopyToTrack",i,target,dest,pick~=2) end)
          end
          return true
        end
      end
    end
    y=y+paramHeight+1
    if folded[e.key] and filter=="" then return end
    if e.private and filter=="" and (i.path or i.grid or i.stops or i.tones or i.weights or i.ghosts) then
      if y>=76 and row(12,y,w-24,video.shapeKey(i,pos) and "- Shape key" or "+ Shape key") then
        edit("Toggle shape key",function() video.toggleShape(i,pos) end)
      end
      y=y+25
    end
    local name=e.point and e.point.name
    if e.private and i.def.group=="Time" and filter=="" then
      local options={"Previous stage","Stack input"}
      local active=i.upstream=="@input" and 2 or 1
      for j=1,e.order-1 do
        options[#options+1]=j.."  "..stack[j].def.name
        if stack[j].id==i.upstream then active=#options end
      end
      local cross=i.upstream and i.upstream:match("^@node:")
      local title=cross and ("Other stage "..i.upstream:sub(7)) or options[active]
      if y>=76 and row(12,y,w-24,"Time reference  /  "..title,true) then
        local first=#options+1
        local names,refs=siblingStages(r,track,definitions)
        for j,label in ipairs(names) do
          options[#options+1]=label
          if refs[j]==i.upstream then options[#options]="!"..label end
        end
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local pick=gfx.showmenu(table.concat(options,"|"))
        if pick>0 and (cross or pick~=active) then
          edit("Choose temporal input",function()
            i.upstream=pick>=first and refs[pick-first+1] or pick==2 and "@input" or pick>2 and stack[pick-2].id or nil
          end)
          return true
        end
      end
      y=y+25
    end
    local mode=e.private and e.point.viewer and e.point.viewer.overlay
    if mode and filter=="" and enabled then
      for _,mode in ipairs(mode==2 and {2,4} or {mode}) do
        local selected=overlay and overlay.id==i.id and overlay.mode==mode
        local label=({"Alpha","Clipping","Alpha edges","Peak RGB histogram (sampled)","Motion vectors","Effect guide"})[mode]
        if y>=76 and row(12,y,w-24,(selected and "Hide " or "Show ")..label.." / Vulkan Viewer",selected) then
          clearOverlay()
          if not selected then
            local id=take and select(2,ext(target,"GUID","",false)) or r.GetTrackGUID(track)
            assert(id and id~="","Missing effect owner")
            overlay={target=target,project=r.EnumProjects(-1,""),id=i.id,mode=mode}
            r.SetExtState(section,"overlay",mode.." "..id.."|"..i.id,false)
          end
        end
        y=y+25
      end
    end
    if ui and ui.pads and filter=="" and w>=170 then
      for _,pad in ipairs(ui.pads) do
        local a,b=e.point.values[pad.x],e.point.values[pad.y]
        local pw,ph=w-24,112
        local editable=not e.private or (i.params[a.key].bridge=="-" and i.params[b.key].bridge=="-")
        if y>=76 and y<h and editable then
          row(12,y,pw,a.label.." / "..b.label)
          local top=y+25
          uiInk("surface_input")
          gfx.rect(12,top,pw,ph)
          local u=(fx("GetParam",i,pad.x-1)-a.low)/(a.high-a.low)
          local v=(fx("GetParam",i,pad.y-1)-b.low)/(b.high-b.low)
          uiInk("accent_action")
          gfx.line(12,top+v*ph,12+pw,top+v*ph)
          gfx.line(12+u*pw,top,12+u*pw,top+ph)
          gfx.circle(12+u*pw,top+v*ph,4,true)
          if click and gfx.mouse_x>=12 and gfx.mouse_x<12+pw and gfx.mouse_y>=top and gfx.mouse_y<top+ph then
            edit("Edit parameter pair",function()
              fx("SetParam",i,pad.x-1,a.low+(gfx.mouse_x-12)*(a.high-a.low)/(pw-1))
              fx("SetParam",i,pad.y-1,b.low+(gfx.mouse_y-top)*(b.high-b.low)/(ph-1))
              fx("EndParamEdit",i,pad.x-1)
              fx("EndParamEdit",i,pad.y-1)
            end)
          end
        end
        if editable then y=y+ph+30 end
      end
    end
    if ui and #ui.wheels>0 and filter=="" and w>=270 then
      local cell=(w-24)/#ui.wheels
      local radius=math.min(53,math.floor(cell*.4))
      if y>=76 and y<h then
        for j,wheel in ipairs(ui.wheels) do
          local n=wheel.index-1
          local linked=false
          for channel=1,3 do
            if e.private and i.params[e.point.values[n+channel].key].bridge~="-" then linked=true end
          end
          local cx=12+cell*(j-.5)
          row(12+cell*(j-1),y,cell,wheel.label)
          if not linked then
            wheels.draw(gfx,cx,y+radius+30,radius,fx("GetParam",i,n),fx("GetParam",i,n+1),
              fx("GetParam",i,n+2),click,function(red,green,blue)
                edit("Adjust "..wheel.label,function()
                  for ch,val in ipairs({red,green,blue}) do
                    local d=e.point.values[n+ch]
                    fx("SetParam",i,n+ch-1,clamp(val,d.low,d.high))
                    fx("EndParamEdit",i,n+ch-1)
                  end
                end)
              end,uiInk)
          end
        end
      end
      y=y+2*radius+38
    end
    if e.private and widget=="caption" and filter=="" then
      local m=i.caption
      local text,font=m and m.text or "ReaMier",m and m.font or "Arial"
      local function setCaption(nextText,nextFont)
        if m and nextText==text and nextFont==font then return end
        local ok,mask=pcall(captionMask,nativeGfx,nextText,nextFont)
        if not ok then return tostring(mask):gsub("^.-:%d+: ","") end
        if edit("Set text and font",function() i.caption=mask end) and nextFont~=font then
          form.fonts.used(r,nextFont)
        end
      end
      if y>=76 and row(12,y,w-24,m and ("Text   "..text) or "Use custom text",false,"field",24,nil,"Edit layer text") then
        form.text("Text",text,function(value) return setCaption(value,font) end)
      end
      y=y+25
      if m then
        if y>=76 and row(12,y,w-98,"Font   "..font,false,"choice",24,nil,"Search installed fonts and preview this text") then
          form.open(nil,nil,function(value) return setCaption(text,value) end,form.fonts.open(r,font,text))
        end
        if y>=76 and row(w-84,y,72,"Restore",false,nil,24,nil,"Restore timecode or number") then
          edit("Restore Readout",function() i.caption=nil end)
        end
        y=y+25
      end
    end
    if e.private and widget=="path" and filter=="" then
      local active=guide and guide.path and guide.id==i.id
      if y>=76 and row(12,y,w-24,i.path and ("Path ("..#i.path..") / Options") or "Edit custom path") then
        if not i.path then
          edit("Create closed path",function()
            local n=math.floor(fx("GetParam",i,4)+.5)
            i.path={}
            for j=1,n do
              local angle=math.pi*(2*j-1)/n
              i.path[j]={id=r.genGuid(""),math.cos(angle),math.sin(angle),0,0,0,0}
            end
          end)
        else
          local items={active and "Hide vertices" or "View vertices","Restore polygon"}
          for n in ipairs(i.path) do items[#items+1]="Vertex "..n end
          gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
          local pick=gfx.showmenu(table.concat(items,"|"))
          if pick==1 then
            clearGuide()
            if not active then
              for j=1,4 do
                if i.params[i.def.values[j].key].bridge~="-" then
                  r.ShowMessageBox("Edit automated dimensions separately before changing path vertices.","Path",0)
                  return true
                end
              end
              showGuide(i,nil,true)
            end
          elseif pick==2 then edit("Restore polygon",function() i.path=nil end)
          elseif pick>2 then
            local n=pick-2
            local v=i.path[n]
            local action=gfx.showmenu("Edit point and handles|"..(#i.path==64 and "#" or "").."Split next segment|"..
              (#i.path<=3 and "#" or "").."Remove vertex")
            if action==2 then edit("Split path segment",function() video.splitSegment(i.path,n,r.genGuid("")) end)
            elseif action==3 and #i.path>3 then edit("Remove path vertex",function() table.remove(i.path,n) end)
            elseif action==1 then
              form.numbers("Vertex "..n,"X,Y,In dx,In dy,Out dx,Out dy",v,function(nextPoint)
                nextPoint.id=v.id
                edit("Edit vertex",function() i.path[n]=nextPoint end)
              end,-16,16)
            end
          end
        end
      end
      y=y+25
    end
    if e.private and widget=="ghosts" and filter=="" then
      if y>=76 and row(12,y,w-24,i.ghosts and ("Ghosts ("..#i.ghosts..") / Options") or "Edit lens ghosts") then
        local options={"Add ghost","Restore defaults"}
        for n in ipairs(i.ghosts or {}) do options[#options+1]="Ghost "..n end
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local pick=i.ghosts and gfx.showmenu(table.concat(options,"|")) or -1
        if pick==-1 then
          edit("Customize ghosts",function()
            i.ghosts={}
            for n=1,5 do i.ghosts[n]={id=r.genGuid(""),axis=.4*n,radius=.06*n,gain=.18,r=1,g=1,b=1} end
          end)
        elseif pick==2 then edit("Restore ghosts",function() i.ghosts=nil end)
        elseif pick>0 then
          local n=pick==1 and #i.ghosts+1 or pick-2
          if n>64 then return end
          local g=i.ghosts[n]
          local action=g and gfx.showmenu("Edit|Remove") or 1
          if action==2 then edit("Remove ghost",function()
            if #i.ghosts==1 then g.gain=0 else table.remove(i.ghosts,n) end
          end)
          elseif action==1 then
            g=g or {id=r.genGuid(""),axis=1,radius=.1,gain=.2,r=1,g=1,b=1}
            form.numbers("Lens ghost","Axis,Radius,Gain,Red,Green,Blue",
              {g.axis,g.radius,g.gain,g.r,g.g,g.b},function(values)
                edit("Set ghost",function()
                  g.axis,g.radius,g.gain,g.r,g.g,g.b=table.unpack(values)
                  i.ghosts[n]=g
                end)
              end,{-8,0,0,0,0,0},{8,4,8,1,1,1})
          end
        end
        return true
      end
      y=y+25
    end
    if widget=="matrix" and filter=="" then
      local linked=false
      for n=1,9 do if e.private and i.params[e.point.values[n].key].bridge~="-" then linked=true end end
      if not linked then
        for j=0,2 do
          if y>=76 then
            local width=(w-24)/3
            for l=0,2 do
              local index=3*j+l
              local d=e.point.values[index+1]
              local value=fx("GetParam",i,index)
              numericField(12+l*width,y,width,"matrix:"..e.key..":"..index,value,d.low,d.high,d,function(v)
                edit("Edit matrix",function()
                  fx("SetParam",i,index,v)
                  fx("EndParamEdit",i,index)
                end)
              end,e.private and i.def,e.private and i.id,nil,d.label.."  ")
            end
          end
          y=y+25
        end
      end
    end
    if e.private and (widget=="warp" or widget=="colors") and filter=="" then
      local g=i.grid
      local channels=widget=="warp" and 2 or 3
      local available=true
      for n=1,9*channels do
        if i.params[e.point.values[n].key].bridge~="-" then available=false end
      end
      if available or g then
        if y>=76 and row(12,y,w-24,g and ("Grid "..g.w.." x "..g.h.." / Options") or "Edit variable grid") then
          gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
          local pick=g and gfx.showmenu("Resize grid|Restore original grid") or 1
          if pick==2 then edit("Restore grid",function() i.grid=nil end)
          elseif pick==1 then
            form.numbers("Grid size","Columns,Rows",g and {g.w,g.h} or {3,3},function(v)
              if not g then
                g={w=3,h=3,channels=channels}
                for n=1,9*channels do g[n]=fx("GetParam",i,n-1) end
              end
              edit("Resize grid",function() i.grid=gridEditor.resize(g,v[1],v[2]) end)
            end,2,64,1,true)
          end
          return true
        end
        y=y+25
        if g and w>=100 then
          local height=math.max(120,math.min(320,g.h*30))
          if y>=76 and y<h then
            gridEditor.draw(gfx,g,16,y,w-32,height,click,function(n)
              form.numbers(name,channels==2 and "Offset X,Offset Y" or "Red,Green,Blue",
                {table.unpack(g,n,n+channels-1)},function(values)
                  edit("Set grid vertex",function()
                    for j,v in ipairs(values) do g[n+j-1]=v end
                  end)
                end,channels==2 and -1 or 0,1)
            end,uiInk)
          end
          y=y+height+5
        end
      end
    end
    if e.private and widget=="weights" and filter=="" then
      if y>=76 and row(12,y,w-24,i.weights and ("Sample weights ("..#i.weights..") / Options") or "Set sample weights") then
        gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
        local pick=i.weights and gfx.showmenu("Edit weights|Restore original controls") or 1
        if pick==2 then edit("Restore sample weights",function() i.weights=nil end)
        elseif pick==1 then
          form.text("Sample weights",i.weights and table.concat(i.weights," ") or "1",function(text)
            local weights={}
            for word in text:gmatch("%S+") do
              local v=tonumber(word)
              if not v or not (v>=0 and v<=1) or #weights>=256 then return "Use 1–256 weights from 0 to 1" end
              weights[#weights+1]=v
            end
            if #weights==0 then return "Enter at least one weight" end
            edit("Set sample weights",function() i.weights=weights end)
          end)
        end
      end
      y=y+25
    end
    if rampDirection and (filter=="" or directionMatch) then
      drawRampDirections(i,y)
      y=y+25
      if directionMatch then matches=matches+1 end
    end
    local graphKind=({curve="Curves",map="Gradient Map",palette="False Color",
                     profile=e.point and #e.point.values==9 and "Beam" or "Particles"})[widget] or "Ramp"
    local map=widget=="map"
    local extra=e.private and (widget=="profile" or widget=="palette")
    local customRamp=false
    if (filter=="" or rampMatch) and e.private and rampModel.supported(i.def.plugin) then
      y,customRamp=drawRamp(e,y)
      if rampMatch then matches=matches+1 end
    end
    if filter=="" and e.private and i.tones then
      local box=toneEditor.box(w,y+26)
      if box then
        local state=toneSelection[e.key] or {channel=1}
        toneSelection[e.key]=state
        local channelWidth=box.size//5
        if y>=76 then
          for c,label in ipairs({"RGB","Red","Green","Blue","Alpha"}) do
            local tip=c==1 and "RGB master (applied before R/G/B)" or c==5 and "Alpha (opacity)" or label.." channel"
            if channelWidth<52 and c>1 then label=label:sub(1,1) end
            if row(box.x+(c-1)*channelWidth,y,channelWidth,label,c==state.channel,"tone-tab",22,nil,
                   tip) then
              state.channel,state.selected,toneDrag=c,nil,nil
            end
          end
        end
        local channel=state.channel
        local knots=i.tones[channel]
        if not knots then
          -- Merely selecting Alpha never migrates a four-channel project.
          state.virtualAlpha=state.virtualAlpha or toneEditor.identity(r.genGuid)
          knots=state.virtualAlpha
        end
        local project,revision=editScope()
        if toneDrag and toneDrag.id==i.id then
          local f=toneDrag
          local flags=gfx.getchar(65537)
          local lostFocus=flags>0 and flags&1~=0 and flags&6~=6
          if f.target~=target or f.epoch~=frame.epoch or f.project~=project or f.revision~=revision or f.original~=original or f.pos~=pos or
              f.channel~=channel or f.box.size~=box.size or f.box.y~=box.y or middle or rightClick or lostFocus then
            toneDrag=nil
          else
            toneSeen=true
            toneEditor.move(f,box,gfx.mouse_x,gfx.mouse_y)
            if not down then
              toneDrag=nil
              if f.changed then
                edit(f.added and "Add curve point" or "Move curve point",function() i.tones[channel]=f.knots end)
                knots=i.tones[channel]
              end
            end
          end
        end
        if click and not toneDrag and not numeric and not searchFocus then
          local f=toneEditor.press(knots,box,76,h,gfx.mouse_x,gfx.mouse_y,r.genGuid)
          if f then
            f.id,f.target,f.project,f.revision,f.original,f.pos,f.channel,f.box,f.epoch=i.id,target,project,revision,original,pos,channel,box,frame.epoch
            state.selected=f.knots[f.index].id
            toneDrag,toneSeen=f,true
          end
        end
        local active=toneDrag and toneDrag.id==i.id and toneDrag or nil
        toneEditor.draw(gfx,box,active and active.knots or knots,channel,state.selected,76,h,uiInk)
        y=box.y+box.size+8
        if y>=76 and y<h then
          local index=toneEditor.index(knots,state.selected)
          local canRemove=index and index>1 and index<#knots
          if row(box.x,y,68,"Remove",false,canRemove and "field" or "disabled",22,nil,"Remove selected interior point") and canRemove then
            edit("Remove curve point",function() i.tones[channel]=toneEditor.remove(knots,state.selected) end)
            state.selected=nil
          end
          if row(box.x+72,y,box.size-72,"Reset",false,"field",22,nil,"Reset selected channel to identity") then
            local reset=toneEditor.reset(knots)
            if reset then
              edit("Reset curve channel",function() i.tones[channel]=reset end)
              state.selected=nil
            end
          end
        end
        y=y+26
      else
        if y>=76 then row(12,y,w-24,"Widen panel for Curves",false,"context") end
        y=y+24
      end
    elseif not customRamp and filter=="" and w>=160 and (map or widget=="curve" or widget=="ramp" or extra) then
      local height=widget=="curve" and 110 or 32
      local available=true
      if e.private then
        for _,d in ipairs(e.point.values) do
          if i.params[d.key].bridge~="-" then available=false end
        end
      end
      if available or (e.private and i.stops) then
        if e.private then
          if y>=76 and row(12,y,w-24,i.stops and "Restore original controls" or "Edit variable stops from current values") then
            if widget=="map" and not i.stops then
              for n=0,8 do
                local value=fx("GetParam",i,n)
                if value<0 or value>1 then
                  r.ShowMessageBox("Variable stops only support RGB values from 0 to 1. Keep the fixed colors to preserve HDR or negative RGB.",
                    "Gradient Map",0)
                  return true
                end
              end
            end
            edit("Change curve controls",function()
              if i.stops then i.stops=nil
              else i.stops=makeStops(graphKind,function(n) return (fx("GetParam",i,n)) end,r.genGuid) end
            end)
            return true
          end
          y=y+25
        end
        if y>=76 and y<h and e.private and i.stops then
          customGraph(i.stops,widget=="curve",16,y,w-32,height,click,edit,form)
        elseif not extra and y>=76 and y<h then
          graph(graphKind,16,y,w-32,function(n) return (fx("GetParam",i,n)) end,
            function(n,v)
              edit("Edit "..name,function()
                fx("SetParam",i,n,v)
                fx("EndParamEdit",i,n)
              end)
            end,click)
        end
        if not extra or i.stops then y=y+height+5 end
      end
    end
    local compact,valueX,prevX,nextX,keyWidth=controlColumns(w)
    local suppressedUntil=-1
    for p=0,parameters-1 do
      local vector=e.private and i.def.fixed_vectors and i.def.fixed_vectors[p+1]
      if vector and vector.kind=="xy" and parameterActive(e,p,widget) and (filter=="" or labelMatches(vector.label)) then
        local key=e.key..":"..i.def.values[p+1].key
        local expanded,edited=colorExpanded[key]~=false,false
        if y>=76 and y<h then expanded,edited=Vec.xy(e,p,vector,y,key) end
        if edited then return true end
        y=y+paramHeight
        matches=matches+1
        if not expanded then suppressedUntil=p+1 end
      end
      local colorTitle=e.private and ((vector and vector.kind=="rgb" and vector.label) or (ui and ui.colors and ui.colors[p+1]))
      if colorTitle and p+2<parameters and visibleColor(e,p,widget) and (filter=="" or labelMatches(colorTitle)) then
        local key=e.key..":"..e.point.values[p+1].key
        local expanded=colorExpanded[key]
        local extra,edited=0,false
        if y>=76 and y<h then expanded,extra,edited=drawColor(e,p,colorTitle,key,expanded,color,
          vector and vector.kind=="rgb" and vector or nil,ui and ui.sceneLinearColors[p+1]) end
        if edited then return true end
        y=y+paramHeight+extra
        matches=matches+1
        if not expanded then suppressedUntil=p+2 end
      end
      local label,active
      if filteredLabels then
        label=filteredLabels[p]
      else
        label=select(2,fx("GetParamName",i,p,"")) or ""
        active=parameterActive(e,p,widget)
      end
      local group=ui and ui.groups[e.point.values[p+1].key]
      if p>suppressedUntil and active and group then
        if y>=76 then row(12,y,w-24,group,true) end
        y=y+25
      end
      if p>suppressedUntil and ((filteredLabels and label) or (not filteredLabels and active)) then
        matches=matches+1
        -- A later row can stay visible while the label row scrolls under the header.
        local d=e.point and e.point.values[p+1]
        local curve=e.private and i.params[d.key]
        local bound=curve and curve.bridge~="-"
        local unified=curve and not curve.target and (bound or scalarNative(i.def,d))
        local liveLink=bound and link(curve)
        local arrangeEnvelope=bound and bridgeEnvelope(liveLink,false)
        local nativeActive=unified and bound and activeBridge(liveLink,arrangeEnvelope)
        local nativeValue=nativeActive and evaluateBridge(arrangeEnvelope,d)
        local workingNative=nativeValue~=nil and nativeValue~=false
        local nativeItems=workingNative and r.CountAutomationItems(arrangeEnvelope)>0
        local readOnly=bound and (not workingNative or nativeItems)
        local layout=readOnly
        local valueY=y+parameterOffset(readOnly)
        if valueY>=76 and y<h then
          if color then
            local top=math.max(y,76)
            uiInk("surface_panel",nil,color,false)
            gfx.rect(0,top,w,valueY+paramHeight-top)
          end
          local value,lo,hi=fx("GetParam",i,p)
          if workingNative then value=nativeValue end
          local env,idx,here
          local function envelope(create)
            if take then
              if r.TakeFX_GetEnvelope then return fx("GetEnvelope",i,p,create) end
            elseif r.GetFXEnvelope then return r.GetFXEnvelope(track,i,p,create) end
          end
          if workingNative then env=arrangeEnvelope end
          local function time(n)
            if env then return getNativePoint(env,n) end
            if curve then return curve.keys[n] and curve.keys[n][1] end
          end
          if unified then
            if y>=76 and readOnly then
              local status=workingNative and (nativeItems and "Items" or "Curve") or (arrangeEnvelope and "Off" or "Lost")
              row(0,y,46,status,false,nil,paramHeight,nil,workingNative and "REAPER envelope is the only curve"
                or "REAPER envelope missing or inactive; no fallback edits")
            end
            if workingNative then idx,here=nativeAt(env) else idx,here=video.find(curve,pos) end
          elseif curve then
            idx,here=video.find(curve,pos)
          else
            env=envelope(false)
            idx=env and r.GetEnvelopePointByTime(env,pos+1e-8) or -1
            local t=time(idx)
            here=t and math.abs(t-pos)<1e-7
          end
          if readOnly then
            -- A missing or disabled bridge is never edited as a parallel internal curve.
            if y>=76 then
              row(46,y,w-90,label,false,"context",paramHeight)
              graphButton(w-44,y,arrangeEnvelope,false)
            end
            local route=nativeItems and "Edit items in Arrange" or
              (arrangeEnvelope and "Envelope inactive" or "Envelope missing")
            local tight=w<280
            local shortRoute=nativeItems and "Arrange items" or
              (arrangeEnvelope and "Inactive env." or "Missing env.")
            row(12,valueY,tight and 110 or 132,tight and shortRoute or route,false,"context",paramHeight,nil,route)
            local title=nativeItems and "Native value: " or "Internal fallback: "
            local shortTitle=nativeItems and "Value: " or "Fallback: "
            local offset=tight and 126 or 148
            row(offset,valueY,w-offset,(tight and shortTitle or title)..("%.5g"):format(value),false,"context",paramHeight,
              nil,title..("%.9g"):format(value))
          else
          local param=e.point and e.point.values[p+1]
          local x=16
          local choiceField=param and (param.kind=="track" or #(param.choices or {})>0)
          local editX=valueX-(choiceField and not compact and 44 or 0)
          local handleAvailable=curve and pointEnabled(i,p+1,pos)
          local handle=not compact and handleAvailable and w-x>330
          local dial=not compact and not handle and param and (param.kind=="angle" or param.key=="angle" or param.key=="rotation_degrees") and w-x>310
          local graphWidth=compact and 24 or 44
          local graphX=editX-graphWidth
          local guideX=graphX-56
          local pressed=y>=76 and row(x,y,graphX-x-(handle and 56 or dial and 30 or 0),label,false,nil,paramHeight,nil,param and layouts.tip(e.point.plugin,param.key,label) or label)
          if dial and y>=76 then
            wheels.dial(gfx,graphX-16,y+11,value,click,function(v)
              if v>hi and v-360>=lo then v=v-360 elseif v<lo and v+360<=hi then v=v+360 end
              edit("Set angle",function()
                if unified then setScalar(i,param,curve,value,liveLink,env,idx,here,false,clamp(v,lo,hi))
                else fx("SetParam",i,p,clamp(v,lo,hi)) fx("EndParamEdit",i,p) end
              end)
            end,uiInk)
          end
          local showing=handleAvailable and guide and guide.id==i.id and guide.index==p
          local function toggleGuide()
            if showing then clearGuide() else showGuide(i,p) end
          end
          if handle and y>=76 and row(guideX,y,56,showing and "Hide" or "View",showing,nil,paramHeight) then
            toggleGuide()
          end
          if pressed and param then
            local function put(n,v)
              fx("SetParam",i,n,v)
              fx("EndParamEdit",i,n)
            end
            local key=param.key
            local values=e.point.values
            if key:match("_x$") and values[p+2] and values[p+2].key==key:gsub("_x$","_y")
                and (not curve or (not bound and #curve.keys==0
                  and i.params[values[p+2].key].bridge=="-" and #i.params[values[p+2].key].keys==0)) then
              local other,low,high=fx("GetParam",i,p+1)
              form.numbers("Point","X,Y",{value,other},function(v)
                edit("Set point",function() put(p,v[1]) put(p+1,v[2]) end)
              end,{lo,low},{hi,high})
            end
          end
          local choices=param and param.choices or {}
          local isTrack=param and param.kind=="track"
          local isToggle=param and param.kind=="toggle"
          local isChoice=isTrack or #choices>0
          local selectedIndex=enumValue(param,value)
          local choice=choices[selectedIndex+1] or ("%.5g"):format(value)
          local options,ids
          if isTrack and y>=76 and y<h then
            local names
            names,ids=projectTracks()
            options={}
            for n=1,math.min(#names,hi+1) do options[n]=names[n] end
            if e.point and e.point.gradient then
              options[1]=param.key=="map_track" and "0  Transparent" or "0  Destination or input"
            end
            local linked=curve and curve.target
            if linked then selectedIndex=resolve(curve) end
            choice=trackChoiceTitle(options,selectedIndex or 0,linked and not selectedIndex)
          elseif isToggle then choice=selectedIndex==1 and "[x] On" or "[ ] Off" end
          if y>=76 then graphButton(graphX,y,env,e.private and not unified,graphWidth) end
          local function inRow(left,top,right)
            return top>=76 and gfx.mouse_x>=left and gfx.mouse_x<right and
              gfx.mouse_y>=top and gfx.mouse_y<math.min(top+paramHeight,h)
          end
          local reset=false
          if rightClick and not down and gfx.mouse_cap&64==0 and inRow(x,y,prevX-6) then
            gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
            local options,fn={"Reset parameter to default"},{false}
            if handleAvailable and not handle then
              options[#options+1],fn[#options+1]=showing and "Hide Viewer controls" or "Show Viewer controls",toggleGuide
            end
            local choice=gfx.showmenu(table.concat(options,"|"))
            if fn[choice] then fn[choice]() return true end
            reset=choice==1
          end
          local scalar=not isChoice and not isToggle
          if scalar and not reset then
            local roles=ui and ui.sceneLinearColors
            local hdrRange=roles and (roles[p+1] or roles[p] or roles[p-1]) and math.max(1,math.abs(value)) or nil
            numericField(valueX,valueY,prevX-valueX-6,e.key..":"..(param and param.key or p),value,lo,hi,param,function(v)
              edit("Set "..label,function()
                if unified then setScalar(i,param,curve,value,liveLink,env,idx,here,false,v)
                else fx("SetParam",i,p,v) fx("EndParamEdit",i,p) end
              end)
            end,e.private and i.def,e.private and i.id,unitSuffix(param,e.title=="Time Remap"),nil,paramHeight,hdrRange)
          elseif reset or (not scalar and row(editX,valueY,prevX-editX-6,
            compact and choice=="Effect input" and "Input" or choice,false,
            isChoice and "choice" or "field",paramHeight,nil,isChoice and (label..": "..choice) or nil)) then
            local project,revision=editScope()
            local selectedId
            local function applyChoice(ok,v)
              local now,version=editScope()
              if ok and tonumber(v) and now==project and version==revision and mayEdit() then
                local candidate=clamp(enumValue(param,tonumber(v)),lo,hi)
                local sameChoice=isChoice and (not isTrack and candidate==value
                  or isTrack and (selectedId and curve and selectedId==curve.target
                    or not selectedId and candidate==value and (not curve or not curve.target)))
                if not sameChoice and (not unified or candidate~=value) then edit("Set "..label,function()
                  if unified then setScalar(i,param,curve,value,liveLink,env,idx,here,false,candidate)
                  else
                    fx("SetParam",i,p,candidate) fx("EndParamEdit",i,p)
                    if curve then curve.target=selectedId end
                  end
                end) end
              end
            end
            local ok,v=true,param and param.initial or defaults(e.title,p)
            if not reset then
              if isToggle then v=1-selectedIndex
              elseif isTrack then
                gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
                local pick=gfx.showmenu(table.concat(choiceMenu(options,selectedIndex),"|").."|Enter video index...")
                if pick==#options+1 then
                  ok=false
                  form.numbers(label,"Video index",{value},function(values) applyChoice(true,values[1]) end,lo,hi,1,true)
                else
                  ok,v=pick>0 and pick<=#options,pick-1
                  if curve and #curve.keys==0 then selectedId=ids[v] end
                end
              elseif #choices>0 then
                gfx.x,gfx.y=gfx.mouse_x,gfx.mouse_y
                local pick=gfx.showmenu(table.concat(choiceMenu(choices,selectedIndex),"|"))
                ok,v=pick>0 and pick<=#choices,pick-1
              end
            end
            applyChoice(ok,v)
          end
          local prev=row(prevX,valueY,keyWidth,"",false,nil,paramHeight,"left","Previous keyframe",5)
          local nextKey=row(nextX,valueY,keyWidth,"",false,nil,paramHeight,"right","Next keyframe",-5)
          if prev or nextKey then
            local at=time(prev and (here and idx-1 or idx) or idx+1)
            if at and rate>0 then r.SetEditCurPos(projectTime(at,start,rate),true,false) end
          end
          if row(prevX+keyWidth,valueY,keyWidth,"",here,"key",paramHeight,"key",
              here and "Remove keyframe" or "Add keyframe") then
            edit("Toggle key",function()
              assert(not item or (pos>=0 and pos<=r.GetMediaItemInfo_Value(item,"D_LENGTH")*rate),"Cursor outside item")
              if unified then return setScalar(i,param,curve,value,liveLink,env,idx,here,true) end
              if curve then
                assert(not curve.target,"Select a numeric index before animating")
                if here then
                  table.remove(curve.keys,idx)
                  if #curve.keys==0 then curve.base=value end
                else video.put(curve,pos,value) end
                return
              end
              assert(not env or r.CountAutomationItems(env)==0,"Edit Automation Items in Arrange")
              env=assert(envelope(true),"Envelope unavailable")
              if here then assert(r.DeleteEnvelopePointEx(env,-1,idx))
              else
                local v=r.ScaleToEnvelopeMode(r.GetEnvelopeScalingMode(env),value)
                local n=r.GetEnvelopePointByTime(env,pos+1e-8)
                local at=time(n)
                if at and math.abs(at-pos)<1e-7 then assert(r.SetEnvelopePoint(env,n,pos,v,nil,nil,nil,false))
                else assert(r.InsertEnvelopePoint(env,pos,v,0,0,false,false)) end
              end
              r.Envelope_SortPoints(env)
            end)
          end
          end
        end
        y=y+paramHeight+parameterOffset(readOnly)
      end
    end
  end
  for _,e in ipairs(entries) do
    local top,prior=y+paramHeight+1,guide
    if draw(e) then break end
    -- Include vector rows and custom controls without overriding a View,
    -- Hide or path action already handled by the clicked control.
    if prior==guide and clickedRows(top,y) and (not guide or guide.id~=e.key) then
      showGuide(e.private and e.index)
    end
  end
  -- Publish changed numeric coordinates before yielding to the host. This
  -- also replaces the virtual identifier on the first local Transform edit.
  if guide and guide.original~=original then refreshGuide() end
  if filter~="" and matches==0 then row(12,80,w-24,"No matching parameters",false,"context") end
  if not numericSeen then numeric=nil end
  if colorPick and not pickedSeen then cancelColorPick() end
  if colorEditor and not editorSeen then colorEditor=nil end
  if not toneSeen then toneDrag=nil end
  if not rampUI.seen then rampUI.drag=nil end
  scrub(request,scrubStep)
  if not down then drag=nil end
  if numeric and numeric.phase=="ladder" then
    drawLadder(numeric.ladder,("%.8g"):format(numeric.value),numeric.suffix)
    tooltip=nil
  end
  form.paint()
  hoverTip(tooltip)
  scroll=math.min(scroll,math.max(0,y+scroll-h+24))
  gfx.update() r.defer(loop)
end
loop()
