-- SPDX-License-Identifier: GPL-3.0-or-later
-- Versioned, owner-local presentation metadata, separate from the render stack.
local M={field="P_EXT:ReaMier.effectLabels"}
local maxBytes,maxLabels=40960,512
local header="EL1"
local names={"Red","Yellow","Aqua","Pink","Lavender","Peach","Sea Foam","Blue",
  "Green","Purple","Orange","Brown","Fuchsia","Cyan","Sandstone","Dark Green"}
-- The same names, order and RGB as the Project panel's label palette (without None).
local colors={0xb85858,0xe3d780,0x91c5cf,0xe4a5c1,0xa9a4d4,0xe9bf99,0xb4c7df,0x668bcc,
  0x76ad72,0xab79c7,0xf2a35a,0x866048,0xe475ad,0x48a69c,0x969945,0x427353}
M.palette={}
for i,c in ipairs(colors) do
  M.palette[i]={name=names[i],r=(c>>16)/255,g=((c>>8)&255)/255,b=(c&255)/255}
end

local function validKey(key)
  if type(key)~="string" or #key>72 then return false end
  local namespace,id=key:match("^([a-z]+):([A-Za-z0-9_.{}%-]+)$")
  return (namespace=="private" or namespace=="native") and #id<=64
end

function M.decode(raw)
  if type(raw)~="string" then return nil,"Could not read effect labels" end
  if #raw>maxBytes then return nil,"Effect label data is too large" end
  if raw=="" or raw==header then return {},nil,0 end
  if raw:sub(1,#header+1)~=header.."|" then return nil,"Unsupported effect label data" end

  local result,count,first={},0,#header+2
  repeat
    local separator=raw:find("|",first,true)
    local record=raw:sub(first,(separator or (#raw+1))-1)
    local key,digits=record:match("^([^=]+)=([1-9][0-9]?)$")
    local label=tonumber(digits)
    if not validKey(key) or not label or label>#names or result[key] then
      return nil,"Invalid effect label data"
    end
    count=count+1
    if count>maxLabels then return nil,"Too many effect labels" end
    result[key]=label
    first=separator and separator+1
  until not first
  return result,nil,count
end

function M.get(labels,key)
  return labels and labels[key] or 0
end

function M.updated(raw,key,label)
  if not validKey(key) then return nil,"Invalid effect identity" end
  if type(label)~="number" or not math.tointeger(label) or label<0 or label>#names then
    return nil,"Invalid effect label"
  end
  local labels,err,count=M.decode(raw)
  if not labels then return nil,err end
  local previous=M.get(labels,key)
  if previous==label then return raw end
  if previous==0 and count>=maxLabels then return nil,"Too many effect labels" end
  labels[key]=label~=0 and label or nil
  local records={}
  for id,index in pairs(labels) do records[#records+1]=id.."="..math.tointeger(index) end
  if #records==0 then return "" end
  table.sort(records)
  return header.."|"..table.concat(records,"|")
end

return M
