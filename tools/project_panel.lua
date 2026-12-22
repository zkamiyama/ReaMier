-- @description ReaMier Project
-- @noindex
local r=reaper
local directory=debug.getinfo(1,"S").source:match("^@(.+[\\/])") or ""
local appearance=assert(loadfile(directory.."ui_theme_tokens.lua"))()
local Panel={}
Panel.__index=Panel
local section="ReaMier.Project"
local colors={0x80858b,0xb85858,0xe3d780,0x91c5cf,0xe4a5c1,0xa9a4d4,0xe9bf99,0xb4c7df,0x668bcc,
  0x76ad72,0xab79c7,0xf2a35a,0x866048,0xe475ad,0x48a69c,0x969945,0x427353}
local labels="None|Red|Yellow|Aqua|Pink|Lavender|Peach|Sea Foam|Blue|Green|Purple|Orange|Brown|Fuchsia|Cyan|Sandstone|Dark Green"
local function command(op,id,index,time)
  return r.ReaMier_ProjectCommand(op,id or "",index or 0,time or 0)
end
local function valid(name)
  return name and name:find("%S") and #name<=512 and not name:find("%c")
end
local function pathKey(path)
  if package.config:sub(1,1)=="\\" then return path:gsub("\\","/"):lower() end
  return path
end
Panel.pathKey=pathKey
function Panel.previewType(path)
  local ext=(path:match("%.([^%.]+)$") or ""):lower()
  if ext=="png" or ext=="jpeg" or ext=="jpg" then return "image" end
  if ext=="wav" or ext=="flac" or ext=="aiff" or ext=="mp3" then return "audio" end
  return "video"
end
function Panel:canMoveAll(ids,parent)
  for id in pairs(ids) do
    if not self.entries[id] or not self:allowed(id,parent) then return false end
  end
  return true
end
local function indexUses(root,entries)
  local paths={}
  for _,e in pairs(entries) do
    if e.path then
      e.uses,e.locations,e.offline=0,{},not r.file_exists(e.path)
      paths[pathKey(e.path)]=e
    end
  end
  for i=0,r.CountMediaItems(root)-1 do
    local item=r.GetMediaItem(root,i)
    local counted={}
    for k=0,r.CountTakes(item)-1 do
      local take=r.GetTake(item,k)
      local src=take and r.GetMediaItemTake_Source(take)
      local seen={}
      while src and not seen[src] do
        seen[src]=true
        local e=paths[pathKey(r.GetMediaSourceFileName(src,"") or "")]
        if e and not counted[e] then
          counted[e]=true
          e.uses=e.uses+1
          e.locations[e.uses]=r.GetMediaItemInfo_Value(item,"D_POSITION")
        end
        src=r.GetMediaSourceParent(src)
      end
    end
  end
end
function Panel.load(root)
  local self=setmetatable({root=root,entries={}},Panel)
  local listing=command("list")
  for id,duration,uses,name in listing:gmatch("([^\t\n]+)\t([^\t]+)\t(%d+)\t([^\n]*)\n") do
    if name=="" or name=="Composition" then name="Comp "..id:sub(2,7) end
    self.entries[id]={id=id,parent="",label=0,name=name,duration=tonumber(duration),uses=tonumber(uses)}
  end
  local i=0
  while true do
    local ok,id,value=r.EnumProjExtState(root,section,i)
    if not ok then break end
    i=i+1
    local kind,parent,label,name=value:match("^([FCM])\t([^\t]*)\t(%d+)\t(.+)$")
    if kind and (kind=="M" or valid(name)) and tonumber(label)<=16 then
      local entry=self.entries[id]
      if kind=="M" then
        local duration,path,display=name:match("^([^\t]+)\t([^\t]+)\t(.+)$")
        if valid(path) and valid(display) and tonumber(duration) and tonumber(duration)>0 then
          entry={id=id,path=path,duration=tonumber(duration),uses=0}
          self.entries[id]=entry
          name=display
        end
      end
      if kind=="F" and not entry then
        entry={folder=true,id=id,uses=0,duration=0}
        self.entries[id]=entry
      end
      if entry then
        entry.parent,entry.label,entry.name=parent,tonumber(label),name
      end
    end
  end
  for id,e in pairs(self.entries) do
    if not self:allowed(id,e.parent) then e.parent="" end
  end
  indexUses(root,self.entries)
  return self
end
function Panel:allowed(id,parent)
  local seen={[id]=true}
  while parent~="" do
    local p=self.entries[parent]
    if not p or not p.folder or seen[parent] then return false end
    seen[parent]=true
    parent=p.parent
  end
  return true
end
function Panel:save(e,remove)
  if r.ReaMier_ProjectRoot(0)~=self.root then return false end
  local value=remove and "" or table.concat({e.folder and "F" or "C",e.parent,e.label,e.name},"\t")
  if e.path and not remove then value=table.concat({"M",e.parent,e.label,e.duration,e.path,e.name},"\t") end
  r.SetProjExtState(self.root,section,e.id,value)
  r.MarkProjectDirty(self.root)
  if remove then self.entries[e.id]=nil else self.entries[e.id]=e end
  return true
end
function Panel:folder(name,parent)
  local id=r.genGuid()
  if valid(name) and self:allowed(id,parent or "") and
    self:save({folder=true,id=id,parent=parent or "",label=0,name=name,uses=0,duration=0}) then return id end
end
function Panel:move(id,parent)
  local e=self.entries[id]
  if not e or not self:allowed(id,parent) then return false end
  e.parent=parent
  return self:save(e)
end
function Panel:rename(id,name)
  local e=self.entries[id]
  if not e or not valid(name) then return false end
  e.name=name
  return self:save(e)
end
function Panel:label(id,label)
  local e=self.entries[id]
  if not e or not colors[label+1] then return false end
  e.label=label
  return self:save(e)
end
function Panel:remove(id)
  local e=self.entries[id]
  if not e or not (e.folder or e.path) then return false end
  if e.path then
    indexUses(self.root,self.entries)
    if e.uses>0 then return false end
  end
  for _,v in pairs(self.entries) do if v.parent==id then return false end end
  return self:save(e,true)
end
local kinds={}
for kind,exts in pairs({
  image="png jpg jpeg jpe bmp gif tif tiff tga exr dpx hdr webp heif heic avif",
  video="mp4 mov mkv avi mxf webm mpeg mpg mts m2ts wmv m4v vob flv ogv",
  audio="wav bwf aif aiff aifc flac mp3 mp2 ogg opus aac m4a wma caf wv mka ac3"
}) do
  for ext in exts:gmatch("%S+") do kinds[ext]=kind end
end
local function assetType(e)
  if e.folder then return "Folder" end
  if not e.path then return "Composition" end
  local ext=e.path:match("%.([^.\\/]+)$")
  return kinds[(ext or ""):lower()] or "Media"
end
Panel.assetType=assetType
local function rowOrder(key,desc)
  return function(a,b)
    if a.folder~=b.folder then return a.folder==true end
    local x,y=a[key],b[key]
    if key=="type" then x,y=assetType(a):lower(),assetType(b):lower() end
    if key=="name" then x,y=x:lower(),y:lower() end
    if x==y then return a.id<b.id end
    if desc then return x>y end
    return x<y
  end
end
function Panel:rows(parent,key,desc,query)
  local result={}
  local filter=query and query~="" and query:lower()
  for _,e in pairs(self.entries) do
    if (not filter and e.parent==parent) or (filter and e.name:lower():find(filter,1,true)) then result[#result+1]=e end
  end
  table.sort(result,rowOrder(key,desc))
  return result
end
local function childVisible(visible,open)
  return visible and open
end
local function folderExpansion(previous,global,clicked,opening)
  if global or clicked then return opening end
  return previous
end
Panel.childVisible,Panel.folderExpansion=childVisible,folderExpansion
-- Iterative depth-first order keeps siblings sorted, children adjacent and deep
-- existing projects safe, without recursive stack growth or flat sorting.
function Panel:visibleRows(parent,key,desc,query,expanded)
  if query and query~="" then return self:rows(parent,key,desc,query),{} end
  local children={}
  for _,e in pairs(self.entries) do
    local list=children[e.parent]
    if not list then list={} children[e.parent]=list end
    list[#list+1]=e
  end
  local order=rowOrder(key,desc)
  local stack,rows,depths={},{},{}
  local function push(id,depth)
    local list=children[id]
    if not list then return end
    table.sort(list,order)
    stack[#stack+1]={rows=list,index=1,depth=depth}
  end
  push(parent,0)
  while #stack>0 do
    local frame=stack[#stack]
    local e=frame.rows[frame.index]
    if not e then stack[#stack]=nil
    else
      frame.index=frame.index+1
      if e.id~=parent and depths[e.id]==nil then
        rows[#rows+1],depths[e.id]=e,frame.depth
        if e.folder and childVisible(true,expanded[e.id]==true) then push(e.id,frame.depth+1) end
      end
    end
  end
  return rows,depths
end

function Panel:import(path,parent)
  if not valid(path) or not r.file_exists(path) then return nil end
  for id,e in pairs(self.entries) do if e.path and pathKey(e.path)==pathKey(path) then return id end end
  local id=r.genGuid()
  if not self:allowed(id,parent or "") then return nil end
  local src=r.PCM_Source_CreateFromFile(path)
  if not src then return nil end
  local length,qn=r.GetMediaSourceLength(src)
  r.PCM_Source_Destroy(src)
  if qn then return nil end
  local e={id=id,parent=parent or "",label=0,name=path:match("[^/\\]+$"),path=path,
    duration=length>0 and length or 5,uses=0}
  if self:save(e) then
    if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(7) end
    return id
  end
end
local function video(track)
  if not track then return false end
  local _,kind=r.GetSetMediaTrackInfo_String(track,"P_EXT:ReaMier.kind","",false)
  return kind=="video"
end
function Panel.nextGroup(ids)
  local used={}
  for _,id in ipairs(ids) do used[id]=true end
  local n=1
  while used[n] do n=n+1 end
  return n
end
local function freshGroup()
  local ids={}
  for i=0,r.CountMediaItems(0)-1 do
    ids[#ids+1]=r.GetMediaItemInfo_Value(r.GetMediaItem(0,i),"I_GROUPID")
  end
  return Panel.nextGroup(ids)
end
function Panel.syncOffset(v,vo,vr,a,ao,ar)
  return (v-vo/vr)-(a-ao/ar)
end
local function rootActive()
  return r.EnumProjects(-1,"")==r.ReaMier_ProjectRoot(0)
end
local function pairCommand(op)
  if not rootActive() then return "Edit sound in Root" end
  if r.CountSelectedMediaItems(0)~=2 then return "Select a Video and Sound item" end
  local v,a=r.GetSelectedMediaItem(0,0),r.GetSelectedMediaItem(0,1)
  if not video(r.GetMediaItemTrack(v)) then v,a=a,v end
  if not video(r.GetMediaItemTrack(v)) or video(r.GetMediaItemTrack(a)) then return "Choose one item of each kind" end
  local function get(i,k) return r.GetMediaItemInfo_Value(i,k) end
  local function set(i,k,n) r.SetMediaItemInfo_Value(i,k,n) end
  local vg,ag=get(v,"I_GROUPID"),get(a,"I_GROUPID")
  if op==1 and (vg~=0 or ag~=0) then return "Ungroup existing items first" end
  if op==2 and (vg==0 or vg~=ag) then return "No shared group" end
  local delta
  if op>=3 then
    local vt,at=r.GetActiveTake(v),r.GetActiveTake(a)
    if not vt or not at then return "Select active takes" end
    local function path(t) return r.GetMediaSourceFileName(r.GetMediaItemTake_Source(t),"") end
    local val=r.GetMediaItemTakeInfo_Value
    if path(vt)=="" or pathKey(path(vt))~=pathKey(path(at)) or r.GetTakeNumStretchMarkers(vt)>0 or r.GetTakeNumStretchMarkers(at)>0
      or val(vt,"D_PLAYRATE")~=val(at,"D_PLAYRATE") then return "Sync requires the same source and constant matching speed" end
    delta=Panel.syncOffset(get(v,"D_POSITION"),val(vt,"D_STARTOFFS"),val(vt,"D_PLAYRATE"),
      get(a,"D_POSITION"),val(at,"D_STARTOFFS"),val(at,"D_PLAYRATE"))
    if op==3 then return ("Video offset %+.3f frames"):format(delta*r.TimeMap_curFrameRate(0)) end
    if get(a,"D_POSITION")+delta<0 then return "Audio would precede project start" end
  end
  r.Undo_BeginBlock2(0)
  if delta then set(a,"D_POSITION",get(a,"D_POSITION")+delta)
  else
    local id=op==1 and freshGroup() or 0
    set(a,"I_GROUPID",id) set(v,"I_GROUPID",id)
  end
  r.Undo_EndBlock2(0,"ReaMier A/V group or sync",-1)
  if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(4) end
  r.UpdateArrange()
  return ""
end
local function insertFile(e,index,time,mode)
  mode=mode or 1
  if mode~=1 and not rootActive() then return "Insert sound in Root" end
  local track=index>0 and r.GetTrack(0,index-1) or r.GetSelectedTrack(0,0)
  if index==0 and not video(track) and mode~=3 then
    for i=0,r.CountTracks(0)-1 do
      if video(r.GetTrack(0,i)) then track=r.GetTrack(0,i) break end
    end
  end
  if mode~=3 and not video(track) then return "Choose a Video track first" end
  if not r.file_exists(e.path) then return "Media offline: "..e.path end
  local sound
  if mode~=1 then
    for i=0,r.CountSelectedTracks(0)-1 do
      local tr=r.GetSelectedTrack(0,i)
      if not video(tr) then
        if sound then return "Select only one Sound destination" end
        sound=tr
      end
    end
    if not sound then return "Select a Sound track (and optional Video track)" end
  end
  local created={}
  local function add(tr)
    local src=r.PCM_Source_CreateFromFile(e.path)
    if not src then return false end
    local item=r.AddMediaItemToTrack(tr)
    if item then created[#created+1]=item end
    local take=item and r.AddTakeToMediaItem(item)
    if not take or not r.SetMediaItemTake_Source(take,src) then
      r.PCM_Source_Destroy(src)
      return false
    end
    r.SetMediaItemInfo_Value(item,"D_POSITION",math.max(0,time))
    r.SetMediaItemInfo_Value(item,"D_LENGTH",e.duration)
    r.GetSetMediaItemTakeInfo_String(take,"P_NAME",e.name,true)
    return true
  end
  r.Undo_BeginBlock2(0)
  if (mode~=3 and not add(track)) or (sound and not add(sound)) then
    for _,item in ipairs(created) do r.DeleteTrackMediaItem(r.GetMediaItemTrack(item),item) end
    r.Undo_EndBlock2(0,"Cancel footage insertion",-1)
    if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(9) end
    return "Cannot place footage"
  end
  local group=mode==2 and freshGroup() or 0
  r.SelectAllMediaItems(0,false)
  for _,item in ipairs(created) do
    r.SetMediaItemInfo_Value(item,"I_GROUPID",group)
    r.SetMediaItemSelected(item,true)
  end
  r.Undo_EndBlock2(0,"Insert Project footage",-1)
  if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(3) end
  r.UpdateArrange()
  return ""
end
local UI={}
UI.__index=UI
local function color(rgb)
  gfx.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
end
local function rect(x,y,w,h,c) color(c) gfx.rect(x,y,w,h,1) end
local style=appearance.palette.dark
local function text(x,y,s,c,w)
  color(c or style.text_primary)
  gfx.x,gfx.y=x,y
  gfx.drawstr(s,0,x+math.max(0,w or gfx.w-x),y+22)
end
local topBar,folderBar,rowsTop,compactPitch,statusH=27,54,78,18,24
local densityField="projectDensity"
local function densityPitch(raw) return raw=="1:comfortable" and 26 or compactPitch end
local function densityPreference()
  return r.GetExtState and r.GetExtState(appearance.section,densityField) or ""
end
local function keyReady(focused,rowOwned,cap)
  return focused and rowOwned and cap&(1|2|4|8|16|32|64)==0
end
local function keyMove(count,current,top,direction)
  if count==0 then return 0 end
  local next=(direction==1 and (current==0 and top or current-1))
    or (direction==2 and (current==0 and top or current+1)) or (direction==3 and 1 or count)
  return math.min(count,math.max(1,next))
end
local function keepVisible(count,index,scroll,page)
  local next=index<=scroll and math.max(0,index-1) or index>scroll+page and index-page or scroll
  return math.min(math.max(0,count-page),next)
end
Panel.densityPitch,Panel.keyReady,Panel.keyMove,Panel.keepVisible=densityPitch,keyReady,keyMove,keepVisible
local rowKeys={
  [30064]=1,        -- up
  [1685026670]=2,   -- down
  [1752132965]=3,   -- home
  [6647396]=4,      -- end
}
local leftKey,rightKey=1818584692,1919379572 -- left / rght

local sortFields={{"name","Name"},{"type","Type"},{"label","Label"},{"duration","Duration"},{"uses","Uses"}}
local function buttonRect(x,y,w,h)
  return {x=x,y=y,w=math.max(0,w),h=math.max(0,h)}
end
local function inside(b,x,y)
  return b and x>=b.x and x<b.x+b.w and y>=b.y and y<b.y+b.h
end
local function sortLayout(w,h)
  if h<rowsTop or w<40 then return nil,nil end
  local field=buttonRect(4,folderBar+1,math.min(112,w-8),rowsTop-folderBar-2)
  local direction
  if w>=170 then direction=buttonRect(119,field.y,47,field.h) end
  return field,direction
end
local function folderFooter(w,h)
  if h<rowsTop+statusH or w<64 then return nil end
  return buttonRect(w-31,h-statusH+1,27,statusH-3)
end
local function sortAction(n)
  if sortFields[n] then return sortFields[n][1] end
  if n==#sortFields+1 then return "ascending" end
  if n==#sortFields+2 then return "descending" end
end
local function treeRow(w,top,depth,folder,pitch)
  pitch=pitch or compactPitch
  local inset=math.min(math.max(0,depth)*10,math.max(0,math.min(64,w-144)))
  local function slot(offset,width)
    local x=math.min(w,offset+inset)
    return buttonRect(x,top,math.min(width,w-x),pitch)
  end
  return {
    disclosure=folder and slot(3,15) or nil,
    swatch=slot(20,13), icon=slot(37,14), textX=math.min(w,inset+55)
  }
end
Panel.sortLayout,Panel.folderFooter,Panel.sortAction,Panel.treeRow=sortLayout,folderFooter,sortAction,treeRow
local function toolbar(w)
  local out,x={},4
  local function button(id,label,width)
    width=math.min(width,math.max(0,w-4-x))
    if width>0 then
      out[#out+1]={id=id,label=label,x=x,w=width}
      x=x+width+3
    end
  end
  -- Keep both search and overflow reachable when ordinary commands no longer fit.
  if w>=268 then
    button("root","Root",42) button("folder","+ Folder",66) button("find","Find",44)
    button("import","Import",55) button("more","…",28)
  elseif w>=128 then
    button("root","Root",42) button("find","Find",44) button("more","…",28)
  elseif w>=56 then
    button("find","Find",math.floor((w-11)/2)) button("more","…",w)
  else button("more","…",w) end
  return out
end
local function buttonAt(buttons,x,y)
  if y<2 or y>=topBar-2 then return nil end
  for _,b in ipairs(buttons) do if x>=b.x and x<b.x+b.w then return b end end
end
local function folderPath(data,id)
  local parts,seen={},{}
  while id and id~="" and not seen[id] do
    seen[id]=true
    local e=data.entries[id]
    if not e or not e.folder then break end
    parts[#parts+1]=e.name
    id=e.parent
  end
  local path={"Root"}
  for i=#parts,1,-1 do path[#path+1]=parts[i] end
  return table.concat(path," / ")
end
local function typeIcon(e,x,y)
  local kind=assetType(e)
  color(style.text_secondary)
  if kind=="Folder" then
    gfx.rect(x,y+5,13,8,0)
    gfx.line(x,y+4,x+5,y+4)
  elseif e.path then
    gfx.rect(x,y+3,13,10,0)
    if kind=="audio" then
      gfx.line(x+3,y+7,x+3,y+10)
      gfx.line(x+6,y+5,x+6,y+11)
      gfx.line(x+9,y+7,x+9,y+10)
    elseif kind=="image" then
      gfx.rect(x+9,y+5,2,2,1)
      gfx.line(x+2,y+11,x+6,y+7)
      gfx.line(x+6,y+7,x+10,y+11)
    elseif kind=="video" then
      gfx.line(x+3,y+4,x+3,y+12)
      gfx.line(x+9,y+4,x+9,y+12)
      gfx.line(x+1,y+8,x+3,y+8)
      gfx.line(x+9,y+8,x+11,y+8)
    else gfx.line(x+3,y+8,x+9,y+8) end
  else
    gfx.rect(x,y+3,13,10,0)
    gfx.rect(x+3,y+5,7,6,0)
  end
end
Panel.toolbar,Panel.buttonAt,Panel.typeIcon=toolbar,buttonAt,typeIcon
local function input(title,initial)
  local ok,value=r.GetUserInputs("ReaMier Project",1,title..",extrawidth=18",initial or "")
  if ok then return value end
end
local function menu(x,y,options)
  gfx.x,gfx.y=x,y
  return gfx.showmenu(options)
end
function UI:go(id)
  self.multi={}
  self.path,self.scroll,self.query,self.selected=id,0,"",nil
  self.searchContext,self.click,self.reveal,self.keyReveal=nil,nil,nil,nil
end
function UI:setQuery(query)
  if query==nil or query==self.query then return end
  if query=="" then
    local old=self.searchContext
    self.query,self.searchContext="",nil
    if not old then return end
    local folder=self.data.entries[old.path]
    self.path=folder and folder.folder and old.path or ""
    self.scroll=old.path==self.path and old.scroll or 0
    self.selected,self.multi=nil,{}
    -- Expanded descendants and their order are part of the view being restored.
    local visible=self.data:visibleRows(self.path,self.key,self.desc,"",self.expanded)
    for _,entry in ipairs(visible) do
      if old.multi[entry.id] then self.multi[entry.id]=true end
      if entry.id==old.selected then self.selected=entry.id end
    end
  else
    if self.query=="" then self.searchContext={path=self.path,scroll=self.scroll,selected=self.selected,multi=self.multi} end
    self.query,self.scroll,self.selected,self.multi=query,0,nil,{}
  end
  self.click,self.drag=nil,nil
end
function UI:toggleFolder(e,global,before)
  if not e.folder or self.query~="" then return end
  local opening=not self.expanded[e.id]
  local anchor=before[self.scroll+1]
  for id,row in pairs(self.data.entries) do
    if row.folder then self.expanded[id]=folderExpansion(self.expanded[id],global,id==e.id,opening) or nil end
  end
  local after=self.data:visibleRows(self.path,self.key,self.desc,self.query,self.expanded)
  local positions={}
  for i,row in ipairs(after) do positions[row.id]=i end
  local function visibleAncestor(id)
    local seen={}
    while id and not seen[id] do
      if positions[id] then return id end
      seen[id]=true
      local row=self.data.entries[id]
      id=row and row.parent
    end
  end
  local preserved=anchor and visibleAncestor(anchor.id)
  if preserved then self.scroll=positions[preserved]-1 end
  for id in pairs(self.multi) do if not positions[id] then self.multi[id]=nil end end
  if self.selected and not positions[self.selected] then
    self.selected=visibleAncestor(self.selected)
    if self.selected then self.multi[self.selected]=true end
  end
  self.drag,self.click=nil,nil
end
function UI:show(error)
  self.status=error~="" and error or nil
  self.statusIsError=self.status~=nil
  self.nextRead=0
end
function UI:insert(e,index,time,mode)
  time=time or r.GetCursorPositionEx(0)
  self:show(e.path and insertFile(e,index or 0,time,mode) or command("insert",e.id,index,time))
  if not self.status and e.label>0 then
    local c=colors[1+e.label]
    local item=r.GetSelectedMediaItem(0,0)
    if item then
      r.SetMediaItemInfo_Value(item,"I_CUSTOMCOLOR",r.ColorToNative(c>>16,(c>>8)&255,c&255)|0x1000000)
      r.UpdateArrange()
    end
  end
end
function UI:open(e)
  if e.folder then self:go(e.id)
  elseif e.path then
    self.selected=e.id
    self:show("Use Insert at cursor or drag onto Arrange")
  else self:show(command("open",e.id)) end
end
function UI:chooseRow(e)
  if not e then return end
  self.selected,self.multi=e.id,{[e.id]=true}
  self.reveal,self.keyReveal=e.id,true
  self.click,self.drag,self.status=nil,nil,nil
end
function UI:rowsKey(key,rows)
  if #rows==0 or not rowKeys[key] and key~=9 and key~=13 and key~=leftKey and key~=rightKey and key~=26162 then return false end
  local index=0
  for i,e in ipairs(rows) do if e.id==self.selected then index=i break end end
  local direction=rowKeys[key]
  if direction then
    self:chooseRow(rows[keyMove(#rows,index,self.scroll+1,direction)])
    return false
  end
  local e=rows[index]
  if key==26162 and e and e.folder then
    return self:renameFolder(e)
  elseif key==9 and not e then
    self:chooseRow(rows[math.min(#rows,self.scroll+1)])
  elseif key==13 and e then
    self:open(e)
    return e.folder==true
  elseif e and self.query=="" then
    if key==rightKey and e.folder then
      if not self.expanded[e.id] then
        self:toggleFolder(e,false,rows)
        self:chooseRow(e)
        return true
      end
      local child=rows[index+1]
      if child and child.parent==e.id then self:chooseRow(child) end
    elseif key==leftKey then
      if e.folder and self.expanded[e.id] then
        self:toggleFolder(e,false,rows)
        self:chooseRow(e)
        return true
      end
      for _,parent in ipairs(rows) do
        if parent.id==e.parent then self:chooseRow(parent) break end
      end
    end
  end
  return false
end
function UI:setDensity(choice)
  if choice~="compact" and choice~="comfortable" then return end
  local raw="1:"..choice
  if densityPitch(densityPreference())~=densityPitch(raw) then
    r.SetExtState(appearance.section,densityField,raw,true)
  end
end
function UI:dropTarget(e,hover,index,buttons,x,y)
  if x<0 or y<0 or x>=gfx.w or y>=gfx.h then return nil end
  local b=buttonAt(buttons,x,y)
  local folder,box
  if b and b.id=="root" then folder,box="",{b.x,2,b.w,topBar-4}
  elseif gfx.h>=folderBar and self.query=="" and y>=topBar and y<folderBar and self.path~="" then
    local current=self.data.entries[self.path]
    if current then folder,box=current.parent,{4,topBar+1,gfx.w-8,folderBar-topBar-2} end
  elseif hover and hover.folder then
    local pitch=self.pitch or compactPitch
    folder,box=hover.id,{4,rowsTop+(index-1)*pitch+1,gfx.w-8,pitch-2}
  end
  if folder==nil then return nil end
  local ids=self.multi[e.id] and self.multi or {[e.id]=true}
  return {folder=folder,box=box,ids=ids,allowed=self.data:canMoveAll(ids,folder)}
end
function UI:drop(e,target,x,y)
  if x>=0 and y>=0 and x<gfx.w and y<gfx.h then
    if target then
      if not target.allowed then self:show("Invalid folder selection") return end
      local ids,folder=target.ids,target.folder
      for id in pairs(ids) do self.data:move(id,folder) end
      self.multi={}
    end
  elseif not e.folder then
    local sx,sy=r.GetMousePosition()
    local tr,info=r.GetThingFromPoint(sx,sy)
    if tr and info:match("^arrange") then
      local time=r.GetSet_ArrangeView2(0,false,sx,sx+1)
      self:insert(e,r.GetMediaTrackInfo_Value(tr,"IP_TRACKNUMBER"),r.SnapToGrid(0,time))
    else self:show("Drop on a Video track or folder") end
  end
end
function UI:label(e,x,y)
  self.rowsOwned=false
  local choice=menu(x,y,labels)
  if choice>0 then
    for id in pairs(self.multi[e.id] and self.multi or {[e.id]=true}) do self.data:label(id,choice-1) end
  end
end
local function folderTarget(current,row)
  return row and row.folder and row.id or current
end
Panel.folderTarget=folderTarget
local draftFolder={} -- UI-only identity, never sorted, dragged or serialized.
local function projectFolderCommit(live,enter,validName,changed)
  return live and enter and validName and changed
end
Panel.projectFolderCommit=projectFolderCommit
local function folderWire(root,id)
  if not id or id=="" then return "" end
  local ok,raw=r.GetProjExtState(root,section,id)
  return ok>0 and raw or nil
end
local function folderInputValid(name)
  return not not valid(name) and utf8.len(name)~=nil
end
local function previousChar(text,pos)
  return utf8.offset(text,-1,pos) or 1
end
local function nextChar(text,pos)
  return pos>#text and #text+1 or utf8.offset(text,2,pos) or #text+1
end
local function uiContext()
  local tab,file=r.EnumProjects(-1,"")
  local mode=r.GetExtState("ReaMier.UI","mode")
  return tab,file,mode,r.GetExtState("ReaMier.UI","layout2."..mode..".epoch")
end
function UI:folderScope(edit)
  local tab,file,mode,epoch=uiContext()
  return edit.root==self.root and edit.root==r.ReaMier_ProjectRoot(0) and
    edit.tab==tab and edit.file==file and edit.mode==mode and edit.epoch==epoch and
    edit.version==r.GetProjectStateChangeCount(edit.root) and
    edit.old==folderWire(edit.root,edit.id or edit.parent)
end
function UI:beginFolderEdit(parent,row)
  if self.folderEdit then return false end
  if not self.root or gfx.h<rowsTop+statusH+(self.pitch or compactPitch) or gfx.w<35 then
    self:show("Enlarge Project to edit a folder name") return false
  end
  local old=folderWire(self.root,row and row.id or parent)
  if old==nil or old~="" and old:sub(1,2)~="F\t" then return false end
  if row and old~=table.concat({"F",row.parent,row.label,row.name},"\t") then
    self:show("Folder changed; select it again") return false
  end
  local tab,file,mode,epoch=uiContext()
  local name=row and row.name or "New folder"
  if not utf8.len(name) then return false end
  local id=row and row.id or draftFolder
  self.folderEdit={id=row and row.id,parent=parent,old=old,initial=name,text=name,caret=#name+1,anchor=1,
    root=self.root,tab=tab,file=file,mode=mode,epoch=epoch,version=r.GetProjectStateChangeCount(self.root),
    selected=self.selected,multi=self.multi,scroll=self.scroll,visibleId=id}
  self.selected,self.multi,self.reveal,self.keyReveal=id,{[id]=true},id,true
  self.drag,self.click,self.status,self.rowsOwned=nil,nil,nil,true
  return true
end
function UI:createFolder(parent)
  return self:beginFolderEdit(parent)
end
function UI:renameFolder(row)
  return row and row.folder and self:beginFolderEdit(row.parent,row)
end
function UI:cancelFolderEdit()
  local edit=self.folderEdit
  if not edit then return end
  self.folderEdit=nil
  self.selected,self.multi,self.scroll=edit.selected,edit.multi,edit.scroll
  self.reveal,self.keyReveal=nil,nil
end
function UI:finishFolderEdit()
  local edit=self.folderEdit
  local live=self:folderScope(edit)
  local validName=folderInputValid(edit.text)
  local changed=not edit.id or edit.text~=edit.initial
  if not live then self:cancelFolderEdit() return end
  if not changed then self:cancelFolderEdit() return end
  if not projectFolderCommit(live,true,validName,changed) then
    self.status,self.statusIsError="Enter a folder name (1–512 bytes)",true
    return
  end
  -- The native host records ReaMier.Project folders as misc-config only in
  -- Undo snapshots. Plain SetProjExtState alone is not an Undo operation.
  local root=edit.root
  local id=edit.id or r.genGuid()
  if not id or not self.data:allowed(id,edit.parent) then self:cancelFolderEdit() return end
  local row=self.data.entries[id]
  if edit.id and (not row or not row.folder) then self:cancelFolderEdit() return end
  if not edit.id and folderWire(root,id) then self:cancelFolderEdit() return end
  if not r.ReaMier_TrackProjectFolderUndo or not r.ReaMier_TrackProjectFolderUndo(root,id) then
    self.status,self.statusIsError="Cannot record folder Undo for this project",true
    return
  end
  local result={id=id,folder=true,parent=edit.parent,label=row and row.label or 0,name=edit.text,uses=0,duration=0}
  r.Undo_BeginBlock2(root)
  local wrote=self.data:save(result)
  r.Undo_EndBlock2(root,edit.id and "Rename project folder" or "Create project folder",8)
  if not wrote then self:cancelFolderEdit() return end
  self.folderEdit=nil
  self.selected,self.multi=edit.selected,edit.multi
  if self.query=="" and self.path~=edit.parent and edit.parent~="" then self.expanded[edit.parent]=true end
  for _,item in ipairs(self.data:visibleRows(self.path,self.key,self.desc,self.query,self.expanded)) do
    if item.id==id then self:chooseRow(item) break end
  end
  self.status,self.statusIsError=edit.id and "Folder renamed" or "Created in "..folderPath(self.data,edit.parent),false
  self.nextRead=0
end
function UI:folderEditKey(key,unicode,cap)
  local e=self.folderEdit
  if key==27 then self:cancelFolderEdit() return end
  if key==13 and cap&(4|16|32)==0 then self:finishFolderEdit() return end
  local ctrl,shift=cap&(4|32)~=0,cap&8~=0
  local start,finish=math.min(e.anchor or e.caret,e.caret),math.max(e.anchor or e.caret,e.caret)
  if key==1 or ctrl and (key==65 or key==97) then e.anchor,e.caret=1,#e.text+1 return end
  if key==leftKey or key==rightKey or rowKeys[key]==3 or rowKeys[key]==4 then
    if shift and not e.anchor then e.anchor=e.caret end
    if rowKeys[key]==3 then e.caret=1
    elseif rowKeys[key]==4 then e.caret=#e.text+1
    elseif not shift and start~=finish then e.caret=key==leftKey and start or finish
    else e.caret=key==leftKey and previousChar(e.text,e.caret) or nextChar(e.text,e.caret) end
    if not shift then e.anchor=nil end
    return
  end
  if ctrl or cap&16~=0 then return end
  local replacement=""
  if key==8 then
    if start==finish then start=previousChar(e.text,start) end
  elseif key==127 or key==6579564 then
    if start==finish then finish=nextChar(e.text,finish) end
  else
    local cp=unicode and unicode>0 and unicode or key
    if cp>>24==117 then cp=cp&0xffffff end
    if cp<32 or cp>=127 and cp<160 or cp>0x10ffff or cp>=0xd800 and cp<=0xdfff then return end
    replacement=utf8.char(cp)
  end
  local nextText=e.text:sub(1,start-1)..replacement..e.text:sub(finish)
  if #nextText<=512 then
    e.text,e.caret,e.anchor,e.viewStart=nextText,start+#replacement,nil,nil
    self.status=nil
  end
end
function UI:displayRows()
  local rows,depths=self.data:visibleRows(self.path,self.key,self.desc,self.query,self.expanded)
  local edit=self.folderEdit
  if edit and not edit.id then
    local at,depth=1,0
    if edit.parent~=self.path then
      for i,e in ipairs(rows) do
        if e.id==edit.parent then at,depth=i+1,self.query=="" and (depths[e.id] or 0)+1 or 0 break end
      end
    end
    table.insert(rows,at,{id=draftFolder,parent=edit.parent,name=edit.text,folder=true,label=0})
    depths[draftFolder]=depth
  end
  return rows,depths
end
local function folderEditBox(geometry,top,pitch,w,available)
  local x=math.min(geometry.textX,math.max(3,w-64))
  return buttonRect(x,top+1,math.min(w-x-3,math.max(24,available+geometry.textX-x)),pitch-2)
end
local function drawFolderEdit(edit,box,now)
  if box.w<=7 then return end
  local full=edit.anchor==1 and edit.caret==#edit.text+1
  local start=math.min(edit.viewStart or 1,edit.caret)
  if full or edit.viewWidth~=box.w then start=1 end
  local x=box.x+3
  local function width(s) return gfx.measurestr(s) end
  while not full and start<edit.caret and width(edit.text:sub(start,edit.caret-1))>box.w-7 do
    start=nextChar(edit.text,start)
  end
  edit.viewStart,edit.viewWidth=start,box.w
  local caretX=x+width(edit.text:sub(start,edit.caret-1))
  rect(box.x,box.y,box.w,box.h,style.surface_input)
  local lo,hi=math.min(edit.caret,edit.anchor or edit.caret),math.max(edit.caret,edit.anchor or edit.caret)
  if hi>start and lo~=hi then
    local low=x+width(edit.text:sub(start,math.max(start,lo)-1))
    local high=math.min(box.x+box.w-2,x+width(edit.text:sub(start,hi-1)))
    if high>low then rect(low,box.y+1,high-low,box.h-2,style.state_selected) end
  end
  color(style.state_focus) gfx.rect(box.x,box.y,box.w,box.h,0)
  text(x,box.y+1,edit.text:sub(start),style.text_primary,box.w-6)
  if not full and math.floor(now*2)%2==0 then
    color(style.accent_action) gfx.line(caretX,box.y+3,caretX,box.y+box.h-3)
  end
end
local function folderEditCaret(e,box,x,shift)
  local start=e.viewStart or 1
  local old=e.caret
  local point=x-(box.x+3)
  for pos in utf8.codes(e.text:sub(start)) do
    local i=start+pos-1
    local next=nextChar(e.text,i)
    local low,high=gfx.measurestr(e.text:sub(start,i-1)),gfx.measurestr(e.text:sub(start,next-1))
    if point<(low+high)*.5 then e.caret=i break end
    e.caret=next
  end
  if shift then e.anchor=e.anchor or old else e.anchor=nil end
end
function UI:context(e,x,y)
  self.rowsOwned=false
  local pick=menu(x,y,"Open|"..(e.folder and "#" or "").."Insert at cursor|Rename|Label|Move to Root|"..
    (e.path and "Remove footage" or e.folder and "Delete empty folder|New folder inside" or "#Delete empty folder|Show composition uses")..(e.path and "|Show Root uses|Replace panel source for future insertions|Apply label to matching items|Insert linked Video + Sound|Insert native Sound" or ""))
  if e.folder and pick==7 then self:createFolder(folderTarget(self.path,e))
  elseif pick==1 then self:open(e)
  elseif pick==2 then self:insert(e)
  elseif pick==3 then
    if e.folder then self:renameFolder(e) else self.data:rename(e.id,input("Name",e.name)) end
  elseif pick==4 then self:label(e,x,y)
  elseif pick==5 then self.data:move(e.id,"")
  elseif pick==6 and not self.data:remove(e.id) then self:show("Only empty folders and unused footage can be removed")
  elseif pick==10 or pick==11 then self:insert(e,0,nil,pick-8)
  elseif pick==7 and not e.folder and not e.path then
    local locations=command("uses",e.id)
    r.ShowMessageBox(locations~="" and locations or "Unused composition","Composition uses",0)
  elseif pick==7 and e.path then
    indexUses(self.root,self.data.entries)
    local list={}
    for i,t in ipairs(e.locations) do list[i]=r.format_timestr_pos(t,"",5) end
    r.ShowMessageBox(#list>0 and table.concat(list,"\n") or "No matching Root items","Root positions / "..e.name,0)
  elseif pick==8 and e.path then
    local ok,path=r.GetUserFileNameForRead(e.path,"Replace panel source only","")
    if ok and valid(path) then
      local src=r.PCM_Source_CreateFromFile(path)
      if not src then self:show("Cannot open media") return end
      local length,qn=r.GetMediaSourceLength(src)
      r.PCM_Source_Destroy(src)
      if qn then self:show("Unsupported media") return end
      for _,other in pairs(self.data.entries) do
        if other~=e and other.path and pathKey(other.path)==pathKey(path) then self:show("Already imported") return end
      end
      e.path,e.duration=path,length>0 and length or 5
      self.data:save(e)
      self.nextRead=0
    end
  elseif pick==9 and e.path then
    local c=colors[e.label+1]
    r.Undo_BeginBlock2(self.root)
    for i=0,r.CountMediaItems(self.root)-1 do
      local item=r.GetMediaItem(self.root,i)
      local take=r.GetActiveTake(item)
      local src=take and r.GetMediaItemTake_Source(take)
      if src and pathKey(r.GetMediaSourceFileName(src,""))==pathKey(e.path) then
        r.SetMediaItemInfo_Value(item,"I_CUSTOMCOLOR",e.label==0 and 0 or r.ColorToNative(c>>16,c>>8&255,c&255)|0x1000000)
      end
    end
    r.Undo_EndBlock2(self.root,"Apply footage label",-1)
    if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(5) end
    r.UpdateArrange()
  end
end
local function dock()
  local state=gfx.dock(-1)
  if state&1~=0 then gfx.dock(0) else gfx.dock(state|1) end
end
function UI:setSort(key,desc)
  if self.key==key and self.desc==desc then return end
  self.key,self.desc,self.scroll=key,desc,0
end
function UI:sortMenu(x,y)
  self.rowsOwned=false
  local options={}
  for _,field in ipairs(sortFields) do
    options[#options+1]=(self.key==field[1] and "!" or "")..field[2]
  end
  options[#options+1]=(not self.desc and "!" or "").."Ascending"
  options[#options+1]=(self.desc and "!" or "").."Descending"
  local action=sortAction(menu(x,y,table.concat(options,"|")))
  if action=="ascending" then self:setSort(self.key,false)
  elseif action=="descending" then self:setSort(self.key,true)
  elseif action then self:setSort(action,self.desc) end
end
function UI:av(x,y)
  self.rowsOwned=false
  local n=menu(x,y,"Link selected pair|Unlink selected pair|Show sync offset|Sync Sound to Video||Attach preview proxy to selected Video|Detach preview proxy|Toggle automatic dissolves|Show status")
  if n>=1 and n<=4 then self:show(pairCommand(n))
  elseif n==5 or n==6 then
    local item=r.GetSelectedMediaItem(0,0)
    local take=item and r.GetActiveTake(item)
    if r.CountSelectedMediaItems(0)~=1 or not take or not video(r.GetMediaItemTrack(item)) then
      self:show("Select one Video item") return
    end
    local ok,path=true,""
    if n==5 then ok,path=r.GetUserFileNameForRead("","Choose matching proxy (timing and aspect must match)","") end
    if ok then
      r.Undo_BeginBlock2(0)
      r.GetSetMediaItemTakeInfo_String(take,"P_EXT:ReaMier.preview_proxy",path,true)
      r.Undo_EndBlock2(0,"Change preview proxy",-1)
      if r.ReaMier_RecordPanelEvent then r.ReaMier_RecordPanelEvent(6) end
      r.UpdateArrange()
      self:show("Check active proxy count in Status")
    end
  elseif n==7 or n==8 then
    local cmd=r.NamedCommandLookup(n==7 and "_REAMIER_TOGGLE_AUTO_DISSOLVE" or "_REAMIER_STATUS")
    if cmd>0 then r.Main_OnCommand(cmd,0) end
  end
end
function UI:action(id,x,y)
  self.rowsOwned=false
  if id=="root" then self:go("")
  elseif id=="folder" then self:createFolder(folderTarget(self.path,nil))
  elseif id=="find" then self:setQuery(input("Search all",self.query))
  elseif id=="import" then
    local ok,file=r.GetUserFileNameForRead("","Import footage","")
    if ok and not self.data:import(file,self.path) then self:show("Unsupported footage") end
  elseif id=="more" then
    local roomy=densityPitch(densityPreference())~=compactPitch
    local pick=menu(x,y,"Root|New folder|Find|Import footage|"..
      (gfx.dock(-1)&1==1 and "Float" or "Dock").."|A/V and proxy|"..
      (roomy and "" or "!").."Compact rows|"..(roomy and "!" or "").."Comfortable rows")
    if pick>=1 and pick<=4 then self:action(({"root","folder","find","import"})[pick],x,y)
    elseif pick==5 then dock() elseif pick==6 then self:av(x,y)
    elseif pick==7 then self:setDensity("compact")
    elseif pick==8 then self:setDensity("comfortable") end
  end
end
function UI:press(e,x,y,now,buttons,rowGeometry,rows)
  self.rowsOwned=false
  self.status=nil
  local button=buttonAt(buttons,x,y)
  local field,direction=sortLayout(gfx.w,gfx.h)
  if button then self:action(button.id,x,y)
  elseif inside(folderFooter(gfx.w,gfx.h),x,y) then self:createFolder(folderTarget(self.path,nil))
  elseif inside(field,x,y) then self:sortMenu(x,y)
  elseif inside(direction,x,y) then self:setSort(self.key,not self.desc)
  elseif gfx.h>=folderBar and y>=topBar and y<folderBar then
    if self.query~="" then self:setQuery("")
    else
      local folder=self.data.entries[self.path]
      if folder then self:go(folder.parent) end
    end
  elseif e then
    self.rowsOwned=true
    if inside(rowGeometry.disclosure,x,y) then self:toggleFolder(e,gfx.mouse_cap&4~=0,rows)
    elseif inside(rowGeometry.swatch,x,y) then self:label(e,x,y)
    elseif gfx.mouse_cap&4~=0 then
      self.multi[e.id]=not self.multi[e.id] or nil
      self.selected=nil
    elseif self.selected==e.id and self.click and now-self.click<0.35 then
      if not e.folder then self:open(e)
      elseif x>=rowGeometry.textX then self:renameFolder(e) end
      self.click=nil
    else
      if not self.multi[e.id] then self.multi={[e.id]=true} end
      self.selected,self.click,self.drag=e.id,now,{id=e.id,x=x,y=y}
    end
  end
end
function UI:draw()
  local key,unicode=gfx.getchar()
  if key<0 then return false end
  style=appearance.read(r)
  -- REAPER owns native activation; do not focus the panel just to repaint it.
  local windowFlags=gfx.getchar(65537)
  local focused=windowFlags>=0 and (windowFlags&7)==7
  local root=r.ReaMier_ProjectRoot(0)
  if not root then gfx.quit() return false end
  local now=r.time_precise()
  if root~=self.root then self:cancelFolderEdit() self:go("") self.drag=nil self.root=root self.nextRead=0 self.expanded={} end
  local editing=self.folderEdit~=nil
  if self.folderEdit and (not self:folderScope(self.folderEdit) or self.folderEdit.focused and not focused) then
    self:cancelFolderEdit() self.rowsOwned=false
  end
  if now>=self.nextRead then
    local change=r.GetProjectStateChangeCount(root)
    if self.nextRead==0 or change~=self.change then
      self.data=Panel.load(root)
      self.change=change
      if not self.data.entries[self.path] then self.path="" end
    end
    self.nextRead=now+0.25
  end
  local n=0
  while true do
    local ok,path=gfx.getdropfile(n)
    if ok~=1 then break end
    if not editing and not self.data:import(path,self.path) then self:show("Cannot import "..path) end
    n=n+1
  end
  if n>0 then gfx.getdropfile(-1) end
  local w,h=gfx.w,gfx.h
  if self.folderEdit and focused then
    self.folderEdit.focused=true
    if h>=rowsTop+statusH+(self.pitch or compactPitch) and w>=35 then
      self:folderEditKey(key,unicode,gfx.mouse_cap)
    elseif key==27 then self:cancelFolderEdit() end
  end
  local rows,depths=self:displayRows()
  local x,y,cap=gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap
  if not focused then self.rowsOwned=false end
  local function previewFooter(e)
    return e and e.path and h>=280 and 76 or 0
  end
  local rowH=densityPitch(densityPreference())
  local oldPitch=self.pitch or compactPitch
  if oldPitch~=rowH and self.selected then
    local oldLimit=math.max(0,(h-rowsTop-statusH-previewFooter(self.data.entries[self.selected]))//oldPitch)
    for i=self.scroll+1,math.min(#rows,self.scroll+oldLimit) do
      if rows[i].id==self.selected then self.reveal,self.keyReveal=self.selected,true break end
    end
  end
  self.pitch=rowH
  local hasRows=h>=rowsTop+statusH+rowH and #rows>0
  if not editing and key==9 and keyReady(focused,hasRows,cap) and not self.drag then self.rowsOwned=true end
  if not editing and not self.drag and keyReady(focused,hasRows and self.rowsOwned~=false,cap) then
    if self:rowsKey(key,rows) then
      rows,depths=self:displayRows()
    end
  end
  local preview=self.data.entries[self.selected]
  local footer=previewFooter(preview)
  local limit=math.max(0,(h-rowsTop-statusH-footer)//rowH)
  if self.reveal and limit>0 then
    for index,e in ipairs(rows) do
      if e.id==self.reveal and (index<=self.scroll or index>self.scroll+limit) then
        self.scroll=self.keyReveal and keepVisible(#rows,index,self.scroll,limit) or index-1
        break
      end
    end
    self.reveal,self.keyReveal=nil,nil
  end
  self.scroll=math.max(0,math.min(math.max(0,#rows-limit),self.scroll-(self.folderEdit and 0 or gfx.mouse_wheel//120*3)))
  gfx.mouse_wheel=0
  local index=(y-rowsTop)//rowH+1
  local hover=x>=0 and x<w and index>0 and index<=limit and rows[index+self.scroll] or nil
  local hoverGeometry=hover and treeRow(w,rowsTop+(index-1)*rowH,depths[hover.id] or 0,hover.folder and self.query=="",rowH)
  local buttons=h>=topBar and toolbar(w) or {}
  local hot=buttonAt(buttons,x,y)
  local wide=w>=480
  rect(0,0,w,h,style.surface_panel)
  if h>=topBar then
    rect(0,0,w,topBar,style.surface_raised)
    if focused then rect(0,0,w,2,style.state_focus) end
  end
  for _,b in ipairs(buttons) do
    if hot==b then rect(b.x,2,b.w,topBar-4,style.state_hover) end
    text(b.x+4,5,b.label,b.id=="find" and style.accent_action or style.text_primary,b.w-6)
  end
  local folder=self.data.entries[self.path]
  if h>=folderBar and self.query~="" then
    text(8,topBar+5,"Search: "..self.query,style.text_primary,w-74)
    text(math.max(w-63,6),topBar+5,"Clear",style.accent_action,60)
  elseif h>=folderBar then
    text(8,topBar+5,(folder and "<  " or "")..folderPath(self.data,self.path),style.text_secondary,w-16)
  end
  local editor=r.EnumProjects(-1,"")~=root
  if h>=rowsTop then
    rect(0,folderBar,w,rowsTop-folderBar,style.surface_raised)
    rect(0,rowsTop-1,w,1,style.line_divider)
    local field,direction=sortLayout(w,h)
    if field then
      if inside(field,x,y) then rect(field.x,field.y,field.w,field.h,style.state_hover) end
      local caption=self.key
      for _,item in ipairs(sortFields) do if self.key==item[1] then caption=item[2] break end end
      text(field.x+4,folderBar+3,"Sort: "..caption,style.text_primary,field.w-19)
      color(style.text_secondary)
      local cx=field.x+field.w-9
      gfx.line(cx-3,folderBar+10,cx,folderBar+13)
      gfx.line(cx,folderBar+13,cx+3,folderBar+10)
    end
    if direction then
      if inside(direction,x,y) then rect(direction.x,direction.y,direction.w,direction.h,style.state_hover) end
      text(direction.x+5,folderBar+3,self.desc and "Desc" or "Asc",style.text_secondary,direction.w-9)
    end
    if wide then text(w-122,folderBar+3,"Seconds     Uses",style.text_secondary,118) end
  end
  local editBox
  for i=1,limit do
    local e=rows[i+self.scroll]
    if not e then break end
    local top=rowsTop+(i-1)*rowH
    local center=top+(rowH-compactPitch)//2
    local geometry=treeRow(w,top,depths[e.id] or 0,e.folder and e.id~=draftFolder and self.query=="",rowH)
    if self.selected==e.id or self.multi[e.id] then
      rect(0,top,w,rowH,style.state_selected)
      rect(0,top,2,rowH,style.accent_action)
    elseif hover==e then rect(0,top,w,rowH,style.state_hover) end
    if i%2==0 and not (self.selected==e.id or self.multi[e.id] or hover==e) then rect(0,top,w,rowH,style.surface_raised) end
    local disclosure=geometry.disclosure
    if disclosure and disclosure.w>=10 then
      if inside(disclosure,x,y) then rect(disclosure.x,top+1,disclosure.w,rowH-2,style.state_selected) end
      color(style.text_secondary)
      local x0,y0=disclosure.x+2,center+6
      if self.expanded[e.id] then gfx.triangle(x0,y0,x0+9,y0,x0+4.5,y0+6)
      else gfx.triangle(x0+1,y0-1,x0+1,y0+8,x0+7,y0+3.5) end
    end
    if geometry.swatch.w>=8 then rect(geometry.swatch.x+2,center+5,8,8,colors[1+e.label]) end
    if geometry.icon.w>=14 then typeIcon(e,geometry.icon.x,center+1) end
    local available=w-geometry.textX-(wide and 126 or 4)
    local unavailable=e.offline and available>=116
    if unavailable then text(w-(wide and 186 or 60),center+1,"Offline",style.status_error,56) end
    if self.folderEdit and self.folderEdit.visibleId==e.id then
      editBox=folderEditBox(geometry,top,rowH,w,available)
      drawFolderEdit(self.folderEdit,editBox,now)
    else
      text(geometry.textX,center+1,(e.offline and not unavailable and "! " or "")..e.name,style.text_primary,available-(unavailable and 58 or 0))
    end
    if wide and not e.folder then
      text(w-122,center+1,("%.2f"):format(e.duration),style.text_secondary,73)
      text(w-42,center+1,tostring(e.uses),style.text_secondary,38)
    end
    if focused and not self.folderEdit and self.rowsOwned~=false and self.selected==e.id and not self.drag and w>5 then
      color(style.state_focus) gfx.rect(2,top+1,w-3,rowH-2,0)
    end
  end
  if #rows==0 and limit>0 then
    text(8,rowsTop+7,self.query~="" and "No matching assets." or "Import footage or create a folder.",style.text_secondary,w-16)
  end
  if footer>0 then
    local kind=assetType(preview)
    if self.previewPath~=preview.path then
      self.previewPath=preview.path
      -- The media kind describes the source; native gfx thumbnails are narrower.
      self.image=Panel.previewType(preview.path)=="image" and gfx.loadimg(0,preview.path)==0
    end
    local top=h-statusH-footer
    rect(0,top,w,72,style.surface_raised)
    if self.image then
      local iw,ih=gfx.getimgdim(0)
      if iw>0 and ih>0 then
        local scale=math.min(92/iw,66/ih)
        gfx.blit(0,1,0,0,0,iw,ih,4,top+3,iw*scale,ih*scale)
      end
    else text(8,top+22,kind:upper()) end
    text(104,top+4,preview.name)
    text(104,top+26,preview.path,style.text_secondary)
    text(104,top+48,"Root items: "..preview.uses.."   /   "..(preview.offline and "Offline" or "Online"))
  end
  local drag=self.drag
  local target
  if key~=27 and drag and (math.abs(x-drag.x)+math.abs(y-drag.y)>5) then
    local e=self.data.entries[drag.id]
    if e then
      target=self:dropTarget(e,hover,index,buttons,x,y)
      if cap&1==0 then self:drop(e,target,x,y)
      elseif target and target.box[3]>2 then
        local b=target.box
        color(target.allowed and style.state_focus or style.status_error)
        gfx.rect(b[1],b[2],b[3],b[4],0)
      end
    end
  end
  local info=self.folderEdit and "Enter: save   Esc: cancel" or target and (target.allowed and ("Move to "..folderPath(self.data,target.folder)) or "Cannot move to this folder")
  if not info and hoverGeometry and inside(hoverGeometry.disclosure,x,y) then
    info=(self.expanded[hover.id] and "Collapse" or "Expand").." folder / Ctrl: all folders"
  end
  if not info and self.query~="" and hover then info=folderPath(self.data,hover.parent) end
  if not info and hover then
    local kind=assetType(hover)
    info=kind.." / "..hover.name..(hover.offline and " / Offline" or "")
  end
  if h>=rowsTop+statusH then
    rect(0,h-statusH,w,statusH,style.surface_raised)
    local create=folderFooter(w,h)
    local overCreate=inside(create,x,y)
    if not info and overCreate then info="New folder in "..folderPath(self.data,self.path) end
    text(8,h-statusH+3,self.status or info or (#rows.." items"..(editor and " / Editor: save Root" or "")),
      (self.status and self.statusIsError or target and not target.allowed) and style.status_error or style.text_secondary,w-(create and 44 or 16))
    if create then
      rect(create.x,create.y,create.w,create.h,overCreate and style.state_selected or style.surface_panel)
      typeIcon({folder=true},create.x+3,create.y+1)
      color(style.accent_action)
      gfx.line(create.x+16,create.y+12,create.x+22,create.y+12)
      gfx.line(create.x+19,create.y+9,create.x+19,create.y+15)
    end
  end
  local pointer=(cap&1~=0 and self.cap&1==0) or (cap&2~=0 and self.cap&2==0)
  if self.folderEdit and editing and pointer then
    if not inside(editBox,x,y) then self:cancelFolderEdit()
    elseif cap&1~=0 then folderEditCaret(self.folderEdit,editBox,x,cap&8~=0) end
  elseif not editing and not self.folderEdit then
    if cap&1==1 and self.cap&1==0 then self:press(hover,x,y,now,buttons,hoverGeometry,rows) end
    if cap&2==2 and self.cap&2==0 and hover then self:context(hover,x,y) end
  end
  local cancelled=key==27 and drag~=nil
  if cap&1==0 or cancelled then self.drag=nil end
  if cancelled then self.click=nil
  elseif not editing and not self.folderEdit and focused and cap&67==0 then
    if (key==27 or key==8) and self.query~="" then self:setQuery("")
    elseif key==6 then self:action("find",x,y)
    elseif key==19 then r.Main_OnCommand(40026,0)
    elseif key==8 and folder then self:go(folder.parent) end
  end
  self.cap=cap
  gfx.update()
  return true
end
function Panel.start(run)
  local self=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0,expanded={}},UI)
  local openPanel=assert(loadfile(directory.."workspace.lua"))("layout")
  local panelVisible,savePanel=openPanel("project","ReaMier Project",408,480)
  gfx.setfont(1,"Arial",13)
  if run then
    r.SetExtState("ReaMier.UI","project","1",false)
  r.atexit(function() r.SetExtState("ReaMier.UI","project","",false) savePanel() gfx.quit() end)
    local function loop() if not panelVisible() then return end if self:draw() then r.defer(loop) end end
    loop()
  end
  return self
end
if ...=="test" then Panel.UI=UI return Panel end
Panel.start(true)
