-- World builder windows. Picking, gizmo and undo are in the client (CWorldBuilder); this file draws the
-- windows and keeps the SceneEditor tables up to date the way sceneedit.lua does after a menu move.

if WorldBuilder == nil then
	-- the snap check boxes are UI:SAVE:WORLD_BUILDER leaves (world_builder.xml); the steps are numbers, which
	-- the leaves cannot hold, so they start again each session
	WorldBuilder = {
		moveStep = 1,
		rotateStep = 15,
		tab = "selection",
		openHeight = {},
		openMinHeight = {},
		objects = {}
	}
end

-- palette lines rendered at once; the search narrows the list
local PaletteLines = 200

local function T(key)
	return i18n.get(key):toUtf8()
end

local function escape(text)
	return (tostring(text):gsub("&", "&amp;"):gsub("<", "&lt;"):gsub(">", "&gt;"):gsub('"', "&quot;"))
end

local function link(label, action)
	return '<a href="ah:lua:'..escape(action)..'">'..label..'</a>'
end

-- a name from Ark or a file name as a Lua string literal inside a link action
local function quote(text)
	return string.format("%q", text)
end

local function row(label, value)
	return "<tr><td>"..label.."</td><td>"..value.."</td></tr>"
end

local function warning(html)
	return "<font color='#ff6060'>"..html.."</font>"
end

local function message(key)
	displaySystemInfo(i18n.get(key), "SYS")
end

-- edits of the context menu
local Edits = {
	{"uiWbDelete", "runAH(nil, 'world_builder_edit', 'delete')"}, {"uiWbDuplicate", "WorldBuilder:duplicate()"},
	{"uiWbDrop", "runAH(nil, 'world_builder_edit', 'drop')"}, {"uiWbParent", "runAH(nil, 'world_builder_edit', 'parent')"},
	{"uiWbUnparent", "runAH(nil, 'world_builder_edit', 'unparent')"}, {"uiWbFocus", "runAH(nil, 'world_builder_edit', 'focus')"}
}

local function toggle(label, on, action)
	return link((on and "[x] " or "[ ] ")..label, action)
end

local function vector(v)
	return string.format("%.2f %.2f %.2f", v.x, v.y, v.z)
end

local Window = "ui:interface:world_builder:content:"

local function option(name)
	return getDbProp("UI:SAVE:WORLD_BUILDER:"..name) == 1
end

local function showSteps(self)
	getUI(Window.."move_step:eb").input_string = tostring(self.moveStep)
	getUI(Window.."rotate_step:eb").input_string = tostring(self.rotateStep)
end

-- SceneEditor:init comes with Ark's scene page; before it the scene form has nowhere to go
function WorldBuilder:hasArk()
	return SceneEditor.baseUrl ~= nil
end

function WorldBuilder:onOpen()
	showSteps(self)
	self:applySnap()
	self:showWindow("world_builder")
	self:refresh()
end

-- a window saved closed comes back at its minimum height, which is the open one
function WorldBuilder:showWindow(id)
	local window = getUI("ui:interface:"..id)
	window.active = true
	if not window.opened and self.openMinHeight[id] == nil then
		self:onCollapse(id)
	end
end

function WorldBuilder:onClose()
	self.placing = nil
	getUI("ui:interface:world_builder").active = false
	getUI("ui:interface:world_builder_palette").active = false
end

function WorldBuilder:applySnap()
	setWorldBuilderSnap(option("GRID"), self.moveStep, self.rotateStep, option("FOLLOW_GROUND"), option("ALIGN_SLOPE"),
		option("SNAP_PIVOTS"), option("SNAP_VERTICES"))
end

-- an empty, zero or unreadable step keeps the last one
function WorldBuilder:setSteps()
	local move = tonumber(getUI(Window.."move_step:eb").input_string)
	local rotate = tonumber(getUI(Window.."rotate_step:eb").input_string)
	if move and move > 0 then
		self.moveStep = move
	end
	if rotate and rotate > 0 then
		self.rotateStep = rotate
	end
	showSteps(self)
	self:applySnap()
end

-- the client passes the fly speed on open and on every wheel notch
function WorldBuilder:setFlySpeed(speed)
	getUI(Window.."speed").hardtext = string.format(T("uiWbFlySpeed"), string.format("%.1f", speed))
end

function WorldBuilder:onTab(tab)
	self.tab = tab
	self:refresh()
end

-- A resizable container keeps its height when closed (CGroupContainer::updateCoords), so its frame would stay as
-- tall as the open window: closed, its height is the header and frame. The container sizes its content to the
-- window less these (content h), which reads 0 while the content is inactive, as it is already here. A window
-- saved closed was never laid out open and keeps its height. A config restore closes a closed window again.
function WorldBuilder:onCollapse(id)
	local window = getUI("ui:interface:"..id)
	local content = getUI("ui:interface:"..id..":content")
	content.active = true
	local frame = -content.h
	content.active = false
	if frame <= 0 or window.pop_min_h == frame then
		return
	end
	self.openHeight[id] = window.h
	self.openMinHeight[id] = self.openMinHeight[id] or window.pop_min_h
	window.pop_min_h = frame
	window.h = frame
end

-- after a relog in the closed state there is no open height: the minimum height of the window brings it back
function WorldBuilder:onExpand(id)
	local minHeight = self.openMinHeight[id]
	if minHeight == nil then
		return
	end
	local window = getUI("ui:interface:"..id)
	window.pop_min_h = minHeight
	window.h = self.openHeight[id]
end

------------------------------------------------------------------------------------------------------------
-- SceneEditor records

-- The record addFromDb decodes, with the values the live instance has now (sceneedit.lua get_html).
function WorldBuilder:shapeRecord(id)
	local shape = SceneEditor.Shapes[id]
	local record = {file = shape.file, group = shape.group, db_id = shape.db_id, setup = {}}
	-- move and rot entries are steps setupShape would apply again on top of the position and rotation below
	for k, v in pairs(shape.setup or {}) do
		if not (k:find("^move ") or k:find("^rot ")) then
			record.setup[k] = v
		end
	end
	record.pos = SceneEditor:get_vector(getShapePos(id))
	record.rot = SceneEditor:get_vector(getShapeRot(id))
	local scaleX, scaleY, scaleZ = getShapeScale(id)
	local colX, colY, colZ = getShapeColPos(id)
	local colSizeX, colSizeY, colSizeZ = getShapeColScale(id)
	record.setup["scale x"] = scaleX
	record.setup["scale y"] = scaleY
	record.setup["scale z"] = scaleZ
	record.setup["col pos x"] = record.pos[1] + colX
	record.setup["col pos y"] = record.pos[2] + colY
	record.setup["col pos z"] = record.pos[3] + colZ
	record.setup["col size x"] = colSizeX
	record.setup["col size y"] = colSizeY
	record.setup["col size z"] = colSizeZ
	record.setup["col orientation"] = getShapeColOrient(id)
	return record
end

-- Same call as addFromDb for a group in edit; nil when the shape cannot be created (addShape gives -1), so the
-- scene never holds a shape the save form would read as zeros.
function WorldBuilder:createShape(record)
	local id = addShape(record.file, record.pos[1], record.pos[2], record.pos[3], "user", 1, true, "", "SceneEditor:show_menu()", false, false, record.setup["textures"] or "", "", false)
	if id < 0 then
		message("uiWbShapeFailed")
		return nil
	end
	rotateShape(id, tostring(record.rot[1]), tostring(record.rot[2]), tostring(record.rot[3]))
	-- url and context stay in the record only: the instance runs an url as Lua on a click, and a scene file can carry any.
	-- The client reads a key up to a zero byte, so only keys of letters and spaces, as setupInstance knows them, pass.
	local setup = {}
	for k, v in pairs(record.setup) do
		if k ~= "url" and k ~= "context" and k:find("^[%a ]+$") then
			setup[k] = v
		end
	end
	setupShape(id, setup)
	SceneEditor.Shapes[id] = record
	table.insert(SceneEditor.Groups[record.group], id)
	return id
end

-- set_modified without its side effects: it adds a shape while repeatAdd is set and opens the preview window.
function WorldBuilder:markModified(group, id)
	local shape = SceneEditor.Shapes[id]
	if shape and shape.modified ~= "added" then
		shape.modified = "modified"
	end
	-- the scene form reads every shape from its live instance, so a group with a missing one is never saved
	if hasWorldBuilderMissingShapes() then
		return
	end
	SceneEditor.Groups[group].props.modified = true
	SceneEditor.HaveUpdate = true
end

-- once per finished action: the scene form encodes every shape of the scene, so it waits while one is missing
function WorldBuilder:updateForm()
	if SceneEditor.HaveUpdate and self:hasArk() and not hasWorldBuilderMissingShapes() then
		SceneEditor:get_html(T("uiWbUpdated"))
	end
end

function WorldBuilder:shapeEdited(id)
	local shape = SceneEditor.Shapes[id]
	if shape then
		self:markModified(shape.group, id)
	end
end

-- Called by the builder for delete and undo; returns the record that restoreShape takes back.
function WorldBuilder:removeShape(id)
	local record = self:shapeRecord(id)
	deleteShape(id)
	local group = SceneEditor.Groups[record.group]
	for k, groupShapeId in pairs(group) do
		if groupShapeId == id then
			group[k] = nil
		end
	end
	SceneEditor.Shapes[id] = nil
	self:markModified(record.group, nil)
	return Json.encode(record)
end

function WorldBuilder:restoreShape(json)
	local record = Json.decode(json)
	if SceneEditor.Groups[record.group] == nil then
		return
	end
	-- Json writes every number with decimals; the id goes to Ark and the scene file as an integer
	record.db_id = math.floor(record.db_id)
	local id = self:createShape(record)
	if id then
		self:markModified(record.group, id)
	end
end

function WorldBuilder:editGroup()
	if SceneEditor.LastEditedGroup then
		return SceneEditor.LastEditedGroup
	end
	for name, group in pairsByKeys(SceneEditor.Groups) do
		if group.props.edit then
			return name
		end
	end
end

function WorldBuilder:newRecord(group, record)
	local props = SceneEditor.Groups[group].props
	props.count = props.count + 1
	record.group = group
	record.db_id = props.count
	record.modified = "added"
	return record
end

function WorldBuilder:duplicate()
	local ids = {}
	for _, object in ipairs(getWorldBuilderObjects(true)) do
		if object.type == "scene" and object.shape_id >= 0 then
			local record = self:newRecord(object.group, self:shapeRecord(object.shape_id))
			local id = self:createShape(record)
			if id then
				self:markModified(record.group, id)
				table.insert(ids, id)
			end
		end
	end
	if #ids > 0 then
		worldBuilderAddedShapes(ids)
		self:updateForm()
	end
end

function WorldBuilder:placeShape(file)
	local group = self:editGroup()
	-- after a continent change the group's shapes are not loaded, so a new one could not be saved with them
	if group == nil or isWorldBuilderGroupStale(group) then
		message("uiWbNoEditGroup")
		return
	end
	local x, y, z = getWorldBuilderPlacePos()
	if x == nil then
		message("uiWbNoSurface")
		return
	end
	local record = self:newRecord(group, {file = file, pos = {x, y, z}, rot = {0, 0, 0}, setup = {}})
	local id = self:createShape(record)
	if id then
		self:markModified(group, id)
		worldBuilderAddedShapes({id})
		self:updateForm()
	end
end

------------------------------------------------------------------------------------------------------------
-- scene groups: the Edit link on Ark

-- Ark opens a group through its own page; editGroup alone would drop the loaded shapes (sceneedit.lua).
function WorldBuilder:openGroup(name)
	local html = getUI("ui:interface:ark_scene_editor:browser:content:html", false)
	if html and SceneEditor.HaveUpdate == nil then
		html:browse(SceneEditor.baseUrl.."_SaveShapes&edit_group="..encodeURLParam(name))
	end
end

function WorldBuilder:openArk()
	runAH(nil, "browse_home", "name=ui:interface:webig:content:html")
	getUI("ui:interface:webig").active = true
	getUI("ui:interface:webig").opened = true
end

------------------------------------------------------------------------------------------------------------
-- windows

function WorldBuilder:selectObject(i, add)
	local object = self.objects[i]
	if object then
		selectWorldBuilderObject(object.type, object.group, object.place.x, object.place.y, object.place.z, object.index, add)
	end
end

function WorldBuilder:objectName(object)
	if object.type == "scene" then
		return "#"..object.index.." "..escape(object.shape)
	end
	return "["..object.index.."] "..escape(object.shape)
end

function WorldBuilder:selectionHtml()
	local html = ""
	local selection = getWorldBuilderObjects(true)
	if #selection == 0 then
		return html..T("uiWbNothingSelected").."<br>"
	end
	for _, object in ipairs(selection) do
		html = html.."<table width='100%'>"
		-- the id labels are the column names of the decor change list
		if object.type == "scene" then
			html = html..row(T("uiWbType"), T("uiWbSceneShape"))..row(T("uiWbGroup"), escape(object.group))..row("db_id", object.index)
		else
			html = html..row(T("uiWbType"), T("uiWbDecor"))..row(T("uiWbContinent"), escape(object.continent))
			html = html..row("ig", escape(object.group))..row("ig_pos", vector(object.place))..row("instance_index", object.index)
		end
		html = html..row(T("uiWbShape"), escape(object.shape))..row(T("uiWbPosition"), vector(object.pos))
		html = html..row(T("uiWbRotation"), vector(object.rot))..row(T("uiWbScale"), vector(object.scale))
		if object.removed then
			html = html..row("", warning(T("uiWbMarkedRemoved")))
		end
		if object.type == "scene" and (math.abs(object.rot.x) > 0.01 or math.abs(object.rot.y) > 0.01) then
			html = html..row("", T("uiWbCollisionHeading"))
		end
		html = html.."</table><br>"
	end
	return html
end

function WorldBuilder:sceneHtml()
	local html = ""
	for name, group in pairsByKeys(SceneEditor.Groups) do
		html = html..escape(name).." "
		if group.props.edit then
			html = html..T("uiWbInEdit")
		elseif SceneEditor.HaveUpdate == nil then
			html = html..link(T("uiWbEdit"), "WorldBuilder:openGroup("..quote(name)..")")
		end
		html = html.."<br>"
	end
	-- scene shapes are placed and saved through Ark's scene page; decor works without it
	if self:editGroup() == nil then
		html = html..T("uiWbNoEditGroup").."<br>"
	end
	if hasWorldBuilderMissingShapes() then
		html = html..warning(T("uiWbMissingShapes")).."<br>"
	end
	return html..link(T("uiWbOpenArk"), "WorldBuilder:openArk()").."<br>"
end

-- Outliner: the layers are the scene groups and the decor .ig files.
function WorldBuilder:outlinerHtml()
	local html = ""
	local layers = {}
	for i, object in ipairs(self.objects) do
		local key = object.type.."|"..object.group
		if layers[key] == nil then
			layers[key] = {group = object.group, hidden = object.hidden, lines = {}}
		end
		local name = self:objectName(object)
		if object.shape_id < 0 and object.type == "scene" then
			name = warning("#"..object.index.." "..T("uiWbMissing"))
		elseif object.removed then
			name = warning(name)
		end
		table.insert(layers[key].lines, link(name, "WorldBuilder:selectObject("..i..", isCtrlDown() or isShiftDown())"))
	end
	for _, layer in pairsByKeys(layers) do
		html = html.."<b>"..escape(layer.group).."</b> "
		html = html..toggle(T("uiWbShow"), not layer.hidden, "setWorldBuilderGroupVisible("..quote(layer.group)..", "..tostring(layer.hidden)..")").."<br>"
		for _, line in ipairs(layer.lines) do
			html = html.."&nbsp;&nbsp;"..line.."<br>"
		end
	end
	html = html.."<br>"..link(T("uiWbExport"), "runAH(nil, 'world_builder_edit', 'export')").." "
	return html..link(T("uiWbClearDecor"), "runAH(nil, 'world_builder_edit', 'clear_decor')").."<br>"
end

function WorldBuilder:refresh()
	local ui = getUI(Window..self.tab, false)
	if ui == nil or not getUI("ui:interface:world_builder").active then
		return
	end
	self.objects = getWorldBuilderObjects(false)
	if self.tab == "scene" then
		ui:renderHtml(self:sceneHtml())
	elseif self.tab == "objects" then
		ui:renderHtml(self:outlinerHtml())
	else
		ui:renderHtml(self:selectionHtml())
	end
end

function WorldBuilder:contextMenu()
	local menu = getUI("ui:interface:world_builder_menu")
	menu:setMinW(160)
	menu:updateCoords()
	menu = menu:getRootMenu()
	menu:reset()
	for i, entry in ipairs(Edits) do
		menu:addLine(i18n.get(entry[1]), "lua", entry[2], "wb_"..i)
	end
	-- the collision has its own move, rotate and scale in the scene editor menu, whose entries act on the
	-- scene editor window; a scene loaded from the local file has no such window
	local selection = getWorldBuilderObjects(true)
	local last = selection[#selection]
	-- the menu's collision move opens the scene form, which reads a missing shape as zeros
	if last and last.type == "scene" and last.shape_id >= 0 and getUI("ui:interface:ark_scene_editor", false) and
		not hasWorldBuilderMissingShapes() then
		menu:addSeparator()
		menu:addLine(i18n.get("uiWbEditCollision"), "lua", "SceneEditor:launch_menu("..last.shape_id..")", "wb_collision")
	end
	launchContextMenuInGame("ui:interface:world_builder_menu")
end

------------------------------------------------------------------------------------------------------------
-- palette

function WorldBuilder:openPalette()
	if self.shapeFiles == nil then
		self.shapeFiles = getWorldBuilderShapeFiles()
	end
	self:showWindow("world_builder_palette")
	self:onSearch()
end

function WorldBuilder:onSearch()
	local search = getUI("ui:interface:world_builder_palette:content:search:eb").input_string:lower()
	local html = ""
	if self.preview then
		html = toggle("<b>"..T("uiWbPlace").." "..escape(self.preview).."</b>", self.placing == self.preview, "WorldBuilder:armPlacing()").."<br>"
		if self.placing then
			html = html..T("uiWbPlaceHint").."<br>"
		end
		html = html.."<br>"
	end
	local count = 0
	for _, file in ipairs(self.shapeFiles) do
		if search == "" or file:lower():find(search, 1, true) then
			count = count + 1
			if count > PaletteLines then
				html = html.."...<br>"
				break
			end
			html = html..link(escape(file), "WorldBuilder:showPreview("..quote(file)..")").."<br>"
		end
	end
	getUI("ui:interface:world_builder_palette:content:html"):renderHtml(html)
end

-- the client places the armed shape on the next click on the world, through clickPlace
function WorldBuilder:setPlacing(file)
	self.placing = file
	setWorldBuilderPlacing(file ~= nil)
end

function WorldBuilder:armPlacing()
	self:setPlacing(self.placing ~= self.preview and self.preview or nil)
	self:onSearch()
end

function WorldBuilder:clickPlace(keep)
	self:placeShape(self.placing)
	if not keep then
		self:setPlacing(nil)
		self:onSearch()
	end
end

-- The preview camera is moved back to fit the shape's bounding box. The scene stays hidden until a shape is
-- chosen, its xml shape is only there so the element exists.
function WorldBuilder:showPreview(file)
	self.preview = file
	local scene = getUI("ui:interface:world_builder_palette:content:preview")
	scene.active = true
	local shape = scene:getElement("shape#0")
	shape.name = file
	local size = math.max(shape.getBBoxSizeX, shape.getBBoxSizeY, shape.getBBoxSizeZ, 0.5)
	local cam = scene:getElement("camera#0")
	cam.tgtz = shape.getBBoxSizeZ / 2
	cam.dist = size * 1.5
	-- an armed placement places what the preview shows
	if self.placing then
		self:setPlacing(file)
	end
	self:onSearch()
end

-- the script runs again on every interface reload
local milkoMenu = getUI("ui:interface:milko_menu"):getRootMenu()
if isWorldBuilderAllowed() and milkoMenu:getLineFromId("world_builder") < 0 then
	milkoMenu:addLine(i18n.get("uiWbTitle"), "world_builder", "", "world_builder")
end
