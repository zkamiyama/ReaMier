-- SPDX-License-Identifier: GPL-3.0-or-later
-- Read-only native Viewer GPU/RAM inventory. Bridge has a different producer.
local known={closed=true,off=true,waiting=true,unavailable=true,locked=true}
local function parse(raw,width)
  local empty={gpu={},ram={},state="unavailable"}
  -- At most one disjoint interval per two pixels per tier, including
  -- the endpoints. Bound the wire format independently of cache size.
  if type(width)~="number" or width<1 or width>8192 or width%1~=0 or
      type(raw)~="string" or #raw>128+12*(width+1) then return empty end
  if known[raw] then empty.state=raw return empty end
  local token,ram,at=raw:match("^N1 (%d+:%d+) ([a-z]+)\n()")
  if not token then token,ram,at=raw:match("^N1 (%d+:%d+:%d+) ([a-z]+)\n()") end
  if not token or (ram~="ready" and ram~="copying" and ram~="off") then return empty end
  local result={gpu={},ram={},state="ready",token=token,ramstate=ram}
  local count=0
  while at<=#raw do
    local line=raw:find("\n",at,true)
    if not line then return empty end
    local tier,a,b=raw:sub(at,line-1):match("^([gr])\t(%d+)\t(%d+)$")
    a,b=tonumber(a),tonumber(b)
    if not a or a<0 or a>=b or b>width then return empty end
    local bucket=tier=="g" and result.gpu or result.ram
    if #bucket>0 and a<=bucket[#bucket][2] then return empty end
    bucket[#bucket+1]={a,b}
    count=count+1; at=line+1
    if count>width+1 then return empty end
  end
  return result
end
local function bridge(raw,width)
  if raw=="locked" then return {}, "locked" end
  if type(raw)~="string" or #raw>65536 then return {}, "unavailable" end
  local ranges={}
  for a,b in raw:gmatch("(%d+)\t(%d+)\n") do
    a,b=tonumber(a),tonumber(b)
    if a>=0 and a<b and b<=width then ranges[#ranges+1]={a,b} end
  end
  return ranges, "ready"
end
local label={closed="closed",off="off",waiting="checking",locked="pinned elsewhere",unavailable="unavailable"}
local function state_text(state,ranges)
  if state=="copying" then
    if #ranges>0 then return "ready + copying" end
    return "copying"
  end
  if state=="ready" then return #ranges>0 and "ready" or "none in view" end
  return label[state] or "unavailable"
end
local function panel(host,G,palette)
  local memo={}
  local native=host.ReaMier_GetNativeViewerCoverage
  local bridge_api=host.ReaMier_GetBridgePreviewCoverage
  local function color(v)
    G.set(((v>>16)&255)/255,((v>>8)&255)/255,(v&255)/255)
  end
  return function(project,now)
    if (not native and not bridge_api) or not host.GetSet_ArrangeView2 or not project or G.h<35 then
      memo={} return 4
    end
    local left,right=host.GetSet_ArrangeView2(project,false,0,0,0,0)
    local width=math.min(math.max(0,math.floor(G.w)-174),8192)
    local valid=width>0 and left and right and right>left
    local rev=host.GetProjectStateChangeCount and host.GetProjectStateChangeCount(project)
    if project~=memo.project or left~=memo.left or right~=memo.right or width~=memo.width or rev~=memo.revision then
      memo={project=project,left=left,right=right,width=width,revision=rev,bridgeNext=0}
    end
    local p=palette(host)
    local tiers={}
    if native then
      local raw=valid and native(project,left,right,width,memo.native and memo.native.token or "") or "unavailable"
      if raw~="same" or not memo.native then memo.native=parse(raw,width) end
      local n=memo.native
      tiers[#tiers+1]={"Viewer GPU", n.gpu, n.state, p.accent_action}
      tiers[#tiers+1]={"Viewer RAM", n.ram, n.state=="ready" and n.ramstate or n.state, p.status_success}
    end
    if bridge_api then
      if now>=memo.bridgeNext then
        memo.bridge,memo.bridgeState=bridge(valid and bridge_api(project,left,right,width) or nil,width)
        memo.bridgeNext=now+.10
      end
      tiers[#tiers+1]={"Bridge RAM",memo.bridge,memo.bridgeState,p.line_control}
    end
    local expanded=G.h>=30+11*#tiers and width>0
    local height=expanded and 11*#tiers or 12
    color(p.surface_panel) G.rect(0,0,G.w,height,1)
    G.setfont(2,"Arial",10)
    color(p.text_secondary)
    if expanded then
      for i,t in ipairs(tiers) do
        local y=(i-1)*11
        color(p.text_secondary) G.x=4 G.y=y G.drawstr(t[1]..": "..state_text(t[3],t[2]))
        color(p.line_divider) G.rect(170,y+4,width,4,1)
        color(t[4])
        for _,range in ipairs(t[2]) do G.rect(170+range[1],y+4,range[2]-range[1],4,1) end
      end
    else
      local text={}
      for i,t in ipairs(tiers) do text[i]=t[1]..": "..state_text(t[3],t[2]) end
      G.x=4 G.y=0 G.drawstr(table.concat(text,"   |   "))
    end
    G.setfont(1)
    return height+2
  end
end
return {panel=panel,parse=parse}
