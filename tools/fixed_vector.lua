-- SPDX-License-Identifier: GPL-3.0-or-later
local M={}
function M.route(arity,bound,keyed,clock,changed,safe)
  if not safe or arity<2 or arity>4 or bound<0 or bound>arity or keyed<0 or keyed>bound then return 0 end
  if clock then return keyed==arity and 4 or 3 end
  if not changed then return 1 end
  if bound==0 then return 2 end
  return bound==arity and 5 or 0
end
-- Linux REAPER 7.86 expands an absent default recording-lane header
-- during SetTrackStateChunk. Accept only that exact, top-level default in
-- its observed canonical position. FX, GUIDs, ACT/VIS, points and all other bytes
-- still have to match; a non-default or nested line is not equivalent.
function M.sameOwnerChunk(before,after,kind)
  if before==after then return true end
  if kind~="TRACK" then return false end
  local function canonical(chunk)
    local lines,depth,skipped={},0,false
    for line in chunk:gmatch("[^\n]*\n?") do
      if line=="" then break end
      lines[#lines+1]=line
    end
    local output={}
    for n,line in ipairs(lines) do
      if depth==1 and not skipped and line=="LANEREC -1 -1 -1 0\n" and
          lines[n-1] and lines[n-1]:match("^FIXEDLANES [%d%-%s]+\n$") and
          lines[n+1] and lines[n+1]:match("^REC ") then skipped=true
      else output[#output+1]=line end
      if line:match("^%s*<") then depth=depth+1
      elseif line:match("^%s*>%s*$") then depth=depth-1 end
    end
    return table.concat(output)
  end
  return canonical(before)==canonical(after)
end
-- Group operations are synchronous and confined to one snapshotted owner.
-- A failed component or publication never leaves earlier components staged.
function M.atomic(bridge,action)
  local snapshot=bridge.snapshot()
  if not snapshot then return false,"Cannot guarantee rollback for this owner" end
  bridge.begin()
  local ok,err=pcall(action)
  if not ok then
    local restored,reason=pcall(bridge.restore,snapshot)
    bridge.finish(false)
    if not restored then return false,"Could not verify vector rollback: "..tostring(reason) end
    return false,tostring(err)
  end
  bridge.finish(true)
  return true
end
function M.transact(route,components,bridge)
  if route<3 or route>5 or #components<2 or #components>4 then return false,"Invalid vector edit" end
  return M.atomic(bridge,function()
    for _,component in ipairs(components) do
      if route==4 then bridge.remove(component)
      elseif route==5 or not component.here then
        if component.bound then bridge.upsert(component,route==5 and component.next or component.value)
        else bridge.create(component) end
      end
    end
    bridge.publish()
  end)
end
return M
