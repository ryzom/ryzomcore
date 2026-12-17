-- "New stanzas unlocked" banner. Called from C++ (CStanzaUnlockObs in sphrase_manager.cpp) on a skill level up
-- that unlocks stanzas: list = { {name, sbrickSheetId, iconBack, colBack, icon, colIcon, over, colOver, over2, colOver2}, ... }
-- It fades in, stays, fades out; the small bar at the top right fills until it closes. A click closes it.

local SU_ROOT = "ui:interface:stanza_unlock"
local SU_MAXCELLS = 6
local SU_FADE_IN = 400      -- ms
local SU_SHOW = 7000        -- ms shown, between the fades (like the level up text)
local SU_FADE_OUT = 700     -- ms
local SU_TOP = 100          -- distance of the top of the banner from the top of the screen (interface units)
local SU_BAR_W = 34         -- width of the fill of the small bar

local suEntries = {}
local suStart = 0
local suViews = nil         -- { {view, baseAlpha}, ... } faded together

local function suUI(path)
	return getUI(SU_ROOT .. ":content:" .. path)
end

-- base: the alpha when fully shown; nil = the view's current alpha (icon layers, just set by suRefresh: an empty one is 0)
local function suAddView(list, path, base)
	local v = suUI(path)
	if v ~= nil then table.insert(list, { v, base or v.alpha }) end
end

-- the views whose alpha follows the fade, with their own alpha when fully shown
local function suCollectViews()
	local list = {}
	suAddView(list, "title", 255)
	suAddView(list, "more", 255)
	suAddView(list, "pbg", 255)
	suAddView(list, "pfill", 255)
	for i = 0, SU_MAXCELLS - 1 do
		suAddView(list, "c" .. i .. ":n", 255)
		for k = 0, 3 do suAddView(list, "c" .. i .. ":b" .. k) end
	end
	return list
end

local function suSetFade(f)
	if suViews == nil then suViews = suCollectViews() end
	for _, e in ipairs(suViews) do
		e[1].alpha = math.floor(e[2] * f)
	end
end

local function suRefresh()
	for i = 0, SU_MAXCELLS - 1 do
		local cell = suUI("c" .. i)
		local e = suEntries[i + 1]
		if cell ~= nil then
			if e ~= nil then
				-- the icon: back, icon, over, over2 (texture and colour pairs from index 3)
				for k = 0, 3 do
					local b = suUI("c" .. i .. ":b" .. k)
					local tex = e[3 + k * 2]
					if b ~= nil then
						if tex ~= nil and tex ~= "" then
							b.texture = tex
							b.color = e[4 + k * 2] or "255 255 255 255"
						else
							b.texture = "blank.tga"
							b.color = "255 255 255 0"
						end
					end
				end
				local n = suUI("c" .. i .. ":n")
				if n ~= nil then n.hardtext = e[1] end
				cell.active = true
			else
				cell.active = false
			end
		end
	end
	local more = suUI("more")
	if more ~= nil then
		local extra = #suEntries - SU_MAXCELLS
		if extra > 0 then
			local text = i18n.get("uiStanzaUnlockMore")
			more.hardtext = findReplaceAll(text, "%d", tostring(extra))
		else
			more.hardtext = ""
		end
	end
	-- collect the views again with their full alpha (the icons have their own colours)
	suViews = suCollectViews()
end

-- high at the top centre of the screen. A container's x, y are its top left corner from the bottom left of the screen
local function suPlace(ui)
	local root = getUI("ui:interface")
	if root == nil or root.w <= 0 then return end
	ui.x = math.floor((root.w - ui.w) / 2)
	ui.y = root.h - SU_TOP
end

function game:stanzaUnlockShow(list)
	-- Options > Interface > HUD: the overhead notification can be turned off (the system info line is written anyway)
	if getDbProp("UI:SAVE:SHOW_STANZA_UNLOCK") == 0 then return end
	local ui = getUI(SU_ROOT)
	if ui == nil then return end

	-- several level ups in a row: refresh the open banner with the union
	if not ui.active then
		suEntries = {}
	end
	for _, e in ipairs(list) do
		local dup = false
		for _, o in ipairs(suEntries) do
			if o[2] == e[2] then dup = true break end
		end
		if not dup then table.insert(suEntries, e) end
	end
	suRefresh()

	local now = nltime.getLocalTime()
	if ui.active then
		-- already shown: keep it fully visible and restart the time it stays
		suStart = now - SU_FADE_IN
	else
		suStart = now
		suSetFade(0)
	end
	suPlace(ui)
	setOnDraw(ui, "game:stanzaUnlockOnDraw()")
	ui.active = true
	suPlace(ui)
end

function game:stanzaUnlockOnDraw()
	local t = nltime.getLocalTime() - suStart
	local total = SU_FADE_IN + SU_SHOW + SU_FADE_OUT
	if t >= total then
		game:stanzaUnlockClose()
		return
	end
	local f = 1
	if t < SU_FADE_IN then
		f = t / SU_FADE_IN
	elseif t > SU_FADE_IN + SU_SHOW then
		f = 1 - (t - SU_FADE_IN - SU_SHOW) / SU_FADE_OUT
	end
	if f < 0 then f = 0 end
	suSetFade(f)
	local fill = suUI("pfill")
	if fill ~= nil then
		local w = math.floor(SU_BAR_W * t / total)
		if fill.w ~= w then fill.w = w end
	end
end

function game:stanzaUnlockClose()
	local ui = getUI(SU_ROOT)
	if ui ~= nil then
		setOnDraw(ui, "")
		ui.active = false
	end
	suEntries = {}
end
