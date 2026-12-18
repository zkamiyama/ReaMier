-- SPDX-License-Identifier: Unlicense
-- @description ReaMier Project
-- @noindex
local r=reaper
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
function Panel:rows(parent,key,desc,query)
  local result={}
  for _,e in pairs(self.entries) do
    if (not query or query=="") and e.parent==parent or
      query and query~="" and e.name:lower():find(query:lower(),1,true) then result[#result+1]=e end
  end
  table.sort(result,function(a,b)
    if a.folder~=b.folder then return a.folder==true end
    local x,y=a[key],b[key]
    if key=="name" then x,y=x:lower(),y:lower() end
    if x==y then return a.id<b.id end
    if desc then return x>y end
    return x<y
  end)
  return result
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
  if self:save(e) then return id end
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
    return "Cannot place footage"
  end
  local group=mode==2 and freshGroup() or 0
  r.SelectAllMediaItems(0,false)
  for _,item in ipairs(created) do
    r.SetMediaItemInfo_Value(item,"I_GROUPID",group)
    r.SetMediaItemSelected(item,true)
  end
  r.Undo_EndBlock2(0,"Insert Project footage",-1)
  r.UpdateArrange()
  return ""
end
local UI={}
UI.__index=UI
local function color(rgb)
  gfx.set((rgb>>16)/255,((rgb>>8)&255)/255,(rgb&255)/255,1)
end
local function rect(x,y,w,h,c) color(c) gfx.rect(x,y,w,h,1) end
local function text(x,y,s,c,w)
  color(c or 0xe1e5ed)
  gfx.x,gfx.y=x,y
  gfx.drawstr(s,0,x+math.max(0,w or gfx.w-x),y+22)
end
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
end
function UI:show(error)
  self.status=error~="" and error or nil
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
function UI:drop(e,target,x,y)
  if x>=0 and y>=0 and x<gfx.w and y<gfx.h then
    local folder
    if y<30 then folder=""
    elseif y<58 then folder=self.data.entries[self.path] and self.data.entries[self.path].parent or ""
    elseif target and target.folder then folder=target.id end
    if folder then
      local ids=self.multi[e.id] and self.multi or {[e.id]=true}
      if not self.data:canMoveAll(ids,folder) then self:show("Invalid folder selection") return end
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
  local choice=menu(x,y,labels)
  if choice>0 then
    for id in pairs(self.multi[e.id] and self.multi or {[e.id]=true}) do self.data:label(id,choice-1) end
  end
end
function UI:context(e,x,y)
  local pick=menu(x,y,"Open|"..(e.folder and "#" or "").."Insert at cursor|Rename|Label|Move to Root|"..
    (e.path and "Remove footage" or e.folder and "Delete empty folder" or "#Delete empty folder|Show composition uses")..(e.path and "|Show Root uses|Replace panel source for future insertions|Apply label to matching items|Insert linked Video + Sound|Insert native Sound" or ""))
  if pick==1 then self:open(e)
  elseif pick==2 then self:insert(e)
  elseif pick==3 then self.data:rename(e.id,input("Name",e.name))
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
    r.UpdateArrange()
  end
end
local function dock()
  local state=gfx.dock(-1)
  if state&1~=0 then gfx.dock(0) else gfx.dock(state|1) end
end
local sortKeys={"name","label","duration","uses"}
function UI:press(e,x,y,now)
  self.status=nil
  if y<30 then
    if x<74 then self:go("")
    elseif x<148 then self.data:folder(input("Folder name","New folder"),self.path)
    elseif x<209 then self.query=input("Search all",self.query) or self.query self.scroll=0
    elseif x<267 then dock()
    elseif x>=332 then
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
          r.UpdateArrange()
          self:show("Check active proxy count in Status")
        end
      elseif n==7 or n==8 then
        local cmd=r.NamedCommandLookup(n==7 and "_REAMIER_TOGGLE_AUTO_DISSOLVE" or "_REAMIER_STATUS")
        if cmd>0 then r.Main_OnCommand(cmd,0) end
      end
    else
      local ok,file=r.GetUserFileNameForRead("","Import footage","")
      if ok and not self.data:import(file,self.path) then self:show("Unsupported footage") end
    end
  elseif y<58 then self:go(self.data.entries[self.path] and self.data.entries[self.path].parent or "")
  elseif y<84 then
    local n=menu(x,y,"Name|Label|Duration|Uses||Reverse order")
    if n==5 then self.desc=not self.desc elseif n>0 then self.key=sortKeys[n] end
    self.scroll=0
  elseif e then
    if x<26 then self:label(e,x,y)
    elseif gfx.mouse_cap&4~=0 then
      self.multi[e.id]=not self.multi[e.id] or nil
      self.selected=nil
    elseif self.selected==e.id and now-self.click<0.35 then self:open(e) self.click=0
    else
      if not self.multi[e.id] then self.multi={[e.id]=true} end
      self.selected,self.click,self.drag=e.id,now,{id=e.id,x=x,y=y}
    end
  end
end
function UI:draw()
  local key=gfx.getchar()
  if key<0 then return false end
  local root=r.ReaMier_ProjectRoot(0)
  if not root then gfx.quit() return false end
  local now=r.time_precise()
  if root~=self.root then self:go("") self.drag=nil self.root=root self.nextRead=0 end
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
    if not self.data:import(path,self.path) then self:show("Cannot import "..path) end
    n=n+1
  end
  if n>0 then gfx.getdropfile(-1) end
  local rows=self.data:rows(self.path,self.key,self.desc,self.query)
  local w,h=gfx.w,gfx.h
  local preview=self.data.entries[self.selected]
  local footer=preview and preview.path and h>=280 and 76 or 0
  local limit=math.max(0,(h-112-footer)//26)
  self.scroll=math.max(0,math.min(math.max(0,#rows-limit),self.scroll-gfx.mouse_wheel//120*3))
  gfx.mouse_wheel=0
  local x,y,cap=gfx.mouse_x,gfx.mouse_y,gfx.mouse_cap
  local index=(y-84)//26+1
  local hover=x>=0 and x<w and index>0 and index<=limit and rows[index+self.scroll] or nil
  rect(0,0,w,h,0x202328)
  rect(0,0,w,30,0x333840)
  text(10,6,"Project",0x90caff) text(79,6,"+ Folder") text(155,6,"Find") text(213,6,gfx.dock(-1)&1==1 and "Float" or "Dock")
  text(270,6,"Import") text(336,6,"A/V")
  local folder=self.data.entries[self.path]
  local editor=r.EnumProjects(-1,"")~=root
  if w>310 then text(w-148,36,editor and "Editor / Save Root" or "Root / 8-bit SDR",0xffd797) end
  text(10,36,self.query~="" and "Clear search   /   "..self.query or folder and "<  "..folder.name or "Root",0xa8bdd4,w-166)
  rect(0,58,w,26,0x2b3037)
  text(10,62,"Sort   "..self.key..(self.desc and "  v" or "  ^"),0xb8c6d6)
  if w>300 then text(w-132,62,"Seconds      Uses",0xb8c6d6) end
  for i=1,limit do
    local e=rows[i+self.scroll]
    if not e then break end
    local top=84+(i-1)*26
    if hover==e or self.selected==e.id or self.multi[e.id] then rect(0,top,w,25,hover==e and 0x394553 or 0x295279) end
    rect(10,top+7,12,12,colors[1+e.label])
    text(32,top+4,e.folder and "+  "..e.name or e.path and (e.offline and "[Offline] " or ">  ")..e.name or e.name,e.folder and 0xffd797 or 0xe1e5ed,w-(w>300 and 172 or 36))
    if w>300 and not e.folder then text(w-132,top+4,("%.2f"):format(e.duration)) text(w-47,top+4,tostring(e.uses)) end
  end
  if #rows==0 then text(12,100,"Pre-compose items or add a folder.",0x97a5b5) end
  if footer>0 then
    local kind=Panel.previewType(preview.path)
    if self.previewPath~=preview.path then
      self.previewPath=preview.path
      self.image=kind=="image" and gfx.loadimg(0,preview.path)==0
    end
    local top=h-100
    rect(0,top,w,72,0x272c32)
    if self.image then
      local iw,ih=gfx.getimgdim(0)
      if iw>0 and ih>0 then
        local scale=math.min(92/iw,66/ih)
        gfx.blit(0,1,0,0,0,iw,ih,4,top+3,iw*scale,ih*scale)
      end
    else text(8,top+22,kind:upper()) end
    text(104,top+4,preview.name)
    text(104,top+26,preview.path,0xbac7d5)
    text(104,top+48,"Root items: "..preview.uses.."   /   "..(preview.offline and "Offline" or "Online"))
  end
  rect(0,h-27,w,27,0x30363e)
  text(10,h-22,self.status or (#rows.." items   /   Drag to folder or Arrange"),self.status and 0xffb5a0 or 0xbac7d5)
  if cap&1==1 and self.cap&1==0 then self:press(hover,x,y,now) end
  if cap&2==2 and self.cap&2==0 and hover then self:context(hover,x,y) end
  local drag=self.drag
  if drag then
    local e=self.data.entries[drag.id]
    if e and (math.abs(x-drag.x)+math.abs(y-drag.y)>5) then
      if cap&1==0 then self:drop(e,hover,x,y)
      else text(x+10,y+10,e.name,0xffd797) end
    end
    if cap&1==0 then self.drag=nil end
  end
  local selected=self.data.entries[self.selected]
  if key==13 and selected then self:open(selected)
  elseif key==27 then self:go(self.path) self.drag=nil
  elseif key==19 then r.Main_OnCommand(40026,0)
  elseif key==8 then self:go(folder and folder.parent or "") end
  self.cap=cap
  gfx.update()
  return true
end
function Panel.start(run)
  local self=setmetatable({key="name",desc=false,cap=0,click=0,nextRead=0},UI)
  local lastMode=r.GetExtState("ReaMier.UI","mode")
  local function defaultDock(mode)
    local stored=tonumber(r.GetExtState(section,"dock."..mode))
    if stored then return stored end
    local legacy=tonumber(r.GetExtState(section,"dock"))
    if legacy and mode~="Compositing" then return legacy end
    if not r.DockGetPosition then return 0 end
    local side=mode=="Compositing" and 3 or 1
    for i=0,15 do if r.DockGetPosition(i)==side then return i*256+1 end end
    return 0
  end
  local function panelVisible()
    local mode=r.GetExtState("ReaMier.UI","mode")
    if mode=="Audio" then return false end
    if mode~=lastMode then
      r.SetExtState(section,"dock."..lastMode,tostring(gfx.dock(-1)),true)
      lastMode=mode
      gfx.dock(defaultDock(mode))
    end
    return true
  end
  gfx.init("ReaMier Project",408,480,defaultDock(lastMode))
  gfx.setfont(1,"Arial",15)
  if run then
    r.SetExtState("ReaMier.UI","project","1",false)
  r.atexit(function() r.SetExtState("ReaMier.UI","project","",false) r.SetExtState(section,"dock."..lastMode,tostring(gfx.dock(-1)),true) gfx.quit() end)
    local function loop() if not panelVisible() then return end if self:draw() then r.defer(loop) end end
    loop()
  end
  return self
end
if ...=="test" then return Panel end
Panel.start(true)
