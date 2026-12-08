-- test_scene.ms
-- Makes the test scene of the always-run tests of the .max library, the headless exporters and the
-- NeL Material Editor of Ryzom Core: one small scene, built from nothing in version 9 of the
-- modelling program, with the NeL data of its nodes set here as the NeL scripts write it (the
-- application data entries of the property table nel_scene_props, by id and text). The contents
-- note is README.md beside the scene; this script is kept there as it was run.
--
-- Rules: version 9 of the script language (no verbatim strings, no for-while loops, short ASCII
-- lines); nothing of refs is used; every part and every item is in a try that logs; no dialog, no
-- editor or panel window; no NeL script is installed, loaded or redefined (the NeL classes are the
-- machine's own); the script writes only into outDir. Transforms are set as the probe P_node_matrix
-- set them (keyframe controllers given their values, angle-axis rotations made quaternions, scales
-- along the world axes for a turned scale axis).
--
-- Output in outDir: test_scene.max (the scene); test_scene_step_slot.max (an intermediate file with
-- std_sample in sample slot 1, not for the repository); test_scene_listing.txt (every node,
-- material and value as the program holds them after the build); log.txt (what was made and what
-- was not, per group and item, with the saved sizes); export\*.shape and export\export_log.txt (the
-- shapes written by the machine's own export plugin, for the host checks only).

-- ---------------------------------------------------------------------------------------------
-- Switches: a group switched off is left out whole (log and listing say so). All on for the file
-- that is committed; they serve the runs before it, when a part fails in the machine.

withNames = true
withGeometry = true
withSplines = true
withTransforms = true
withStandard = true
withFollowingEditMaterials = true
withNel = true
withPlacementNel = true
withPlacementStandardTwins = true
withLod = true
withLights = true
withCollision = true
withNelObjects = true
withBones = true
withSkin = true
withMorph = true
withAnimation = true
withPatches = true
withPropertyRows = true
withReferenceExport = true
measureGroupSizes = false

-- ---------------------------------------------------------------------------------------------
-- Paths

outDir = "C:\\temp\\nel_probe\\H_test_scene\\"
texDir = "R:\\graphics\\test_scene\\"
sceneFile = outDir + "test_scene.max"
stepFile = outDir + "test_scene_step_slot.max"
listingFile = outDir + "test_scene_listing.txt"
exportDir = outDir + "export\\"
lightmapDir = outDir + "lightmap"

makeDir "C:\\temp"
makeDir "C:\\temp\\nel_probe"
makeDir outDir
makeDir exportDir
makeDir lightmapDir

-- a run into a folder that holds a scene already makes nothing and keeps that run's log
alreadyThere = doesFileExist sceneFile
logFile = createFile (outDir + (if alreadyThere then "log_refused.txt" else "log.txt"))
fn logLine txt =
(
	format "%\n" txt to:logFile
	flush logFile
)

-- ---------------------------------------------------------------------------------------------
-- State shared by the parts

global g_B = 1423062000
global g_matCount = 0
global g_curGroup = ""
global g_groups = #()
global g_items = #()
global g_ids = #()

global g_twinA = undefined
global g_twinB = undefined
global g_dupA = undefined
global g_dupB = undefined
global g_dummy01 = undefined
global g_stdDiffuse = undefined
global g_boxPlain = undefined
global g_dummyA = undefined
global g_bip01 = undefined
global g_bipPelvis = undefined
global g_bipSpine = undefined
global g_bipHead = undefined
global g_bipThigh = undefined
global g_layer2 = undefined
global g_slotAlone = undefined
global g_placed28 = undefined
global g_uvx = 40
global g_uvsx = 40
global g_uvName = ""
global g_uvProps = #()

-- ---------------------------------------------------------------------------------------------
-- Logging of groups and items

fn noteMat m =
(
	g_matCount += 1
	m
)

-- the problems the checks of the current item recorded: the item is made to its end, then fails with them
global g_itemProblems = #()
fn ts_problem txt =
(
	append g_itemProblems txt
	logLine ("  CHECK " + txt)
)

fn tryItem label body =
(
	local ok = false
	g_itemProblems = #()
	try
	(
		body()
		ok = true
	)
	catch
	(
		logLine ("  NOT MADE " + g_curGroup + " " + label + ": " + (getCurrentException()))
	)
	if ok and g_itemProblems.count > 0 do
	(
		ok = false
		local all = ""
		for t in g_itemProblems do all += (if all == "" then t else "; " + t)
		logLine ("  NOT MADE " + g_curGroup + " " + label + " (made to its end, with problems): " + all)
	)
	if ok do logLine ("  made " + g_curGroup + " " + label)
	append g_items #(g_curGroup, label, ok)
	ok
)

fn runGroup nm switchOn body =
(
	g_curGroup = nm
	if not switchOn then
	(
		logLine ("group " + nm + ": left out by its switch")
		append g_groups #(nm, "switched off", 0, -1)
	)
	else
	(
		logLine ("group " + nm)
		g_matCount = 0
		local state = "run"
		try ( body() )
		catch
		(
			state = "FAILED: " + (getCurrentException())
			logLine ("group " + nm + " " + state)
		)
		local sz = -1
		if measureGroupSizes do
		(
			try
			(
				local p = outDir + "size_after_" + nm + ".max"
				saveMaxFile p quiet:true
				sz = getFileSize p
				deleteFile p
			)
			catch ( logLine ("  size after " + nm + " not measured: " + (getCurrentException())) )
		)
		append g_groups #(nm, state, g_matCount, sz)
		local s = "group " + nm + " " + state + ", materials made " + (g_matCount as string)
		logLine (s + ", saved size after it " + (sz as string))
	)
)

-- ---------------------------------------------------------------------------------------------
-- Transforms, as P_node_matrix set them

fn aq deg ax = ( (angleaxis deg (normalize ax)) as quat )

-- keyframe controllers whose values are stored as their defaults (no key)
fn ts_ctrl n =
(
	n.position.controller = Bezier_Position()
	n.rotation.controller = TCB_Rotation()
	n.scale.controller = Bezier_Scale()
)

fn ts_setRot n q = ( n.rotation.controller.value = q )
fn ts_setScale n s = ( n.scale.controller.value = s )

-- a scale along the world axes: a turned scale axis when the node is turned (P_node_matrix, B)
fn ts_worldScale n s = ( in coordsys world about pivot scale n s )

-- position, rotation (deg about axis) and scale; with a parent they are local to it
fn ts_place n pos axis deg sc par =
(
	if par != undefined do n.parent = par
	ts_ctrl n
	n.position.controller.value = pos
	if deg != 0 do ts_setRot n (aq deg axis)
	if sc != [1, 1, 1] do ts_setScale n sc
	n
)

-- ---------------------------------------------------------------------------------------------
-- Objects

fn ts_box nm pos sz =
(
	local b = Box width:sz.x length:sz.y height:sz.z mapcoords:true name:nm
	b.pos = pos
	b
)

-- 1, 2, ..., n, 1, 2, ... for f = 1, 2, ... (integers only)
fn ts_alt f n = ( 1 + (f - 1) - n * ((f - 1) / n) )

fn ts_meshBox nm pos sz =
(
	local b = ts_box nm pos sz
	convertToMesh b
	b
)

-- an Editable Mesh box of 1 x 2 x 3 with its pivot at a corner (stream A)
fn ts_cornerBox nm =
(
	local b = Box width:1 length:2 height:3 mapcoords:true name:nm
	convertToMesh b
	meshop.moveVert b #{1..8} [0.5, 1, 0]
	update b
	b
)

-- the second map channel as (u/2 + 1/4, v/2) of the first (as P_export_settings made channel 3)
fn ts_channel2 p =
(
	meshop.setNumMaps p 3 keep:true
	meshop.setMapSupport p 2 true
	local nv = meshop.getNumMapVerts p 1
	meshop.setNumMapVerts p 2 nv keep:false
	for i = 1 to nv do
	(
		local t = meshop.getMapVert p 1 i
		meshop.setMapVert p 2 i [t.x * 0.5 + 0.25, t.y * 0.5, 0]
	)
	for f = 1 to p.numfaces do meshop.setMapFace p 2 f (meshop.getMapFace p 1 f)
	update p
	if not (meshop.getMapSupport p 2) do ts_problem (p.name + " has no map channel 2 after ts_channel2")
)

-- a 2 x 2 plane of one segment with channels 1 and 2
fn ts_plane nm pos =
(
	local p = Plane length:2 width:2 lengthsegs:1 widthsegs:1 name:nm
	p.pos = pos
	p.mapCoords = true
	convertToMesh p
	ts_channel2 p
	p
)

-- vertex colours (channel 0) and, when asked, vertex alpha (channel -2)
fn ts_vertexColors m withAlpha =
(
	local nv = getNumVerts m
	meshop.setMapSupport m 0 true
	meshop.setNumMapVerts m 0 nv keep:false
	for i = 1 to nv do
	(
		local f = ((i - 1) as float) / (nv as float)
		meshop.setMapVert m 0 i [f, 0.5, 1.0 - f]
	)
	for k = 1 to m.numfaces do meshop.setMapFace m 0 k (getFace m k)
	if withAlpha do
	(
		local alphaChannel = -2
		meshop.setMapSupport m alphaChannel true
		meshop.setNumMapVerts m alphaChannel nv keep:false
		for i = 1 to nv do
		(
			local a = ((i - 1) as float) / (nv as float)
			meshop.setMapVert m alphaChannel i [a, a, a]
		)
		for k = 1 to m.numfaces do meshop.setMapFace m alphaChannel k (getFace m k)
	)
	update m
	if not (meshop.getMapSupport m 0) do ts_problem (m.name + " has no vertex colours after ts_vertexColors")
)

-- ---------------------------------------------------------------------------------------------
-- Materials and maps

fn ts_bmp nm file =
(
	Bitmaptexture name:nm filename:(texDir + file)
)

fn ts_std nm =
(
	noteMat (StandardMaterial name:nm)
)

fn ts_multi nm n =
(
	noteMat (MultiMaterial numsubs:n name:nm)
)

-- a NeL Material; with a map, slot 1 and the Diffuse map of the Standard material under it hold it
fn ts_nel nm tex =
(
	local m = noteMat (NelMaterial name:nm)
	if tex != undefined do
	(
		m.tTexture_1 = tex
		m.bEnableSlot_1 = true
		m.delegate.diffuseMap = tex
		m.delegate.diffuseMapEnable = true
	)
	m
)

-- the colour and opacity of a NeL Material, set on it and on the Standard material under it
fn ts_nelBasic m dif opa =
(
	m.cDiffuse = dif
	m.cAmbient = dif
	m.pOpacity = opa
	m.delegate.adLock = false
	m.delegate.diffuse = dif
	m.delegate.ambient = dif
	m.delegate.opacity = opa
)

fn ts_setSlot m i tex =
(
	setProperty m (("tTexture_" + (i as string)) as name) tex
	setProperty m (("bEnableSlot_" + (i as string)) as name) true
)

fn ts_onNode m nm pos =
(
	local b = ts_box nm pos [1, 1, 1]
	b.material = m
	b
)

-- ---------------------------------------------------------------------------------------------
-- NeL entries (application data of the node, text as the NeL scripts write it)

fn ts_app n id txt = ( setAppData n id txt )

-- a LOD list: the names, then the count
fn ts_lod n names =
(
	for i = 1 to names.count do setAppData n (g_B + 537 + i) names[i]
	setAppData n (g_B + 537) (names.count as string)
)

fn ts_dist n d = ( setAppData n (g_B + 552) d )
fn ts_group n = ( setAppData n (g_B + 564) "TestScene" )

fn ts_appTable n rows =
(
	for r in rows do setAppData n (g_B + r[1]) r[2]
)

-- the ids the listing prints: every entry of the property table, and one no row reads
for i = 537 to 672 do append g_ids (g_B + i)
for i = 700 to 702 do append g_ids (g_B + i)
for i = 800 to 802 do append g_ids (g_B + i)
append g_ids (g_B + 999)
join g_ids #(1970, 84682540, 84682541, 84682542, 84682543, 41654685, 41654686, 41654687)
join g_ids #(1266703978, 1266703979, 1342141818, 2089254647, 2089254648, 2089254649, 2089254650)

-- =============================================================================================
-- R. Names and references

fn i_twins =
(
	g_twinA = Dummy name:"CaseTwin" pos:[40, 75, 0] boxsize:[0.5, 0.5, 0.5]
	g_twinB = Dummy name:"casetwin" pos:[42, 75, 0] boxsize:[0.5, 0.5, 0.5]
)

fn i_dupname =
(
	g_dupA = Dummy name:"dupname" pos:[44, 75, 0] boxsize:[0.5, 0.5, 0.5]
	g_dupB = Dummy name:"dupname" pos:[46, 75, 0] boxsize:[0.5, 0.5, 0.5]
)

fn i_accent = ( ts_box ("name_" + (bit.intAsChar 233)) [48, 75, 0] [1, 1, 1] )
fn i_oe = ( ts_box ("name_" + (bit.intAsChar 156)) [51, 75, 0] [1, 1, 1] )

fn i_radial =
(
	g_dummy01 = Dummy name:"Dummy01" pos:[66, 77, 1] boxsize:[0.5, 0.5, 0.5]
	local a = ts_meshBox "rn_mesh_a" [64, 75, 0] [1, 1, 1]
	local b = ts_meshBox "rn_mesh_b" [68, 75, 0] [1, 1, 1]
	for n in #(a, b) do
	(
		for f = 1 to n.numfaces do setFaceSmoothGroup n f (bit.set 0 29 true)
		update n
		ts_app n 2089254647 "Dummy01"
	)
	local c = ts_box "rn_mesh_c" [72, 75, 0] [1, 1, 1]
	ts_app c 2089254648 "rn_none"
	ts_app c 2089254649 "casetwin"
	ts_app c 2089254650 "Dummy01"
)

fn i_unread =
(
	local u = ts_box "entry_unread" [75, 75, 0] [1, 1, 1]
	ts_app u (g_B + 999) "kept as it is"
)

fn group_names =
(
	tryItem "R1 CaseTwin, casetwin" i_twins
	tryItem "R2 dupname twice" i_dupname
	tryItem "R3 a name with e acute" i_accent
	tryItem "R4 a name with code 156" i_oe
	tryItem "R6 R7 radial normal pivots" i_radial
	tryItem "R8 an entry no row reads" i_unread
)

-- =============================================================================================
-- G. Plain geometry and the kinds of shape (box_plain is made with std_diffuse in group M)

fn i_poly =
(
	local p = ts_box "poly_box" [43, 0, 0] [1, 1, 1]
	addModifier p (Uvwmap maptype:0 mapChannel:2)
	convertToPoly p
	if not (polyop.getMapSupport p 2) do throw "poly_box has no map channel 2 after the collapse"
	logLine ("  poly_box faces " + ((polyop.getNumFaces p) as string) + ", map channel 2 present")
)

fn i_mrm =
(
	local b = ts_box "mrm_box" [54, 0, 0] [1, 1, 1]
	ts_appTable b #(#(554, "1"), #(555, "2"), #(556, "8"), #(557, "10"), #(558, "6"), #(559, "35"), #(560, "150"))
)

fn i_flagged =
(
	local a = ts_box "flagged_off" [57, 0, 0] [1, 1, 1]
	ts_app a (g_B + 565) "1"
	local b = ts_box "flagged_off_hidden" [60, 0, 0] [1, 1, 1]
	ts_app b (g_B + 565) "1"
	hide b
	local c = ts_box "box_hidden" [63, 0, 0] [1, 1, 1]
	hide c
)

fn i_veget =
(
	local v = ts_meshBox "veget_a" [69, 0, 0] [1, 1, 2]
	ts_vertexColors v false
	ts_channel2 v
	ts_appTable v #(#(580, "1"), #(581, "1"), #(582, "1"), #(583, "2"), #(584, "1"), #(616, "1"), #(585, "1"), #(586, "0.5"))
	-- the vegetable export needs map channel 1 in the built mesh, which only a material's map routing gives, and
	-- one material (one render pass); the colours the box holds reach it through bColorVertex
	local m = ts_nel "nel_veget" (ts_bmp "map_veget" "veget.tga")
	m.bColorVertex = true
	v.material = m
)

fn i_wind =
(
	local w = ts_meshBox "wind_a" [72, 0, 0] [1, 1, 2]
	ts_vertexColors w false
	local rows = #(#(592, "1"), #(609, "3"), #(610, "4"), #(593, "20"), #(594, "10"), #(595, "5"))
	join rows #(#(596, "1"), #(597, "2"), #(598, "3"), #(599, "60"), #(600, "40"), #(601, "30"))
	join rows #(#(602, "10"), #(603, "20"), #(604, "30"), #(605, "40"), #(606, "45"), #(607, "55"), #(608, "1"))
	ts_appTable w rows
)

fn i_rem =
(
	global ts_line
	-- a remanence is a shape of one curve with one material: a line of three knots
	local r = ts_line "rem_a" #([75, 0, 0], [76, 0, 0.5], [77, 0, 0]) false
	r.material = ts_std "std_rem"
	ts_appTable r #(#(631, "1"), #(634, "1"), #(632, "4"), #(633, "0.05"), #(635, "2"))
	logLine ("  rem_a curves " + ((numSplines r) as string) + ", knots " + ((numKnots r 1) as string))
	if (numSplines r) != 1 do throw "rem_a is not a shape of one curve"
)

fn i_unwrap =
(
	local b = ts_box "unwrap_box" [78, 0, 0] [1, 1, 1]
	local m = ts_std "std_unwrap"
	m.diffuseMap = ts_bmp "map_unwrap" "unwrap.tga"
	b.material = m
	addModifier b (Unwrap_UVW())
	if b.modifiers.count != 1 do throw "the Unwrap UVW modifier was not added to unwrap_box"
)

fn i_propsMisc =
(
	local b = ts_box "props_misc" [84, 0, 0] [1, 1, 1]
	ts_appTable b #(#(589, "1"), #(636, "1"), #(637, "1"), #(570, "1"), #(701, "0.01"), #(702, "1"))
)

fn i_defaultControllers =
(
	-- the box, and the dummy with its child, each on its own: one failing takes nothing else with it
	try
	(
		local b = ts_box "dflt_box" [87, 0, 0] [1, 2, 0.5]
		in coordsys local rotate b (eulerAngles 15 25 35)
		in coordsys local scale b [1.5, 1, 0.75]
	)
	catch ( ts_problem ("dflt_box: " + (getCurrentException())) )
	try
	(
		local d = Dummy name:"dflt_dummy" pos:[90, 0, 0] boxsize:[0.5, 0.5, 0.5]
		in coordsys local rotate d (eulerAngles 0 0 30)
		local c = ts_box "dflt_child" [90, 0, 0] [0.5, 0.5, 0.5]
		c.parent = d
		in coordsys parent c.pos = [1, 0, 0.5]
		in coordsys local rotate c (eulerAngles 20 0 0)
		in coordsys local scale c [1, 2, 1]
	)
	catch ( ts_problem ("dflt_dummy, dflt_child: " + (getCurrentException())) )
	for nm in #("dflt_box", "dflt_dummy", "dflt_child") do
	(
		local n = getNodeByName nm
		if n != undefined do
			logLine ("  " + nm + " controllers " + ((classOf n.position.controller) as string) + " " + ((classOf n.rotation.controller) as string) + " " + ((classOf n.scale.controller) as string))
	)
)

fn group_geometry =
(
	tryItem "G3 poly_box" i_poly
	tryItem "G6 mrm_box" i_mrm
	tryItem "G7 flagged_off, flagged_off_hidden, box_hidden" i_flagged
	tryItem "G9 veget_a" i_veget
	tryItem "G10 wind_a" i_wind
	tryItem "G11 rem_a" i_rem
	tryItem "G12 unwrap_box" i_unwrap
	tryItem "props_misc" i_propsMisc
	tryItem "G14 dflt_box, dflt_dummy, dflt_child (default controllers)" i_defaultControllers
)

-- =============================================================================================
-- SP. Splines

fn ts_line nm pts closed =
(
	local s = SplineShape name:nm
	addNewSpline s
	for p in pts do addKnot s 1 #corner #line p
	if closed do close s 1
	updateShape s
	s
)

fn i_circle = ( Circle radius:0.5 pos:[40, 5, 0] name:"Circle01" )

fn i_editSpline =
(
	local c = Circle radius:0.5 pos:[43, 5, 0] name:"spline_edit"
	addModifier c (Edit_Spline())
)

fn i_lines =
(
	ts_line "Line01" #([46, 5, 0], [47, 5, 0]) false
	ts_line "Line04" #([49, 5, 0], [50, 5, 0], [50, 6, 0]) false
	ts_line "Line05" #([52, 5, 0], [53, 5.5, 0]) false
	ts_line "Line06" #([55, 5, 0], [56, 5, 0], [56, 6, 0]) true
)

fn i_lineEmpty = ( SplineShape name:"line_empty" pos:[58, 5, 0] )

fn group_splines =
(
	tryItem "SP1 Circle01" i_circle
	tryItem "SP2 spline_edit" i_editSpline
	tryItem "SP3 Line01, Line04, Line05, Line06" i_lines
	tryItem "SP4 line_empty" i_lineEmpty
)

-- =============================================================================================
-- X. Rotation with a non-uniform scale: the ten nodes of P_node_matrix with its values, at its
-- positions moved by (0, -20, 0); and the outputs stream E names

fn ts_caseNode nm pos =
(
	local b = Box length:2 width:2 height:2 name:nm
	convertToMesh b
	ts_ctrl b
	b.position.controller.value = pos
	b
)

fn i_caseA =
(
	local n = ts_caseNode "case_A_rot_scale" [10, -20, 0]
	ts_setRot n (aq 120 [1, 1, 1])
	ts_setScale n [0.6, 1, 1]
	ts_group n
)

fn i_caseB =
(
	local n = ts_caseNode "case_B_world_scale" [20, -20, 0]
	ts_setRot n (aq 120 [1, 1, 1])
	ts_worldScale n [0.6, 1, 1]
	ts_group n
)

fn i_caseB2 =
(
	local n = ts_caseNode "case_B2_general_axis" [25, -20, 0]
	ts_setRot n (aq 40 [0.2, -0.1, 0.97])
	ts_worldScale n [0.68, 0.679, 1.247]
	ts_setRot n (aq 5 [0.3, 0.3, 0.9])
	ts_group n
)

fn i_caseC =
(
	local n = ts_caseNode "case_C_mirror" [30, -20, 0]
	ts_setRot n (aq 90 [0, 0, 1])
	ts_setScale n [-1, 1, 1]
)

fn i_caseD =
(
	local p = ts_caseNode "case_D_parent" [40, -20, 0]
	ts_setRot p (aq 30 [1, 0, 0])
	ts_setScale p [1, 2, 0.5]
	local c = ts_caseNode "case_D_child" [40, -20, 0]
	c.parent = p
	c.position.controller.value = [1, 1, 1]
	ts_setRot c (aq 45 [0, 1, 0])
	ts_setScale c [1, 1, 1]
)

fn i_caseE =
(
	local n = ts_caseNode "case_E_offset" [50, -20, 0]
	n.objectOffsetPos = [0.5, 0.25, 0.1]
	n.objectOffsetRot = aq 40 [0, 0, 1]
	n.objectOffsetScale = [2, 1, 0.5]
)

fn i_caseF =
(
	local n = ts_caseNode "case_F_xform" [60, -20, 0]
	local m = XForm()
	addModifier n m
	m.gizmo.position = [0.2, 0.1, 0.3]
	m.gizmo.rotation = aq 30 [0, 1, 0]
	m.gizmo.scale = [0.5, 0.4, 0.3]
)

fn i_caseG =
(
	local a = ts_caseNode "case_G_door_0" [70, -20, 0]
	ts_setRot a (aq 0.3 [0, 0, 1])
	ts_worldScale a [1, 1.03, 1]
	ts_setRot a (aq 0.1 [0, 0, 1])
	ts_group a
	local b = ts_caseNode "case_G_door_90" [80, -20, 0]
	ts_setRot b (aq 0.3 [0, 0, 1])
	ts_worldScale b [1, 1.03, 1]
	ts_setRot b (aq 90.1 [0, 0, 1])
	ts_group b
)

fn i_uvwGizmo =
(
	local b = ts_box "xf_uvwmap" [61, 10, 0] [1, 1, 1]
	local m = ts_std "std_uvwmap"
	m.diffuseMap = ts_bmp "map_uvwmap" "uvwmap.tga"
	b.material = m
	local u = Uvwmap maptype:0
	addModifier b u
	classOf b
	u.gizmo.rotation = aq 30 [0, 0, 1]
	u.gizmo.scale = [2, 1, 1]
)

fn i_colRs =
(
	local b = ts_meshBox "col_rs" [0, 0, 0] [2, 1, 0.5]
	ts_place b [64, 10, 0] [0, 1, 0] 90 [1, 1.24, 1.24] undefined
	ts_app b (g_B + 613) "1"
	ts_group b
)

fn i_pacsRs =
(
	local p = nel_pacs_box name:"pacs_box_rs"
	p.baseObject.delegate.length = 2
	p.baseObject.delegate.width = 1
	p.baseObject.delegate.height = 1
	ts_place p [68, 10, 0] [0, 0, 1] 30 [1.5, 1, 1] undefined
)

fn group_transforms =
(
	tryItem "X case A" i_caseA
	tryItem "X case B" i_caseB
	tryItem "X case B2" i_caseB2
	tryItem "X case C" i_caseC
	tryItem "X case D" i_caseD
	tryItem "X case E" i_caseE
	tryItem "X case F" i_caseF
	tryItem "X cases G0, G90" i_caseG
	tryItem "X7 xf_uvwmap" i_uvwGizmo
	tryItem "X8 col_rs" i_colRs
	tryItem "X9 pacs_box_rs" i_pacsRs
)

-- =============================================================================================
-- M. Standard materials (each on a mesh node the shape export writes)

fn i_stdDiffuse =
(
	g_stdDiffuse = ts_std "std_diffuse"
	g_stdDiffuse.diffuseMap = ts_bmp "map_std_diffuse" "std_diffuse.tga"
	g_stdDiffuse.diffuseMapEnable = true
	g_boxPlain = ts_onNode g_stdDiffuse "box_plain" [40, 0, 0]
)

fn i_stdValues =
(
	local m = ts_std "std_values"
	m.adLock = false
	m.dsLock = false
	m.ambient = color 10 20 30
	m.diffuse = color 200 100 50
	m.specular = color 40 220 60
	m.specularLevel = 35
	m.glossiness = 25
	m.useSelfIllumColor = true
	m.selfIllumColor = color 70 80 90
	m.selfIllumAmount = 15
	m.opacity = 85
	m.twoSided = true
	ts_onNode m "std_values_node" [40, 15, 0]
)

fn i_stdAlpha =
(
	local a = ts_std "std_filter"
	a.opacity = 40
	a.opacityType = 0
	ts_onNode a "std_filter_node" [43, 15, 0]
	local b = ts_std "std_additive"
	b.opacity = 40
	b.opacityType = 2
	ts_onNode b "std_additive_node" [46, 15, 0]
)

fn i_stdOpacity =
(
	local a = ts_std "std_opmap"
	a.diffuseMap = ts_bmp "map_opmap_d" "opmap_d.tga"
	a.opacityMap = ts_bmp "map_opmap_o" "opmap_o.tga"
	a.opacityMapEnable = true
	a.opacity = 100
	ts_onNode a "std_opmap_node" [49, 15, 0]
	local b = ts_std "std_opmap_off"
	b.opacityMap = ts_bmp "map_opmap_off" "opmap_off.tga"
	b.opacityMapEnable = false
	ts_onNode b "std_opmap_off_node" [52, 15, 0]
	local c = ts_std "std_diff_is_op"
	local t = ts_bmp "map_diff_is_op" "diff_is_op.tga"
	c.diffuseMap = t
	c.opacityMap = t
	c.opacityMapEnable = true
	ts_onNode c "std_diff_is_op_node" [55, 15, 0]
)

fn i_stdSpec =
(
	local a = ts_std "std_spec"
	a.diffuseMap = ts_bmp "map_spec_d" "spec_d.tga"
	a.specularMap = ts_bmp "map_spec_s" "spec_s.tga"
	a.specularMapEnable = true
	ts_onNode a "std_spec_node" [58, 15, 0]
	local b = ts_std "std_spec_off"
	b.specularMap = ts_bmp "map_spec_off" "spec_off.tga"
	b.specularMapEnable = false
	ts_onNode b "std_spec_off_node" [61, 15, 0]
)

fn i_stdDiffOffFolders =
(
	local a = ts_std "std_diff_off"
	a.diffuseMap = ts_bmp "map_diff_off" "diff_off.tga"
	a.diffuseMapEnable = false
	ts_onNode a "std_diff_off_node" [64, 15, 0]
	local b = ts_std "std_folders"
	b.diffuseMap = ts_bmp "map_folders" "folder_a\\folder_b\\std_folders.tga"
	ts_onNode b "std_folders_node" [67, 15, 0]
	local c = ts_std "std_relative"
	c.diffuseMap = Bitmaptexture name:"map_relative" filename:"relative_map.tga"
	ts_onNode c "std_relative_node" [70, 15, 0]
)

fn i_stdAnim =
(
	local m = ts_std "std_anim"
	m.diffuse = color 200 200 200
	m.opacity = 100
	with animate on
	(
		at time 10 ( m.diffuse = color 0 0 255 )
		at time 10 ( m.opacity = 50 )
	)
	ts_onNode m "std_anim_node" [73, 15, 0]
)

fn i_stdShared =
(
	local m = ts_std "std_shared"
	ts_onNode m "std_shared_a" [76, 15, 0]
	ts_onNode m "std_shared_b" [79, 15, 0]
)

fn i_multi =
(
	local slotOnly = ts_std "std_slot_only"
	local twice = ts_std "std_slot_twice"
	local nelSub = ts_nel "nel_in_multi" (ts_bmp "map_nel_in_multi" "nel_in_multi.tga")
	local nested = ts_multi "multi_nested" 2
	nested[1] = ts_std "std_nested_1"
	nested[2] = ts_std "std_nested_2"
	local mm = ts_multi "multi_a" 7
	mm[1] = slotOnly
	if g_stdDiffuse != undefined then mm[2] = g_stdDiffuse
	else logLine "  multi_a slot 2 keeps its new material: std_diffuse (M1) was not made"
	mm[3] = nelSub
	mm[4] = undefined
	mm[5] = twice
	mm[6] = twice
	mm[7] = nested
	local ids = #(1, 2, 3, 4, 7, 9, 11)
	for i = 1 to 7 do mm.materialIDList[i] = ids[i]
	for i = 1 to 7 do mm.names[i] = "slot_" + (ids[i] as string)
	local b = ts_meshBox "multi_node" [46, 0, 0] [3, 1, 1]
	local faceIds = #(1, 2, 3, 4, 7, 9, 11, 12, 1, 2, 3, 4)
	for f = 1 to b.numfaces do setFaceMatID b f faceIds[f]
	update b
	b.material = mm
	local mb = ts_multi "multi_b" 2
	mb[1] = twice
	mb[2] = ts_std "std_multi_b_2"
	local nb = ts_meshBox "multi_b_node" [82, 15, 0] [1, 1, 1]
	for f = 1 to nb.numfaces do setFaceMatID nb f (ts_alt f 2)
	update nb
	nb.material = mb
)

fn i_stdSampleStep =
(
	local m = ts_std "std_sample"
	ts_onNode m "std_sample_node" [85, 15, 0]
	meditMaterials[1] = m
	local ok = saveMaxFile stepFile quiet:true
	logLine ("  step file " + stepFile + " saved=" + (ok as string))
	meditMaterials[1] = noteMat (StandardMaterial name:"slot1_replacement")
)

fn i_blend =
(
	local b = noteMat (Blend name:"blend_mtl")
	b.map1 = ts_std "std_in_blend"
	b.map2 = ts_std "std_in_blend_2"
	ts_onNode b "blend_node" [88, 15, 0]
)

fn i_sameName =
(
	ts_onNode (ts_std "std_samename") "std_samename_a" [91, 15, 0]
	ts_onNode (ts_std "std_samename") "std_samename_b" [94, 15, 0]
	ts_onNode (ts_std ("std_" + (bit.intAsChar 233))) "std_e_node" [97, 15, 0]
)

fn i_mapShare =
(
	local t = ts_bmp "map_shared_std" "shared_std.tga"
	local a = ts_std "std_mapshare_a"
	a.diffuseMap = t
	ts_onNode a "std_mapshare_a_node" [40, 17, 0]
	local b = ts_std "std_mapshare_b"
	b.diffuseMap = t
	ts_onNode b "std_mapshare_b_node" [43, 17, 0]
)

fn i_checker =
(
	local m = ts_std "std_checker"
	m.diffuseMap = Checker name:"map_checker"
	ts_onNode m "std_checker_node" [46, 17, 0]
)

fn i_phong =
(
	local m = ts_std "std_phong"
	m.shaderType = 5
	logLine ("  std_phong shader " + (m.shaderByName as string))
	ts_onNode m "std_phong_node" [49, 17, 0]
)

fn group_standard =
(
	tryItem "M1 std_diffuse on box_plain" i_stdDiffuse
	tryItem "M2 std_values" i_stdValues
	tryItem "M3 std_filter, std_additive" i_stdAlpha
	tryItem "M4 std_opmap, std_opmap_off, std_diff_is_op" i_stdOpacity
	tryItem "M5 std_spec, std_spec_off" i_stdSpec
	tryItem "M6 std_diff_off, std_folders, std_relative" i_stdDiffOffFolders
	tryItem "M7 std_anim" i_stdAnim
	tryItem "M8 std_shared" i_stdShared
	tryItem "M9 M10 multi_a, multi_nested, multi_b" i_multi
	tryItem "M11 std_sample and the step file" i_stdSampleStep
	tryItem "M13 blend_mtl" i_blend
	tryItem "M14 std_samename twice, std_e" i_sameName
	tryItem "M15 std_mapshare_a, std_mapshare_b" i_mapShare
	tryItem "M16 std_checker" i_checker
	tryItem "M18 std_phong" i_phong
)

-- =============================================================================================
-- Materials made for the edits that follow Convert (stream D)

fn i_stdNomap =
(
	ts_onNode (ts_std "std_nomap") "std_nomap_node" [52, 17, 0]
	local m = ts_std "std_untouched"
	m.diffuseMap = Bitmaptexture filename:(texDir + "untouched.tga")
	ts_onNode m "std_untouched_node" [55, 17, 0]
)

fn i_multiOne =
(
	local mm = ts_multi "multi_one" 1
	mm[1] = ts_std "std_multi_one_1"
	ts_onNode mm "multi_one_a" [58, 17, 0]
	ts_onNode mm "multi_one_b" [61, 17, 0]
)

fn i_nelEmpty =
(
	ts_onNode (ts_nel "nel_empty" undefined) "nel_empty_node" [64, 17, 0]
	local b = ts_nel "nel_slot_on_empty" undefined
	b.bEnableSlot_2 = true
	ts_onNode b "nel_slot_on_empty_node" [67, 17, 0]
	ts_onNode (ts_nel "nel_slot2_empty" (ts_bmp "map_slot2_empty" "slot2_empty.tga")) "nel_slot2_empty_node" [70, 17, 0]
)

fn i_nelSample =
(
	local m = ts_nel "nel_sample" (ts_bmp "map_nel_sample" "nel_sample.tga")
	ts_onNode m "nel_sample_node" [73, 17, 0]
	meditMaterials[2] = m
)

fn group_following =
(
	tryItem "M17 std_nomap, std_untouched" i_stdNomap
	tryItem "multi_one" i_multiOne
	tryItem "N7 nel_empty, nel_slot_on_empty, nel_slot2_empty" i_nelEmpty
	tryItem "N15 nel_sample in sample slot 2" i_nelSample
)

-- =============================================================================================
-- N. NeL Materials (the machine's script)

fn i_nelBasic =
(
	local m = ts_nel "nel_basic" (ts_bmp "map_nel_basic_1" "nel_basic_1.tga")
	ts_setSlot m 2 (ts_bmp "map_nel_basic_2" "nel_basic_2.tga")
	ts_nelBasic m (color 180 160 140) 100
	ts_onNode m "nel_box" [40, 20, 0]
)

fn i_nelAlpha =
(
	local a = ts_nel "nel_alphatest" (ts_bmp "map_alphatest" "alphatest.tga")
	a.bAlphaTest = true
	ts_onNode a "nel_alphatest_node" [43, 20, 0]
	local b = ts_nel "nel_alphablend" (ts_bmp "map_alphablend" "alphablend.tga")
	b.bAlphaBlend = true
	b.iBlendSrcFunc = 3
	b.iBlendDestFunc = 4
	ts_onNode b "nel_alphablend_node" [46, 20, 0]
)

fn i_nelLightmap =
(
	local m = ts_nel "nel_lightmap" (ts_bmp "map_lightmap_base" "lightmap_base.tga")
	m.iShaderType = 4
	m.bLightMap = true
	m.iLightMapChannel = 2
	local fl = Plane length:10 width:10 lengthsegs:2 widthsegs:2 name:"lm_floor"
	fl.pos = [150, 0, 0]
	fl.mapCoords = true
	convertToMesh fl
	ts_channel2 fl
	fl.material = m
	local lmc = #(#(638, "1"), #(639, "10 20 30 255"), #(640, "40 50 60 255"), #(641, "70 80 90 255"))
	join lmc #(#(655, "200 210 220 255"), #(656, "190 180 170 255"), #(657, "160 150 140 255"))
	ts_appTable fl lmc
	local r1 = ts_meshBox "lm_recv_1" [148, 0, 0] [1, 1, 1]
	ts_channel2 r1
	r1.material = m
	ts_app r1 (g_B + 567) "2"
	local r2 = ts_meshBox "lm_recv_2" [152, 0, 0] [1, 1, 1]
	ts_channel2 r2
	r2.material = m
	with animate on ( at time 10 ( rotate r2 (eulerAngles 0 0 30) ) )
	local s = ts_nel "nel_stained" (ts_bmp "map_stained" "stained.tga")
	s.bStainedGlassWindow = true
	s.bAlphaBlend = true
	ts_nelBasic s (color 120 200 255) 50
	local o = ts_meshBox "lm_occluder" [150, 2, 1] [2, 0.2, 2]
	o.material = s
)

fn i_nelWater =
(
	local m = ts_nel "nel_water" (ts_bmp "map_water_1" "water_1.tga")
	m.iShaderType = 6
	m.bWater = true
	-- slots 1 (environment), 5 (bump) and 6 (displace) are required by both exporters; 2, 3, 4 and 7 are optional
	for i = 2 to 7 do ts_setSlot m i (ts_bmp ("map_water_" + (i as string)) ("water_" + (i as string) + ".tga"))
	m.fWaterHeightFactor = 2.0
	m.iWaterPoolID = 1
	m.fBumpUScale = 0.02
	m.fBumpVScale = 0.03
	local p = Plane length:4 width:4 lengthsegs:2 widthsegs:2 name:"water_a"
	p.pos = [50, 0, 0]
	p.mapCoords = true
	convertToMesh p
	p.material = m
)

fn i_nelShaders =
(
	local a = ts_nel "nel_specular" (ts_bmp "map_specular_1" "specular_1.tga")
	a.iShaderType = 5
	ts_setSlot a 2 (ts_bmp "map_specular_2" "specular_2.tga")
	ts_onNode a "nel_specular_node" [49, 20, 0]
	local b = ts_nel "nel_usercolor" (ts_bmp "map_usercolor" "usercolor.tga")
	b.iShaderType = 3
	b.cUserColor = color 20 200 40
	ts_onNode b "nel_usercolor_node" [52, 20, 0]
	local c = ts_nel "nel_perpixel" (ts_bmp "map_perpixel" "perpixel.tga")
	c.iShaderType = 7
	ts_onNode c "nel_perpixel_node" [55, 20, 0]
	local d = ts_nel "nel_perpixel_nospec" (ts_bmp "map_perpixel_nospec" "perpixel_nospec.tga")
	d.iShaderType = 8
	ts_onNode d "nel_perpixel_nospec_node" [58, 20, 0]
)

fn i_nelMultitex =
(
	local m = ts_nel "nel_multitex" (ts_bmp "map_multitex_1" "multitex_1.tga")
	ts_setSlot m 2 (ts_bmp "map_multitex_2" "multitex_2.tga")
	m.iRgbOperation_2 = 2
	m.cConstant_2 = color 100 150 200
	ts_onNode m "nel_multitex_node" [61, 20, 0]
)

fn i_nelMultiBitmap =
(
	local t = NelBitmapTexture name:"map_multibitmap"
	-- a scripted map that extends the Bitmap: its file and placement may be the delegate's only
	try ( t.filename = texDir + "multi_a.tga" )
	catch
	(
		logLine ("  multi bitmap file through the delegate: " + (getCurrentException()))
		t.delegate.filename = texDir + "multi_a.tga"
	)
	try ( t.coords.V_Tiling = 0.9 )
	catch
	(
		logLine ("  multi bitmap placement through the delegate: " + (getCurrentException()))
		t.delegate.coords.V_Tiling = 0.9
	)
	t.bitmap1FileName = texDir + "multi_b.tga"
	t.bitmap2FileName = texDir + "multi_c.tga"
	local mbFile = "?"
	try ( mbFile = t.filename ) catch ( try ( mbFile = t.delegate.filename ) catch () )
	logLine ("  multi bitmap file [" + mbFile + "], bitmap 1 [" + t.bitmap1FileName + "], bitmap 2 [" + t.bitmap2FileName + "]")
	local m = ts_nel "nel_multibitmap" t
	ts_onNode m "nel_multibitmap_node" [64, 20, 0]
)

fn i_nelKeyed =
(
	local m = ts_nel "nel_keyed" (ts_bmp "map_keyed" "keyed.tga")
	with animate on
	(
		at time 10 ( m.iShader = 2 )
		at time 10 ( m.cDiffuse = color 0 255 0 )
	)
	local n = ts_onNode m "nel_keyed_node" [67, 20, 0]
	ts_app n (g_B + 587) "1"
	local b = ts_nel "nel_onoff" (ts_bmp "map_onoff" "onoff.tga")
	ts_onNode b "nel_onoff_node" [70, 20, 0]
	-- the corpus's On/Off controller (984b8d27-938f3e43), one toggle at frame 10, on each of the three switches
	-- each switch on its own: a class the machine lacks takes neither the other switches nor the lines below with it
	for pn in #("bWater", "bLightMap", "bExportTextureMatrix") do
	(
		try
		(
			local c = On_Off()
			setPropertyController b pn c
			addNewKey c 10f
			local now = getPropertyController b pn
			logLine ("  nel_onoff " + pn + " controller " + ((classOf now) as string) + ", class id " + (((classOf now).classID) as string) + ", keys " + (now.keys.count as string))
			if (classOf now) as string != "On_Off" do ts_problem ("nel_onoff " + pn + ": the controller is " + ((classOf now) as string) + ", not On_Off")
		)
		catch ( ts_problem ("nel_onoff " + pn + ": no On/Off controller: " + (getCurrentException())) )
	)
	try ( logLine ("  nel_keyed iShader controller " + ((classOf m.iShader.controller) as string)) )
	catch ( logLine ("  nel_keyed iShader controller not read: " + (getCurrentException())) )
	try ( logLine ("  nel_onoff bWater controller " + ((classOf b.bWater.controller) as string)) )
	catch ( logLine ("  nel_onoff bWater controller not read: " + (getCurrentException())) )
)

fn i_nelVertexColor =
(
	local m = ts_nel "nel_vertexcolor" (ts_bmp "map_vertexcolor" "vertexcolor.tga")
	m.bColorVertex = true
	m.bAlphaVertex = true
	local v = ts_meshBox "vc_box" [66, 0, 0] [1, 1, 1]
	ts_vertexColors v true
	v.material = m
)

fn i_nelUnlitTexgen =
(
	local a = ts_nel "nel_unlit" (ts_bmp "map_unlit" "unlit.tga")
	a.bUnlighted = true
	a.fZBias = 0.5
	ts_onNode a "nel_unlit_node" [73, 20, 0]
	local b = ts_nel "nel_texgen" (ts_bmp "map_texgen" "texgen.tga")
	b.bTexGen_1 = true
	ts_onNode b "nel_texgen_node" [76, 20, 0]
)

fn i_nelAccent =
(
	ts_onNode (ts_nel ("nel_" + (bit.intAsChar 233)) (ts_bmp "map_nel_e" "nel_e.tga")) "nel_e_node" [79, 20, 0]
)

fn i_nelDelegates =
(
	local a = ts_nel "nel_deleg_other" (ts_bmp "map_deleg_slot" "deleg_slot.tga")
	a.delegate.diffuseMap = ts_bmp "map_deleg_other" "deleg_other.tga"
	ts_onNode a "nel_deleg_other_node" [82, 20, 0]
	local t = ts_bmp "map_deleg_amb" "deleg_amb.tga"
	local b = ts_nel "nel_deleg_amb" t
	b.delegate.adTextureLock = false
	b.delegate.ambientMap = t
	b.delegate.ambientMapEnable = true
	ts_onNode b "nel_deleg_amb_node" [85, 20, 0]
	local c = ts_nel "nel_deleg_noamb" (ts_bmp "map_deleg_noamb" "deleg_noamb.tga")
	c.delegate.adTextureLock = false
	c.delegate.ambientMap = undefined
	ts_onNode c "nel_deleg_noamb_node" [88, 20, 0]
	local d = ts_nel "nel_deleg_spec" (ts_bmp "map_deleg_spec_1" "deleg_spec_1.tga")
	ts_setSlot d 2 (ts_bmp "map_deleg_spec_2" "deleg_spec_2.tga")
	d.delegate.specularMap = ts_bmp "map_deleg_spec_own" "deleg_spec_own.tga"
	d.delegate.specularMapEnable = true
	ts_onNode d "nel_deleg_spec_node" [91, 20, 0]
)

fn i_nelReflectMix =
(
	local a = ts_nel "nel_reflect" (ts_bmp "map_reflect_1" "reflect_1.tga")
	ts_setSlot a 2 (Reflect_Refract name:"map_reflect_refract")
	ts_onNode a "nel_reflect_node" [94, 20, 0]
	local mx = Mix name:"map_mix"
	mx.map1 = ts_bmp "map_mix_1" "mix_1.tga"
	mx.map2 = ts_bmp "map_mix_2" "mix_2.tga"
	local b = ts_nel "nel_mix" undefined
	ts_setSlot b 1 mx
	ts_onNode b "nel_mix_node" [97, 20, 0]
)

fn i_multiTwo =
(
	local mm = ts_multi "multi_two" 3
	mm[1] = ts_nel "nel_two_1" (ts_bmp "map_two_1" "two_1.tga")
	mm[2] = ts_nel "nel_two_2" (ts_bmp "map_two_2" "two_2.tga")
	mm[3] = ts_std "std_two_unused"
	local b = ts_meshBox "multi_two_node" [40, 22, 0] [1, 1, 1]
	for f = 1 to b.numfaces do setFaceMatID b f (ts_alt f 2)
	update b
	b.material = mm
)

fn i_building =
(
	local mh = ts_multi "multi_hall" 3
	for i = 1 to 3 do
	(
		local m = ts_nel ("nel_hall_" + (i as string)) (ts_bmp ("map_hall_" + (i as string)) ("hall_" + (i as string) + ".tga"))
		m.bTwoSided = true
		m.delegate.twoSided = true
		mh[i] = m
	)
	local b = ts_meshBox "building" [120, 20, 0] [8, 8, 4]
	for f = 1 to b.numfaces do setFaceMatID b f (if f <= 2 then 1 else (if f <= 4 then 2 else 3))
	update b
	b.material = mh
	ts_group b
)

fn group_nel =
(
	tryItem "N1 nel_basic on nel_box" i_nelBasic
	tryItem "N2 nel_alphatest, nel_alphablend" i_nelAlpha
	tryItem "N3 the lightmap set" i_nelLightmap
	tryItem "N4 nel_water on water_a" i_nelWater
	tryItem "N5 the shaders 5, 3, 7, 8" i_nelShaders
	tryItem "N6 nel_multitex" i_nelMultitex
	tryItem "N8 nel_multibitmap" i_nelMultiBitmap
	tryItem "N9 nel_keyed, nel_onoff" i_nelKeyed
	tryItem "N10 nel_vertexcolor on vc_box" i_nelVertexColor
	tryItem "N11 nel_unlit, nel_texgen" i_nelUnlitTexgen
	tryItem "N12 nel_e" i_nelAccent
	tryItem "N13 the maps of the material under a NeL Material" i_nelDelegates
	tryItem "N14 nel_reflect, nel_mix" i_nelReflectMix
	tryItem "N16 multi_two" i_multiTwo
	tryItem "G2 M12 building with multi_hall" i_building
)

-- =============================================================================================
-- U. Map placements: a plane per case, a NeL Material whose slot 1 is the Standard material's
-- Diffuse Bitmap (baked); the Standard twins on a plain Standard material

fn ts_coords t props =
(
	for pr in props do setProperty t.coords pr[1] pr[2]
)

-- the controller of a placement coordinate, by the function the script language has for it or,
-- failing that, by the property path (both logged)
fn ts_getController obj prop =
(
	local c = undefined
	try ( c = getPropertyController obj prop )
	catch ( logLine ("  getPropertyController not taken: " + (getCurrentException())) )
	if c == undefined do
	(
		if prop == "U_Offset" then c = obj.U_Offset.controller
		else if prop == "V_Offset" then c = obj.V_Offset.controller
	)
	c
)

fn ts_setController obj prop c =
(
	local ok = false
	try
	(
		setPropertyController obj prop c
		ok = true
	)
	catch ( logLine ("  setPropertyController not taken: " + (getCurrentException())) )
	if not ok do
	(
		if prop == "U_Offset" then obj.U_Offset.controller = c
		else if prop == "V_Offset" then obj.V_Offset.controller = c
		logLine ("  " + prop + " controller set through the property path")
	)
)

fn ts_uvNel nm props texmatrix =
(
	local t = ts_bmp ("map_" + nm) (nm + ".tga")
	ts_coords t props
	local m = ts_nel ("uv_" + nm) t
	if texmatrix do m.bExportTextureMatrix = true
	local p = ts_plane ("uv_" + nm) [g_uvx, 25, 0]
	g_uvx += 3
	p.material = m
	t
)

fn ts_uvStd nm props =
(
	local t = ts_bmp ("map_s_" + nm) (nm + ".tga")
	ts_coords t props
	local m = ts_std ("uvs_" + nm)
	m.diffuseMap = t
	m.diffuseMapEnable = true
	local p = ts_plane ("uvs_" + nm) [g_uvsx, 28, 0]
	g_uvsx += 3
	p.material = m
	t
)

-- name, coordinate settings, Standard twin
global g_uvCases = #( \
	#("offset", #(#(#U_Offset, 0.25), #(#V_Offset, -0.1)), true), \
	#("tiling", #(#(#U_Tiling, 2.0), #(#V_Tiling, 3.0)), true), \
	#("uangle", #(#(#U_Angle, 30.0)), false), \
	#("vangle", #(#(#V_Angle, 40.0)), false), \
	#("wangle", #(#(#W_Angle, 30.0)), true), \
	#("combined", #(#(#U_Offset, 0.3), #(#V_Offset, 0.1), #(#U_Tiling, 2.0), #(#V_Tiling, 0.5), #(#W_Angle, 35.0)), true), \
	#("negtiling", #(#(#U_Tiling, -1.5)), true), \
	#("mirror", #(#(#U_Mirror, true)), false), \
	#("tileoff", #(#(#U_Tile, false)), false), \
	#("uvw_vw", #(#(#UVW_Type, 1)), false), \
	#("uvw_wu", #(#(#UVW_Type, 2)), false), \
	#("realworld", #(#(#realWorldScale, true)), false), \
	#("channel2", #(#(#mapChannel, 2)), true), \
	#("environ", #(#(#mappingType, 1), #(#mapping, 0)), false), \
	#("environ_screen_wu", #(#(#mappingType, 1), #(#mapping, 3), #(#UVW_Type, 2)), false), \
	#("planar", #(#(#mapping, 2)), false), \
	#("noise", #(#(#Noise_On, true)), false))

-- one case of the table, from g_uvName and g_uvProps (a function inside a loop does not see the
-- loop's locals)
fn i_uvOne = ( ts_uvNel g_uvName g_uvProps false )
fn i_uvsOne = ( ts_uvStd g_uvName g_uvProps )

fn i_uvTable =
(
	for c in g_uvCases do
	(
		g_uvName = c[1]
		g_uvProps = c[2]
		tryItem ("U " + g_uvName) i_uvOne
	)
)

fn i_uvCrop =
(
	local t = ts_bmp "map_crop" "crop.tga"
	t.apply = true
	t.cropPlace = 0
	t.clipu = 0.25
	t.clipv = 0.25
	t.clipw = 0.5
	t.cliph = 0.5
	local m = ts_nel "uv_crop" t
	local p = ts_plane "uv_crop" [g_uvx, 25, 0]
	g_uvx += 3
	p.material = m
)

fn i_uvSlotAlone =
(
	local t = ts_bmp "map_slot_alone" "slot_alone.tga"
	t.coords.W_Angle = 180.0
	local m = ts_nel "uv_slot_alone" undefined
	ts_setSlot m 1 t
	m.delegate.diffuseMap = copy t
	m.delegate.diffuseMapEnable = true
	local p = ts_plane "uv_slot_alone" [g_uvx, 25, 0]
	g_uvx += 3
	p.material = m
	g_slotAlone = m
)

fn i_uvSlot2SharedChannel =
(
	local m = ts_nel "uv_slot2_shared_channel" (ts_bmp "map_slot2_ch_1" "slot2_ch_1.tga")
	local t2 = ts_bmp "map_slot2_ch_2" "slot2_ch_2.tga"
	t2.coords.mapChannel = 1
	t2.coords.U_Tiling = 3.0
	ts_setSlot m 2 t2
	local p = ts_plane "uv_slot2_shared_channel" [g_uvx, 25, 0]
	g_uvx += 3
	p.material = m
)

fn i_uvTexMatrix = ( ts_uvNel "texmatrix" #(#(#U_Offset, 0.25)) true )

fn i_uvShared =
(
	local t = ts_bmp "map_shared_uv" "shared_uv.tga"
	ts_coords t #(#(#U_Offset, 0.2), #(#W_Angle, 20.0))
	local a = ts_nel "uv_shared_tm" t
	a.bExportTextureMatrix = true
	local pa = ts_plane "uv_shared_tm" [g_uvx, 25, 0]
	g_uvx += 3
	pa.material = a
	local b = ts_nel "uv_shared_bake" t
	local pb = ts_plane "uv_shared_bake" [g_uvx, 25, 0]
	g_uvx += 3
	pb.material = b
)

fn i_uvAnim0 =
(
	local t = ts_uvNel "anim0" #() false
	with animate on ( at time 10 ( t.coords.U_Offset = 0.5 ) )
)

fn i_uvAnim5 =
(
	local t = ts_uvNel "anim5" #() false
	with animate on
	(
		at time 5 ( t.coords.U_Offset = 0.2 )
		at time 10 ( t.coords.U_Offset = 0.5 )
	)
	local c = ts_getController t.coords "U_Offset"
	for i = c.keys.count to 1 by -1 do
	(
		if c.keys[i].time == 0f do deleteKey c i
	)
	logLine ("  anim5 keys left " + (c.keys.count as string))
	if c.keys.count != 2 do throw ("anim5 keeps " + (c.keys.count as string) + " keys, not the two at frames 5 and 10")
)

fn ts_linearLoop t prop =
(
	local c = linear_float()
	setProperty t.coords (prop as name) 0.0
	ts_setController t.coords prop c
	local k0 = addNewKey c 0f
	k0.value = 0.0
	local k1 = addNewKey c 100f
	k1.value = 1.0
	setBeforeORT c #loop
	setAfterORT c #loop
	if c.keys.count != 2 do ts_problem (prop + ": the linear controller holds " + (c.keys.count as string) + " keys, not 2")
)

fn i_uvLinear =
(
	local t = ts_uvNel "linear" #() true
	ts_linearLoop t "U_Offset"
	ts_linearLoop t "V_Offset"
)

fn i_uvBarge =
(
	local t28 = ts_bmp "map_placed_28" "placed_28.tga"
	ts_coords t28 #(#(#V_Tiling, 3.0), #(#W_Angle, 90.0))
	g_placed28 = ts_nel "placed_28" t28
	local mm = ts_multi "multi_barge" 2
	if g_slotAlone != undefined then mm[1] = g_slotAlone
	else throw "uv_barge needs the material of U15 (uv_slot_alone), which was not made"
	mm[2] = g_placed28
	local b = ts_meshBox "uv_barge" [g_uvx, 25, 0] [2, 1, 1]
	g_uvx += 3
	for f = 1 to b.numfaces do setFaceMatID b f (ts_alt f 2)
	update b
	b.material = mm
)

fn i_uvMirrorStd =
(
	local m = ts_nel "uv_mirror_std" (ts_bmp "map_mirror_slot" "mirror_slot.tga")
	local tm = ts_bmp "map_mirror_std" "mirror_std.tga"
	tm.coords.U_Mirror = true
	m.delegate.diffuseMap = tm
	local p = ts_plane "uv_mirror_std" [g_uvx, 25, 0]
	g_uvx += 3
	p.material = m
)

fn group_placementsNel =
(
	tryItem "U table of single settings" i_uvTable
	tryItem "U10 crop" i_uvCrop
	tryItem "U15 slot_alone" i_uvSlotAlone
	tryItem "U16 slot2_shared_channel" i_uvSlot2SharedChannel
	tryItem "U17 texmatrix" i_uvTexMatrix
	tryItem "U18 shared_tm, shared_bake" i_uvShared
	tryItem "U19 anim0" i_uvAnim0
	tryItem "U20 anim5" i_uvAnim5
	tryItem "U21 linear" i_uvLinear
	tryItem "U22 uv_barge" i_uvBarge
	tryItem "U23 mirror_std_under_nel" i_uvMirrorStd
)

fn i_uvsTable =
(
	for c in g_uvCases where c[3] do
	(
		g_uvName = c[1]
		g_uvProps = c[2]
		tryItem ("U [S] " + g_uvName) i_uvsOne
	)
)

fn i_uvsCrop =
(
	local t = ts_uvStd "crop" #()
	t.apply = true
	t.cropPlace = 0
	t.clipu = 0.25
	t.clipv = 0.25
	t.clipw = 0.5
	t.cliph = 0.5
)

fn i_uvsAnim0 =
(
	local t = ts_uvStd "anim0" #()
	with animate on ( at time 10 ( t.coords.U_Offset = 0.5 ) )
)

fn group_placementsStandard =
(
	tryItem "U [S] table" i_uvsTable
	tryItem "U10 [S] crop" i_uvsCrop
	tryItem "U19 [S] anim0" i_uvsAnim0
)

-- =============================================================================================
-- L. LOD (stream A's cases with its names and values; stream C's selector)

fn ts_cb nm pos axis deg sc par dist =
(
	local b = ts_cornerBox nm
	ts_place b pos axis deg sc par
	if dist != undefined do ts_dist b dist
	b
)

fn i_lodRot =
(
	local l = ts_cb "lod_rot_lister" [0, 0, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	ts_cb "lod_rot_l1" [3, 1, 0.5] [0, 0, 1] 40 [1, 1, 1] undefined "20"
	ts_cb "lod_rot_l2" [-2, 0, 1] [0, 0, 1] 0 [1, 1, 1] undefined "30"
	ts_lod l #("lod_rot_l1", "lod_rot_l2")
	ts_appTable l #(#(548, "0"), #(549, "0"), #(551, "1"), #(553, "2"))
)

fn i_lodScale =
(
	local l = ts_cb "lod_scale_lister" [5, 0, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	ts_cb "lod_scale_l1" [6, 1, 0] [0, 0, 1] 0 [2, 1, 0.5] undefined "20"
	ts_lod l #("lod_scale_l1")
)

fn i_lodMirror =
(
	local l = ts_cb "lod_mirror_lister" [10, 0, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	ts_cb "lod_mirror_l1" [11, 0, 0] [0, 0, 1] 0 [-1, -1, -1] undefined "20"
	ts_lod l #("lod_mirror_l1")
)

fn i_lodTurned =
(
	local l = ts_cb "lod_turned_lister" [0, 10, 0] [1, 0, 0] 30 [1, 1, 1] undefined "10"
	ts_cb "lod_turned_l1" [1, 11, 0.5] [0, 1, 1] 45 [1, 1, 1] undefined "20"
	ts_lod l #("lod_turned_l1")
)

fn i_lodNonCommuting =
(
	local l = ts_cb "lod_noncommuting_lister" [5, 10, 0] [1, 1, 1] 120 [0.6, 1, 1] undefined "10"
	ts_cb "lod_noncommuting_l1" [6, 11, 0] [1, 0, 0] 30 [1, 1, 1] undefined "20"
	ts_lod l #("lod_noncommuting_l1")
)

fn i_lodCoarse =
(
	local l = ts_cb "lod_coarse_lister" [0, 20, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	local c = ts_cb "lod_coarse_l1" [0.5, 20, 1] [1, 0, 0] 90 [1, 1, 1] undefined "20"
	ts_app c (g_B + 550) "1"
	local m = ts_std "std_lod_coarse"
	m.diffuse = color 60 160 60
	c.material = m
	ts_lod l #("lod_coarse_l1")
)

fn i_lodMrm =
(
	local l = ts_cb "lod_mrm_lister" [5, 20, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	local c = ts_cb "lod_mrm_l1" [6, 21, 0] [0, 1, 0] 15 [1, 1, 1] undefined "20"
	ts_app c (g_B + 554) "1"
	ts_lod l #("lod_mrm_l1")
)

fn i_lodNear =
(
	local l = ts_cb "lod_near_lister" [10, 20, 0] [0, 0, 1] 0 [1, 1, 1] undefined "50"
	ts_cb "lod_near_l1" [11, 20, 0] [0, 0, 1] 25 [1, 1, 1] undefined "20"
	ts_lod l #("lod_near_l1")
)

fn i_lodPdiff =
(
	local p = Dummy name:"lod_pdiff_parent" boxsize:[0.5, 0.5, 0.5]
	ts_place p [20, 0, 0] [0, 0, 1] 90 [1, 1, 1] undefined
	local l = ts_cb "lod_pdiff_lister" [2, 0, 0] [0, 0, 1] 0 [1, 1, 1] p "10"
	ts_cb "lod_pdiff_l1" [19, 3, 1] [0, 0, 1] 30 [1, 1, 1] undefined "20"
	ts_lod l #("lod_pdiff_l1")
)

fn i_lodPsame =
(
	local p = Dummy name:"lod_psame_parent" boxsize:[0.5, 0.5, 0.5]
	ts_place p [20, 10, 0] [0, 0, 1] 45 [1, 1, 1] undefined
	local l = ts_cb "lod_psame_lister" [1, 0, 0] [0, 0, 1] 0 [1, 1, 1] p "10"
	ts_cb "lod_psame_l1" [0, 2, 0] [1, 0, 0] 20 [1, 1, 1] p "20"
	ts_lod l #("lod_psame_l1")
)

fn i_lodOffset =
(
	local l = ts_cb "lod_offset_lister" [0, 30, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	local c = ts_cb "lod_offset_l1" [1, 30, 0] [0, 0, 1] 30 [1, 1, 1] undefined "20"
	c.objectOffsetPos = [0.5, 0, 0]
	c.objectOffsetRot = aq 25 [0, 1, 0]
	ts_lod l #("lod_offset_l1")
)

fn i_lodShared =
(
	local a = ts_cb "lod_shared_lister_a" [10, 30, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	local b = ts_cb "lod_shared_lister_b" [14, 30, 0] [0, 0, 1] 90 [1, 1, 1] undefined "10"
	ts_cb "lod_shared_l1" [12, 31, 0] [0, 0, 1] 0 [1, 1, 1] undefined "20"
	ts_lod a #("lod_shared_l1")
	ts_lod b #("lod_shared_l1")
)

fn i_lodCause2 =
(
	local l = ts_cb "lod_cause2_lister" [25, 20, 0] [0, 0, 1] 0 [1, 1, 1] undefined "10"
	ts_cb "lod_cause2_l1" [26, 21, 0] [1, 1, 1] 120 [0.961538, 1, 1] undefined "20"
	local c = ts_cb "lod_cause2_l2" [27, 20, 0] [1, 0, 0] 2.5 [1, 1, 1] undefined "30"
	ts_worldScale c [0.320526, 0.32253, 0.00151971]
	ts_setRot c (aq 5.238 [1, 0, 0])
	ts_lod l #("lod_cause2_l1", "lod_cause2_l2")
)

fn i_lodMat =
(
	local mm = ts_multi "multi_lod_mat" 2
	for i = 1 to 2 do
	(
		local m = ts_nel ("nel_lod_blend_" + (i as string)) (ts_bmp ("map_lod_blend_" + (i as string)) ("lod_blend_" + (i as string) + ".tga"))
		m.bAlphaBlend = true
		mm[i] = m
	)
	local l = ts_meshBox "lod_mat_lister" [100, 40, 0] [1, 1, 1]
	for f = 1 to l.numfaces do setFaceMatID l f (ts_alt f 2)
	update l
	l.material = mm
	ts_dist l "10"
	local c = ts_meshBox "lod_mat_l1" [101.5, 40, 0] [1, 1, 1]
	ts_app c (g_B + 550) "1"
	ts_dist c "20"
	c.material = ts_nel "nel_lod_opaque" (ts_bmp "map_nothing" "nothing.tga")
	ts_lod l #("lod_mat_l1")
)

fn ts_selLevel nm obj dist =
(
	obj.name = nm
	obj.pos = [100, 0, 0]
	convertToMesh obj
	ts_dist obj dist
	ts_app obj (g_B + 548) "0"
	ts_app obj (g_B + 549) "0"
	obj
)

fn i_lodSel3 =
(
	local l = ts_selLevel "lod_sel3_lister" (Box width:1 length:1 height:1 mapcoords:true) "10"
	ts_selLevel "lod_sel3_l2" (Cylinder radius:0.5 height:2 sides:8 heightsegs:1 mapcoords:true) "20"
	local c = ts_selLevel "lod_sel3_l3" (Pyramid width:1 depth:1 height:2 mapcoords:true) "30"
	ts_app c (g_B + 550) "1"
	local m = ts_std "std_coarse_red"
	m.diffuse = color 255 0 0
	c.material = m
	ts_lod l #("lod_sel3_l2", "lod_sel3_l3")
)

fn i_lodSel2 =
(
	local l = ts_selLevel "lod_sel2_lister" (Box width:1 length:1 height:1 mapcoords:true) "10"
	l.pos = [100, 10, 0]
	local c = ts_selLevel "lod_sel2_l2" (Cylinder radius:0.5 height:2 sides:8 heightsegs:1 mapcoords:true) "20"
	c.pos = [100, 10, 0]
	ts_lod l #("lod_sel2_l2")
)

fn i_lodMissing =
(
	local l = ts_box "lod_missing_lister" [100, 20, 0] [1, 1, 1]
	ts_box "lod_missing_l1" [101.5, 20, 0] [1, 1, 1]
	ts_lod l #("lod_none", "lod_missing_l1")
)

fn i_lodLm =
(
	local m = ts_nel "nel_lod_lm" (ts_bmp "map_lod_lm" "lod_lm.tga")
	m.iShaderType = 4
	m.bLightMap = true
	m.iLightMapChannel = 2
	local l = ts_meshBox "lod_lm_lister" [100, 30, 0] [1, 1, 1]
	ts_channel2 l
	l.material = m
	ts_dist l "10"
	local c = ts_box "lod_lm_l1" [101.5, 30, 0] [1, 1, 1]
	ts_dist c "20"
	ts_lod l #("lod_lm_l1")
)

fn i_tree =
(
	local a = ts_box "tree_a" [100, 45, 0] [1, 1, 2]
	a.material = ts_std "std_tree"
	ts_dist a "10"
	local b = ts_box "tree_a_lod" [101.5, 45, 0] [1, 1, 2]
	b.material = ts_std "std_tree_lod"
	ts_dist b "20"
	ts_lod a #("tree_a_lod")
)

fn group_lod =
(
	tryItem "L1 lod_rot" i_lodRot
	tryItem "L2 lod_scale" i_lodScale
	tryItem "L3 lod_mirror" i_lodMirror
	tryItem "L4 lod_turned" i_lodTurned
	tryItem "L5 lod_noncommuting" i_lodNonCommuting
	tryItem "L6 lod_coarse" i_lodCoarse
	tryItem "L7 lod_mrm" i_lodMrm
	tryItem "L8 lod_near" i_lodNear
	tryItem "L9 lod_pdiff" i_lodPdiff
	tryItem "L10 lod_psame" i_lodPsame
	tryItem "L11 lod_offset" i_lodOffset
	tryItem "L12 lod_shared" i_lodShared
	tryItem "L14 lod_cause2" i_lodCause2
	tryItem "L15 lod_mat" i_lodMat
	tryItem "L16 lod_sel3" i_lodSel3
	tryItem "L17 lod_sel2" i_lodSel2
	tryItem "L18 lod_missing" i_lodMissing
	tryItem "L20 lod_lm" i_lodLm
	tryItem "L22 tree_a" i_tree
)

-- =============================================================================================
-- LI. Lights

fn ts_lightRows l rt lm grp =
(
	ts_app l (g_B + 588) rt
	ts_app l (g_B + 590) lm
	if grp != undefined do ts_app l 41654687 grp
)

fn i_lightOmni =
(
	local l = Omnilight pos:[150, 0, 6] name:"light_omni"
	l.rgb = color 255 128 32
	l.multiplier = 2.5
	l.useFarAtten = true
	l.farAttenStart = 12.0
	l.farAttenEnd = 20.0
	ts_lightRows l "1" "1" "0"
	ts_dist l "15"
	ts_group l
)

fn i_lightSpot =
(
	local tg = targetObject pos:[150, 0, 0] name:"light_spot.target"
	local l = targetSpot pos:[156, 0, 6] target:tg name:"light_spot"
	l.hotspot = 30.0
	l.falloff = 50.0
	l.useNearAtten = true
	l.nearAttenStart = 1.0
	l.nearAttenEnd = 3.0
	ts_lightRows l "0" "1" "2"
	ts_group l
)

fn i_lightFreeSpot =
(
	local l = freeSpot pos:[144, 0, 6] name:"light_freespot"
	ts_lightRows l "1" "0" undefined
	ts_group l
)

fn i_lightDir =
(
	local l = Directionallight pos:[150, -6, 8] name:"light_dir"
	ts_lightRows l "1" "1" "1"
	ts_app l (g_B + 591) "1"
)

fn i_lightTargetDir =
(
	local tg = targetObject pos:[150, 6, 0] name:"light_tdir.target"
	local l = TargetDirectionallight pos:[150, 6, 8] target:tg name:"light_tdir"
	ts_lightRows l "1" "1" undefined
)

fn i_lightAmbient =
(
	local l = Omnilight pos:[146, 4, 6] name:"light_ambient"
	l.ambientOnly = true
	ts_lightRows l "1" "1" "1"
	ts_app l (g_B + 672) "1"
)

fn i_lightOff =
(
	local l = Omnilight pos:[154, 4, 6] name:"light_off"
	l.enabled = false
)

fn i_lightNone =
(
	local l = Omnilight pos:[146, -4, 4] name:"light_none"
	ts_lightRows l "0" "0" undefined
)

fn i_lightAnim =
(
	local l = Omnilight pos:[146, 0, 5] name:"light_anim"
	with animate on ( at time 10 ( l.rgb = color 0 0 255 ) )
	ts_lightRows l "1" "1" "0"
	ts_app l 41654686 "1"
	ts_app l 41654685 "testscene_anim"
)

fn i_lightExcl =
(
	local tg = targetObject pos:[150, 5, 0] name:"light_excl.target"
	local l = targetSpot pos:[150, 5, 6] target:tg name:"light_excl"
	if g_boxPlain != undefined then l.excludeList = #(g_boxPlain)
	else ts_problem "light_excl needs box_plain (M1) for its exclusion list, which was not made"
	l.castShadows = true
	ts_lightRows l "1" "1" "2"
	ts_appTable l #(#(568, "1.5"), #(569, "20"))
)

fn i_omni01 = ( Omnilight pos:[154, -4, 6] name:"Omni01" )

fn i_lightNelMod =
(
	local l = Omnilight pos:[154, 0, 5] name:"light_nelmod"
	local md = NelLight()
	addModifier l md
	if l.modifiers.count != 1 do ts_problem "the NeL Light modifier was not added to light_nelmod"
	md.bDynamic = true
	ts_app l 41654685 "(Use NelLight Modifier)"
)

fn i_lightHidden =
(
	local l = Omnilight pos:[158, 4, 6] name:"light_hidden"
	l.rgb = color 255 128 32
	l.multiplier = 2.5
	l.useFarAtten = true
	l.farAttenStart = 12.0
	l.farAttenEnd = 20.0
	ts_lightRows l "1" "1" "0"
	ts_group l
	hide l
	logLine ("  light_hidden isHidden " + (l.isHidden as string))
)

fn i_lightLayerHidden =
(
	local l = Omnilight pos:[158, -4, 6] name:"light_layer_hidden"
	l.rgb = color 255 128 32
	l.multiplier = 2.5
	l.useFarAtten = true
	l.farAttenStart = 12.0
	l.farAttenEnd = 20.0
	ts_lightRows l "1" "1" "0"
	ts_group l
	local ly = LayerManager.newLayerFromName "testscene_layer_hidden"
	ly.addNode l
	ly.ishidden = true
	logLine ("  light_layer_hidden layer ishidden " + (ly.ishidden as string) + ", node isHidden " + (l.isHidden as string))
	try ( logLine ("  light_layer_hidden isNodeHidden " + (l.isNodeHidden as string)) )
	catch ( logLine ("  isNodeHidden not read: " + (getCurrentException())) )
)

fn group_lights =
(
	tryItem "LI1 light_omni" i_lightOmni
	tryItem "LI2 light_spot" i_lightSpot
	tryItem "LI3 light_freespot" i_lightFreeSpot
	tryItem "LI4 light_dir" i_lightDir
	tryItem "LI5 light_tdir" i_lightTargetDir
	tryItem "LI6 light_ambient" i_lightAmbient
	tryItem "LI7 light_off" i_lightOff
	tryItem "LI8 light_none" i_lightNone
	tryItem "LI9 light_anim" i_lightAnim
	tryItem "LI10 light_excl" i_lightExcl
	tryItem "LI11 Omni01" i_omni01
	tryItem "LI12 light_nelmod" i_lightNelMod
	tryItem "LI13 light_hidden" i_lightHidden
	tryItem "LI14 light_layer_hidden" i_lightLayerHidden
)

-- =============================================================================================
-- C. Collision, PACS, accelerators

fn i_collision =
(
	local a = ts_box "col_ext" [40, 55, 0] [1, 1, 1]
	ts_appTable a #(#(613, "1"), #(614, "1"))
	ts_group a
	local b = ts_box "col_int" [43, 55, 0] [1, 1, 1]
	ts_app b (g_B + 613) "1"
	ts_group b
	hide b
	local c = ts_box "col_camera" [46, 55, 0] [1, 1, 1]
	ts_app c (g_B + 671) "2"
	local d = ts_box "col_nogroup" [81, 0, 0] [1, 1, 1]
	ts_app d (g_B + 613) "1"
)

fn i_pacsBox =
(
	local p = nel_pacs_box name:"pacs_box"
	p.baseObject.delegate.length = 3
	p.baseObject.delegate.width = 6
	p.baseObject.delegate.height = 2
	p.Reaction = 2
	p.CollisionMask = 5
	ts_place p [50, 55, 0] [0, 0, 1] 30 [1, 1, 1] undefined
	ts_group p
)

fn i_pacsCyl =
(
	local par = Dummy name:"pacs_parent" pos:[55, 55, 0] boxsize:[0.5, 0.5, 0.5]
	local c = nel_pacs_cylinder name:"pacs_cyl"
	c.baseObject.delegate.radius = 1.5
	c.baseObject.delegate.height = 4
	ts_place c [1, 0, 0] [0, 0, 1] 0 [1, 1, 1] par
	local a = nel_pacs_cylinder name:"pacs_cyl_anim" pos:[60, 55, 0]
	a.baseObject.delegate.radius = 1.0
	a.baseObject.delegate.height = 2
	with animate on ( at time 10 ( a.baseObject.delegate.radius = 2.5 ) )
)

fn i_pacsMod =
(
	local p = nel_pacs_box name:"pacs_box_mod" pos:[64, 55, 0]
	addModifier p (XForm())
	if p.modifiers.count != 1 do throw "the XForm was not added to pacs_box_mod"
)

fn i_pacsTrigger =
(
	local p = nel_pacs_box name:"pacs_box_trigger" pos:[68, 55, 0]
	p.EnterTrigger = true
	p.ExitTrigger = true
	p.Obstacle = false
	p.UserData0 = 1
	p.UserData1 = 2
	p.UserData2 = 3
	p.UserData3 = 4
)

fn i_pacsPlain =
(
	local a = nel_pacs_box name:"pacs_box_plain"
	ts_place a [72, 55, 0] [0, 0, 1] 15 [1.2, 1.2, 1.2] undefined
	local b = nel_pacs_cylinder name:"pacs_cyl_plain"
	ts_place b [76, 55, 0] [0, 0, 1] 60 [0.8, 0.8, 0.8] undefined
	if g_layer2 == undefined do g_layer2 = LayerManager.newLayerFromName "testscene_layer2"
	if g_layer2 == undefined do throw "the layer testscene_layer2 was not made"
	g_layer2.addNode b
)

fn i_accelerators =
(
	-- clusters of 2 m side by side on x: a 85-87, b 87-89, c 89-91; the portals stand in the planes x 87 and x 89
	local pa = Plane length:2 width:2 lengthsegs:1 widthsegs:1 name:"portal_a"
	ts_place pa [87, 55, 1] [0, 1, 0] 90 [1, 1, 1] undefined
	ts_appTable pa #(#(561, "33"))
	ts_group pa
	local pd = Plane length:2 width:2 lengthsegs:1 widthsegs:1 name:"portal_dyn"
	ts_place pd [89, 55, 1] [0, 1, 0] 90 [1, 1, 1] undefined
	ts_appTable pd #(#(561, "49"))
	ts_group pd
	local ca = ts_box "cluster_a" [86, 55, 0] [2, 2, 2]
	local audio = #(#(84682540, "STONEWALL"), #(84682541, "WOODWALL"), #(84682542, "testscene_sound"), #(84682543, "CAVE"))
	for r in audio do setAppData ca r[1] r[2]
	ts_app ca (g_B + 561) "430"
	ts_group ca
	local cb = ts_box "cluster_b" [88, 55, 0] [2, 2, 2]
	ts_app cb (g_B + 561) "66"
	ts_group cb
	local cc = ts_box "cluster_c" [90, 55, 0] [2, 2, 2]
	ts_app cc (g_B + 561) "34"
	ts_group cc
	-- an instance inside cluster_a, clusterize at its default: attached to that cluster
	local inside = ts_box "ig_in_cluster" [86, 55, 0.6] [0.4, 0.4, 0.4]
	ts_group inside
	local ab = ts_box "accel_both" [92, 55, 0] [1, 1, 1]
	ts_app ab (g_B + 561) "35"
	ts_group ab
)

fn i_pacsHidden =
(
	local p = nel_pacs_box name:"pacs_box_hidden"
	p.baseObject.delegate.length = 3
	p.baseObject.delegate.width = 6
	p.baseObject.delegate.height = 2
	p.Reaction = 2
	p.CollisionMask = 5
	ts_place p [96, 55, 0] [0, 0, 1] 30 [1, 1, 1] undefined
	ts_group p
	hide p
	logLine ("  pacs_box_hidden isHidden " + (p.isHidden as string))
)

fn group_collision =
(
	tryItem "C1 C2 C3 G13 collision meshes" i_collision
	tryItem "C4 pacs_box" i_pacsBox
	tryItem "C5 C6 pacs_cyl, pacs_cyl_anim" i_pacsCyl
	tryItem "C7 pacs_box_mod" i_pacsMod
	tryItem "C8 pacs_box_trigger" i_pacsTrigger
	tryItem "C9 pacs_box_plain, pacs_cyl_plain" i_pacsPlain
	tryItem "C10 C11 C12 portals, clusters, accel_both" i_accelerators
	tryItem "C13 pacs_box_hidden" i_pacsHidden
)

-- =============================================================================================
-- O. NeL objects and helpers

fn i_ps =
(
	local a = nel_ps pos:[40, 60, 0] name:"ps_a"
	a.ps_file_name = "testscene_fx.ps"
	setAppData a.baseObject 1970 a.ps_file_name
	a.PSParam0 = 0.25
	ts_group a
	local b = nel_ps pos:[43, 60, 0] name:"ps_noname"
	b.ps_file_name = ""
	setAppData b.baseObject 1970 ""
	g_dummyA = Dummy name:"dummy_a" pos:[46, 60, 0] boxsize:[0.5, 0.5, 0.5]
	local c = nel_ps name:"ps_plain"
	c.parent = g_dummyA
	c.pos = [46, 61, 0]
)

fn i_flare =
(
	local a = nel_flare pos:[52, 60, 1] name:"flare_a"
	a.texFileName0 = texDir + "flare.tga"
	a.PersistenceParam = 0.5
	nel_flare pos:[55, 60, 1] name:"flare_plain"
)

fn i_wave =
(
	local a = nel_wave_maker pos:[58, 60, 0] name:"wave_a"
	a.poolID = 1
	local b = nel_wave_maker pos:[61, 60, 0] name:"wave_plain"
	if g_layer2 == undefined do g_layer2 = LayerManager.newLayerFromName "testscene_layer2"
	if g_layer2 == undefined do throw "the layer testscene_layer2 was not made"
	g_layer2.addNode b
)

fn i_cameras =
(
	Freecamera pos:[64, 60, 2] name:"cam_free"
	local tg = Targetobject pos:[67, 63, 0] name:"cam_target.target"
	Targetcamera pos:[67, 60, 2] target:tg name:"cam_target"
)

fn i_dummies =
(
	local h = Dummy name:"dummy_hidden" pos:[70, 60, 0] boxsize:[0.5, 0.5, 0.5]
	hide h
)

fn i_dummyLink =
(
	local d = Dummy name:"dummy_link" pos:[73, 60, 0] boxsize:[0.5, 0.5, 0.5]
	local lc = Link_Constraint()
	d.transform.controller = lc
	if g_dummyA != undefined then lc.addTarget g_dummyA 0
	else throw "dummy_link needs dummy_a (O3) as its target, which was not made"
)

fn i_instances =
(
	local a = Dummy name:"ig_dummy_shape" pos:[76, 60, 0] boxsize:[0.5, 0.5, 0.5]
	ts_group a
	ts_app a 1970 "box_plain.shape"
	local b = ts_box "ig_mesh_shape" [79, 60, 0] [1, 1, 1]
	ts_group b
	ts_app b 1970 "testscene_other.shape"
	local c = Dummy name:"ig_dummy" pos:[82, 60, 0] boxsize:[0.5, 0.5, 0.5]
	ts_group c
	Dummy name:"dummy_nogroup" pos:[85, 60, 0] boxsize:[0.5, 0.5, 0.5]
	local e = ts_box "ig_named" [88, 60, 0] [1, 1, 1]
	ts_group e
	ts_appTable e #(#(562, "testscene_named"), #(563, "1"))
)

fn group_nelObjects =
(
	tryItem "O1 O2 O3 particle systems, dummy_a" i_ps
	tryItem "O4 flare_a, flare_plain" i_flare
	tryItem "O5 wave_a, wave_plain" i_wave
	tryItem "O6 cam_free, cam_target" i_cameras
	tryItem "O7 dummy_hidden" i_dummies
	tryItem "O8 dummy_link" i_dummyLink
	tryItem "O9 to O13 the instance group helpers" i_instances
)

-- =============================================================================================
-- B. Bones (a plain hierarchy under Bip01, no biped)

fn i_bones =
(
	g_bip01 = Dummy name:"Bip01" pos:[40, 70, 1] boxsize:[0.3, 0.3, 0.3]
	g_bipPelvis = BoneSys.createBone [40, 70, 1] [40, 70, 1.5] [0, 1, 0]
	g_bipPelvis.name = "Bip01 Pelvis"
	g_bipPelvis.parent = g_bip01
	g_bipSpine = BoneSys.createBone [40, 70, 1.5] [40, 70, 2.5] [0, 1, 0]
	g_bipSpine.name = "Bip01 Spine"
	g_bipSpine.parent = g_bipPelvis
	g_bipHead = BoneSys.createBone [40, 70, 2.5] [40, 70, 3.0] [0, 1, 0]
	g_bipHead.name = "Bip01 Head"
	g_bipHead.parent = g_bipSpine
	g_bipThigh = BoneSys.createBone [40, 70, 1] [40.3, 70, 0] [0, 1, 0]
	g_bipThigh.name = "Bip01 L Thigh"
	g_bipThigh.parent = g_bipPelvis
)

fn i_spineWitness =
(
	ts_worldScale g_bipSpine [1.2, 1, 0.8]
)

fn i_boneRows =
(
	ts_appTable g_bip01 #(#(619, "1"), #(620, "_ref_scale"))
	Dummy name:"Bip01_ref_scale" pos:[44, 70, 1] boxsize:[0.3, 0.3, 0.3]
	ts_appTable g_bipSpine #(#(619, "1"), #(620, "_ref_scale"))
	Dummy name:"Bip01 Spine_ref_scale" pos:[45, 71, 2] boxsize:[0.3, 0.3, 0.3]
	ts_appTable g_bipPelvis #(#(619, "1"), #(620, "_missing"))
	ts_appTable g_bipHead #(#(619, "1"), #(620, "_ref_scale"), #(611, "1"), #(612, "0.25"))
	Dummy name:"Bip01 Head_ref_scale" pos:[46, 71, 3] boxsize:[0.3, 0.3, 0.3]
	Dummy name:"bip01 head_ref_scale" pos:[47, 71, 3] boxsize:[0.3, 0.3, 0.3]
	ts_appTable g_bipThigh #(#(615, "20"), #(611, "1"), #(612, "0.5"))
	Dummy name:"Bip02 stray" pos:[48, 70, 1] boxsize:[0.3, 0.3, 0.3]
)

fn i_boneKeys =
(
	-- the bones are on TCB Rotation since correction 13 (B12): the keys go to a controller the anim tool reads
	with animate on
	(
		at time 10 ( rotate g_bipSpine (eulerAngles 0 10 0) )
		at time 10 ( rotate g_bipHead (eulerAngles 0 0 20) )
	)
	for b in #(g_bipSpine, g_bipHead) do
	(
		local kc = -1
		try ( kc = b.rotation.controller.keys.count ) catch ()
		logLine ("  " + b.name + " rotation controller " + ((classOf b.rotation.controller) as string) + ", keys " + (kc as string))
	)
)

fn i_swt =
(
	local md = SWT()
	addModifier g_bipThigh md
	md.swtPosValue = 0.5
	md.swtRotValue = 0.5
	md.swtScaleValue = 0.25
	if g_bipThigh.modifiers.count != 1 do throw "the SWT modifier was not added to Bip01 L Thigh"
	logLine ("  SWT on Bip01 L Thigh: " + ((classOf md) as string))
)

-- the bones and their root on the keyframe controllers of the corpus (Bezier Position, TCB Rotation; the scale is
-- Bezier Scale already): the skel tool reads no other, and reads an Euler XYZ rotation as none
fn i_boneControllers =
(
	for b in #(g_bip01, g_bipPelvis, g_bipSpine, g_bipHead, g_bipThigh) do
	(
		if b == undefined then ts_problem "a node of B1 was not made"
		else
		(
			try
			(
				local p = b.position.controller.value
				local q = b.rotation.controller.value
				b.position.controller = Bezier_Position()
				b.position.controller.value = p
				b.rotation.controller = TCB_Rotation()
				b.rotation.controller.value = q
				logLine ("  " + b.name + " controllers " + ((classOf b.position.controller) as string) + " " + ((classOf b.rotation.controller) as string) + " " + ((classOf b.scale.controller) as string) + ", position " + (b.position.controller.value as string) + ", rotation " + (b.rotation.controller.value as string))
			)
			catch ( ts_problem (b.name + ": its controllers were not changed: " + (getCurrentException())) )
		)
	)
)

fn group_bones =
(
	tryItem "B1 the bones" i_bones
	tryItem "X10 Bip01 Spine scaled along the world axes" i_spineWitness
	tryItem "B12 the bones on keyframe controllers" i_boneControllers
	tryItem "B2 to B6 the bone entries and reference nodes" i_boneRows
	tryItem "B7 bone keys" i_boneKeys
	tryItem "B11 SWT modifier on Bip01 L Thigh" i_swt
)

-- =============================================================================================
-- Skin (B8, B9, L13): the Skin modifier needs to be current in the Modify panel for its bones

fn ts_skin m bones explicitW =
(
	local sk = Skin()
	addModifier m sk
	-- version 9 builds a modifier's data when the stack is first evaluated (as for the UVW Map gizmo, X7)
	classOf m
	max modify mode
	select m
	modPanel.setCurrentObject sk
	local cur = undefined
	try ( cur = modPanel.getCurrentObject() ) catch ()
	logLine ("  " + m.name + " current object of the Modify panel: " + ((classOf cur) as string))
	for i = 1 to bones.count do skinOps.addBone sk bones[i] (if i == bones.count then 1 else 0)
	classOf m
	completeRedraw()
	local nb = skinOps.GetNumberBones sk
	local nv = skinOps.GetNumberVertices sk
	local mv = -1
	try ( mv = getNumVerts m ) catch ()
	logLine ("  " + m.name + " skin bones " + (nb as string) + ", skin vertices " + (nv as string) + ", mesh vertices " + (mv as string))
	local kind = "weighted by its envelopes"
	if explicitW and nv == 0 do kind = "weighted by its envelopes: the script language gave no vertices to weigh"
	if explicitW and nv > 0 do
	(
		for v = 1 to nv do skinOps.ReplaceVertexWeights sk v (ts_alt v bones.count) 1.0
		if bones.count > 1 do skinOps.ReplaceVertexWeights sk 1 #(1, 2) #(0.5, 0.5)
		local unweighted = 0
		for v = 1 to nv do ( if (skinOps.GetVertexWeightCount sk v) == 0 do unweighted += 1 )
		logLine ("  " + m.name + " vertices without a weight " + (unweighted as string) + ", weights of vertex 1 " + ((skinOps.GetVertexWeightCount sk 1) as string))
		if unweighted == 0 then kind = "with explicit weights on every vertex"
		else kind = "with explicit weights, " + (unweighted as string) + " vertices left to the envelopes"
	)
	max create mode
	clearSelection()
	logLine ("  " + m.name + " skin: " + kind)
	if nb != bones.count do ts_problem (m.name + ": the Skin holds " + (nb as string) + " bones, not " + (bones.count as string))
	sk
)

fn i_skinMesh =
(
	local m = Box width:0.5 length:0.5 height:2 heightsegs:4 mapcoords:true name:"skin_mesh"
	m.pos = [40, 70.5, 1]
	convertToMesh m
	ts_app m (g_B + 554) "1"
	ts_skin m #(g_bipPelvis, g_bipSpine, g_bipHead) true
)

fn i_skinClod =
(
	local m = Box width:0.5 length:0.5 height:2 heightsegs:4 mapcoords:true name:"skin_clod"
	m.pos = [41, 70.5, 1]
	convertToMesh m
	ts_app m (g_B + 618) "1"
	ts_skin m #(g_bipPelvis, g_bipSpine) true
)

fn i_lodSkin =
(
	local l = Box width:0.5 length:0.5 height:2 heightsegs:4 mapcoords:true name:"lod_skin_lister"
	l.pos = [39, 70.5, 1]
	convertToMesh l
	ts_dist l "10"
	-- the level and the list first, with the values of run 4 (the LOD stream's case), then the Skin
	local p = Dummy name:"lod_skin_l1_parent" boxsize:[0.5, 0.5, 0.5]
	ts_place p [0, 40, 0] [0, 0, 1] 30 [1, 1, 1] undefined
	ts_cb "lod_skin_l1" [1, 0, 0] [0, 0, 1] 0 [1, 1, 1] p "20"
	ts_lod l #("lod_skin_l1")
	ts_skin l #(g_bipPelvis, g_bipSpine) true
)

fn i_skinEnvelope =
(
	local m = Box width:0.5 length:0.5 height:2 heightsegs:4 mapcoords:true name:"skin_envelope"
	m.pos = [42, 70.5, 1]
	convertToMesh m
	ts_skin m #(g_bipPelvis, g_bipSpine) false
)

fn group_skin =
(
	if g_bipSpine == undefined then logLine "  the skin needs the bones: not made"
	else
	(
		tryItem "B8 skin_mesh" i_skinMesh
		tryItem "B9 skin_clod" i_skinClod
		tryItem "L13 lod_skin" i_lodSkin
		tryItem "B10 skin_envelope" i_skinEnvelope
	)
)

-- =============================================================================================
-- Morpher (R5, L21)

fn ts_morphTargets base names offsets =
(
	local ts = #()
	for i = 1 to names.count do
	(
		local t = copy base
		t.name = names[i]
		t.pos = base.pos + offsets[i]
		meshop.moveVert t #{1..4} [0, 0, 0.3 * i]
		update t
		hide t
		append ts t
	)
	ts
)

-- the channels of a Morpher given their targets, built where the machine lets it, and read back; the exporters
-- read the target references (101 and up), the program's Morpher the built channel: a channel left unbuilt is
-- logged, the Morpher stays; a channel without its target is a problem of the item
fn ts_morphBuild b mo targets =
(
	-- first as run 4 did it: every channel gets its target reference, which is what the exporters read
	for ch = 1 to targets.count do WM3_MC_BuildFromNode mo ch targets[ch]
	-- then the channels' own data, as a corpus Morpher has them: the stack evaluated, the Morpher current
	try
	(
		classOf b
		max modify mode
		select b
		modPanel.setCurrentObject mo
		for ch = 1 to targets.count do
		(
			if not (WM3_MC_HasData mo ch) do
			(
				local built = WM3_MC_BuildFromNode mo ch targets[ch]
				classOf b
				logLine ("  " + b.name + " channel " + (ch as string) + " built again from " + targets[ch].name + ": " + (built as string))
			)
			if not (WM3_MC_HasData mo ch) do
			(
				try
				(
					WM3_MC_Rebuild mo ch
					classOf b
					logLine ("  " + b.name + " channel " + (ch as string) + " rebuilt")
				)
				catch ( logLine ("  WM3_MC_Rebuild not taken: " + (getCurrentException())) )
			)
		)
	)
	catch ( logLine ("  " + b.name + ": the Morpher's channels were not built further: " + (getCurrentException())) )
	try ( max create mode ; clearSelection() ) catch ()
	completeRedraw()
	-- every channel read back: its name, its target, whether it holds data
	local unbuilt = 0
	local noTarget = 0
	for ch = 1 to targets.count do
	(
		local has = false
		try ( has = WM3_MC_HasData mo ch ) catch ()
		local tg = undefined
		try ( tg = WM3_MC_GetTarget mo ch ) catch ()
		local tgName = if tg == undefined then "none" else tg.name
		local chName = "?"
		try ( chName = WM3_MC_GetName mo ch ) catch ()
		logLine ("  " + b.name + " channel " + (ch as string) + " [" + chName + "] target " + tgName + ", holds data " + (has as string))
		if not has do unbuilt += 1
		if tg != targets[ch] do noTarget += 1
	)
	if unbuilt > 0 do
		logLine ("  WARNING " + b.name + ": " + (unbuilt as string) + " Morpher channels not built (the program's Morpher holds no offsets for them); the exporters read the target references, the Morpher stays")
	if noTarget > 0 do ts_problem (b.name + ": " + (noTarget as string) + " Morpher channels do not refer to their target node")
)

fn i_morph =
(
	local b = Box width:1 length:1 height:1 heightsegs:2 mapcoords:true name:"morph_base"
	b.pos = [54, 75, 0]
	convertToMesh b
	ts_app b (g_B + 554) "1"
	local ts = ts_morphTargets b #("morph_t1", "morph_t2") #([3, 0, 0], [6, 0, 0])
	local mo = Morpher()
	addModifier b mo
	ts_morphBuild b mo ts
)

fn i_lodMorph =
(
	local b = Box width:1 length:1 height:1 heightsegs:2 mapcoords:true name:"lod_morph_lister"
	b.pos = [100, 35, 0]
	convertToMesh b
	ts_dist b "10"
	local ts = ts_morphTargets b #("lod_morph_t") #([0, 2, 0])
	-- the level and the list first (run 4 lost them to a check that sat before them), then the Morpher
	local c = ts_box "lod_morph_l1" [101.5, 35, 0] [1, 1, 1]
	ts_dist c "20"
	ts_lod b #("lod_morph_l1")
	local mo = Morpher()
	addModifier b mo
	ts_morphBuild b mo ts
)

fn group_morph =
(
	tryItem "R5 morph_base" i_morph
	tryItem "L21 lod_morph" i_lodMorph
)

-- =============================================================================================
-- A. Animation

fn i_animBox =
(
	local a = ts_box "anim_box" [40, 80, 0] [1, 1, 1]
	ts_ctrl a
	a.position.controller.value = [40, 80, 0]
	with animate on
	(
		at time 5 ( a.pos = [40, 81, 0] )
		at time 10 ( a.pos = [40, 82, 1] )
		at time 10 ( rotate a (eulerAngles 0 0 45) )
	)
	local nt = notetrack "anim_notes"
	addNoteTrack a nt
	local k = addNewNoteKey nt.keys 0
	k.value = "lod_rot_l1 note"
	ts_appTable a #(#(800, "1"), #(801, "1"), #(566, "1"))
)

fn i_animAuto =
(
	local a = ts_box "anim_auto" [43, 80, 0] [1, 1, 1]
	ts_ctrl a
	a.position.controller.value = [43, 80, 0]
	with animate on ( at time 10 ( a.pos = [43, 81, 0] ) )
	ts_app a (g_B + 617) "1"
)

fn i_animSss =
(
	local a = ts_box "anim_sss" [46, 80, 0] [1, 1, 1]
	ts_app a (g_B + 802) "1"
)

fn i_animEuler =
(
	-- the default Euler XYZ rotation, keyed: the case of the anim tool's message for controllers it does not read
	local a = ts_box "anim_euler" [49, 80, 0] [1, 1, 1]
	with animate on ( at time 10 ( rotate a (eulerAngles 0 0 30) ) )
	ts_app a (g_B + 800) "1"
	logLine ("  anim_euler rotation controller " + ((classOf a.rotation.controller) as string))
)

fn group_animation =
(
	tryItem "A1 anim_box" i_animBox
	tryItem "A2 anim_auto" i_animAuto
	tryItem "A3 anim_sss" i_animSss
	tryItem "A4 anim_euler" i_animEuler
)

-- =============================================================================================
-- Z. The ligo brick and the zones: quad patches of 160 m on the 160 m grid, converted to NeL
-- patches by the machine's NeL Patch Converter (as nel_orient_zones.ms and nel_old_zone_to_ligo.ms do)

-- segs segments each way: a brick the zone template takes needs a vertex inside each cell edge (segs 2 or more)
fn ts_patch nm pos segs =
(
	local p = QuadPatch length:160 width:160 lengthsegs:segs widthsegs:segs name:nm
	p.pos = pos
	addModifier p (NeL_Convert())
	collapseStack p
	local cls = (classOf p) as string
	logLine ("  " + nm + " class after the conversion: " + cls)
	if cls != "RklPatch" do throw ("not a NeL patch: " + cls)
	-- the controllers the corpus's patches have: keyframe position, rotation and scale (as ts_ctrl gives them)
	ts_ctrl p
	p.position.controller.value = pos
	logLine ("  " + nm + " controllers " + ((classOf p.position.controller) as string) + " " + ((classOf p.rotation.controller) as string) + ", position " + (p.pos as string) + ", segments " + (segs as string) + " x " + (segs as string))
	p
)

-- the brick: 2 x 2 patches of 80 m, a vertex in the middle of each cell edge, its cell corners on the 160 m grid
fn i_patchBrick = ( ts_patch "1_AA" [400, 400, 0] 2 )

fn i_patchFrozen =
(
	local p = ts_patch "2_AA" [560, 400, 0] 1
	setAppData p 1266703979 "1"
	setAppData p 1266703978 "1"
	setAppData p 1342141818 "1"
	freeze p
)

fn i_patchMarker = ( ts_patch "[NELLIGO] Left help zone" [240, 400, 0] 1 )

fn i_patchModifier =
(
	local p = ts_patch "3_AA" [400, 560, 0] 1
	addModifier p (XForm())
	if p.modifiers.count != 1 do ts_problem "the XForm was not added to 3_AA"
	freeze p
)

fn group_patches =
(
	tryItem "Z1 1_AA" i_patchBrick
	tryItem "Z2 2_AA frozen" i_patchFrozen
	tryItem "Z3 the ligo marker" i_patchMarker
	tryItem "Z4 3_AA under an XForm, frozen" i_patchModifier
)

-- =============================================================================================
-- Stored values equal to the defaults (every other row of the property table is set off its
-- default by a group above, except interface.file, which names a second file)

fn i_rows =
(
	local n = getNodeByName "nel_box"
	if n != undefined then ts_appTable n #(#(565, "0"), #(613, "0"), #(548, "1"))
	else throw "the stored defaults need nel_box (N1), which was not made"
)

-- the members of the instance group that stand in no cluster: clusterize off (the entry 561 at 0: no accelerator,
-- no clusterize), so that the instance group export finds every clusterized instance in a cluster
fn i_clusterizeOff =
(
	local names = #("case_A_rot_scale", "case_B_world_scale", "case_B2_general_axis", "case_G_door_0", "case_G_door_90")
	join names #("building", "pacs_box", "pacs_box_hidden", "ps_a", "ig_mesh_shape", "ig_named", "ig_dummy_shape", "ig_dummy")
	local done = 0
	for nm in names do
	(
		local n = getNodeByName nm
		if n == undefined then logLine ("  clusterize off: no node " + nm)
		else
		(
			ts_app n (g_B + 561) "0"
			done += 1
		)
	)
	logLine ("  clusterize off on " + (done as string) + " of " + (names.count as string) + " nodes")
)

fn group_rows =
(
	tryItem "stored defaults on nel_box" i_rows
	tryItem "clusterize off outside the clusters" i_clusterizeOff
)

-- =============================================================================================
-- The listing

fn hx f =
(
	local s = "nan"
	try ( s = bit.intAsHex (bit.floatAsInt (f as float)) ) catch ()
	s
)

fn dc f =
(
	local s = "?"
	try ( s = (f as float) as string ) catch ()
	try ( s = formattedPrint (f as float) format:".9g" ) catch ()
	s
)

fn p3Text p = ( dc p.x + " " + dc p.y + " " + dc p.z )
fn p3Hex p = ( hx p.x + " " + hx p.y + " " + hx p.z )
fn qText q = ( dc q.x + " " + dc q.y + " " + dc q.z + " " + dc q.w )

fn ts_val o p =
(
	local r = "(not readable)"
	try ( r = (getProperty o p) as string ) catch ()
	r
)

fn listController f indent label c =
(
	if c == undefined then return ()
	local s = indent + label + " controller " + ((classOf c) as string)
	try
	(
		if c.keys.count > 0 do
		(
			s += " keys"
			for k in c.keys do s += " [" + (k.time as string) + " " + (k.value as string) + "]"
		)
	)
	catch ()
	format "%\n" s to:f
)

fn listMap f t indent =
(
	if t == undefined then ( format "%map: none\n" indent to:f; return () )
	format "%map [%] class %\n" indent t.name (classOf t) to:f
	-- a scripted map that extends the Bitmap keeps its file and placement in the Bitmap under it
	local src = t
	try ( t.filename ) catch ( try ( src = t.delegate ; format "%  (file, placement and crop of the map under it)\n" indent to:f ) catch () )
	try ( format "%  file [%]\n" indent src.filename to:f ) catch ()
	try
	(
		local c = src.coords
		local s = indent + "  coords: type " + (ts_val c #mappingType) + "/" + (ts_val c #mapping)
		s += " channel " + (ts_val c #mapChannel) + " uvw " + (ts_val c #UVW_Type)
		s += " mirror " + (ts_val c #U_Mirror) + " " + (ts_val c #V_Mirror)
		s += " tile " + (ts_val c #U_Tile) + " " + (ts_val c #V_Tile)
		s += " realworld " + (ts_val c #realWorldScale) + " noise " + (ts_val c #Noise_On)
		s += " offset " + (ts_val c #U_Offset) + " " + (ts_val c #V_Offset)
		s += " tiling " + (ts_val c #U_Tiling) + " " + (ts_val c #V_Tiling)
		s += " angle " + (ts_val c #U_Angle) + " " + (ts_val c #V_Angle) + " " + (ts_val c #W_Angle)
		format "%\n" s to:f
		try ( listController f (indent + "  ") "U_Offset" c.U_Offset.controller ) catch ()
		try ( listController f (indent + "  ") "V_Offset" c.V_Offset.controller ) catch ()
	)
	catch ()
	try
	(
		local s = indent + "  crop: apply " + (ts_val src #apply) + " place " + (ts_val src #cropPlace)
		s += " u " + (ts_val src #clipu) + " v " + (ts_val src #clipv) + " w " + (ts_val src #clipw) + " h " + (ts_val src #cliph)
		format "%\n" s to:f
	)
	catch ()
	try ( format "%  multi files [%] [%]\n" indent t.bitmap1FileName t.bitmap2FileName to:f ) catch ()
	try ( listMap f t.map1 (indent + "  ") ) catch ()
	try ( listMap f t.map2 (indent + "  ") ) catch ()
)

global g_listed = #()

fn listMaterial f m indent =
(
	if m == undefined then ( format "%material: none\n" indent to:f; return () )
	local c = (classOf m) as string
	format "%material [%] class %\n" indent m.name c to:f
	if (findItem g_listed m) > 0 then ( format "%  (listed above)\n" indent to:f; return () )
	append g_listed m
	if c == "Standardmaterial" do
	(
		for p in #(#ambient, #diffuse, #specular, #specularLevel, #glossiness, #selfIllumColor, #selfIllumAmount, \
			#useSelfIllumColor, #opacity, #twoSided, #opacityType, #shaderType, #adLock, #adTextureLock) do
			format "%  .% = %\n" indent p (ts_val m p) to:f
		try ( listController f (indent + "  ") "diffuse" m.diffuse.controller ) catch ()
		try ( listController f (indent + "  ") "opacity" m.opacity.controller ) catch ()
		for mp in #(#("diffuseMap", #diffuseMapEnable), #("ambientMap", #ambientMapEnable), \
			#("specularMap", #specularMapEnable), #("opacityMap", #opacityMapEnable)) do
		(
			format "%  % enable %\n" indent mp[1] (ts_val m mp[2]) to:f
			local t = undefined
			try ( t = getProperty m (mp[1] as name) ) catch ()
			listMap f t (indent + "    ")
		)
	)
	if c == "NelMaterial" do
	(
		for p in #(#iShaderType, #iShader, #bAlphaTest, #bAlphaBlend, #iBlendSrcFunc, #iBlendDestFunc, #bLightMap, \
			#iLightMapChannel, #bWater, #iWaterPoolID, #bColorVertex, #bAlphaVertex, #bUnlighted, #bStainedGlassWindow, \
			#bExportTextureMatrix, #fZBias, #cDiffuse, #pOpacity, #bTwoSided, #cUserColor, #iRgbOperation_2) do
			format "%  .% = %\n" indent p (ts_val m p) to:f
		for p in #(#iShader, #cDiffuse, #bWater, #bLightMap, #bExportTextureMatrix) do
			try ( listController f (indent + "  ") (p as string) (getPropertyController m p) ) catch ()
		for i = 1 to 8 do
		(
			local t = undefined
			try ( t = getProperty m (("tTexture_" + (i as string)) as name) ) catch ()
			local en = ts_val m (("bEnableSlot_" + (i as string)) as name)
			if t != undefined or en == "true" do
			(
				format "%  slot % enable % texgen %\n" indent i en (ts_val m (("bTexGen_" + (i as string)) as name)) to:f
				listMap f t (indent + "    ")
			)
		)
		local d = undefined
		try ( d = m.delegate ) catch ()
		format "%  under it:\n" indent to:f
		listMaterial f d (indent + "    ")
	)
	if c == "Multimaterial" do
	(
		for i = 1 to m.numsubs do
		(
			local sn = "?"
			try ( sn = m.names[i] as string ) catch ()
			format "%  slot % id % name [%]\n" indent i m.materialIDList[i] sn to:f
			listMaterial f m[i] (indent + "    ")
		)
	)
	if c == "Blend" do
	(
		listMaterial f m.map1 (indent + "    ")
		listMaterial f m.map2 (indent + "    ")
	)
)

fn listNode f n =
(
	local par = "(none)"
	if n.parent != undefined do par = n.parent.name
	local lay = "?"
	try ( lay = n.layer.name ) catch ()
	format "N [%] class % superclass % parent [%] layer [%] hidden % frozen %\n" n.name (classOf n) (superClassOf n) \
		par lay n.isHidden n.isFrozen to:f
	try
	(
		local s = "  controllers " + ((classOf n.controller) as string)
		try ( s += " " + ((classOf n.position.controller) as string) ) catch ()
		try ( s += " " + ((classOf n.rotation.controller) as string) ) catch ()
		try ( s += " " + ((classOf n.scale.controller) as string) ) catch ()
		format "%\n" s to:f
	)
	catch ()
	try ( format "  ctrl.pos % rot % scale %\n" (p3Text n.position.controller.value) \
		(qText n.rotation.controller.value) (p3Text n.scale.controller.value) to:f ) catch ()
	local t = n.transform
	format "  nodeTM % | % | % | %\n" (p3Text t.row1) (p3Text t.row2) (p3Text t.row3) (p3Text t.row4) to:f
	format "  nodeTM hex % | % | % | %\n" (p3Hex t.row1) (p3Hex t.row2) (p3Hex t.row3) (p3Hex t.row4) to:f
	try ( format "  parts rot % scale % scalerot % sign %\n" (qText t.rotationpart) (p3Text t.scalepart) \
		(qText t.scalerotationpart) t.determinantsign to:f ) catch ()
	if n.parent != undefined do
	(
		local lt = t * (inverse n.parent.transform)
		format "  localTM % | % | % | %\n" (p3Text lt.row1) (p3Text lt.row2) (p3Text lt.row3) (p3Text lt.row4) to:f
	)
	try ( format "  offset pos % rot % scale %\n" (p3Text n.objectOffsetPos) (qText n.objectOffsetRot) \
		(p3Text n.objectOffsetScale) to:f ) catch ()
	try ( for i = 1 to n.modifiers.count do
	(
		local md = n.modifiers[i]
		format "  modifier % [%] class %\n" i md.name (classOf md) to:f
		try ( format "    gizmo pos % rot % scale %\n" (p3Text md.gizmo.position) (qText md.gizmo.rotation) \
			(p3Text md.gizmo.scale) to:f ) catch ()
		if (classOf md) as string == "Morpher" do
		(
			for ch = 1 to 2 do
			(
				try
				(
					local tn = WM3_MC_GetTarget md ch
					local tnm = "(none)"
					if tn != undefined and tn != false do tnm = tn.name
					format "    channel % [%] target [%]\n" ch (WM3_MC_GetName md ch) tnm to:f
				)
				catch ()
			)
		)
	) ) catch ()
	try ( local pc = getPolygonCount n; format "  faces % vertices %\n" pc[1] pc[2] to:f ) catch ()
	try ( if n.material != undefined do format "  material [%]\n" n.material.name to:f ) catch ()
	for id in g_ids do
	(
		local v = undefined
		try ( v = getAppData n id ) catch ()
		if v != undefined do format "  appdata % = [%]\n" id v to:f
	)
	try
	(
		local v = getAppData n.baseObject 1970
		if v != undefined do format "  object appdata 1970 = [%]\n" v to:f
	)
	catch ()
)

fn writeListing =
(
	local f = createFile listingFile
	format "test scene listing\n" to:f
	format "program version %\n" ((maxVersion())[1]) to:f
	try ( format "units system % scale % display %\n" units.SystemType units.SystemScale units.DisplayType to:f ) catch ()
	try ( format "frame rate % range %\n" frameRate animationRange to:f ) catch ()
	format "texture folder named in the maps %\n" texDir to:f
	local sz = -1
	try ( sz = getFileSize sceneFile ) catch ()
	format "saved size of test_scene.max %\n" sz to:f
	format "\ngroups (name, state, materials made, saved size after the group)\n" to:f
	for g in g_groups do format "G % | % | % | %\n" g[1] g[2] g[3] g[4] to:f
	format "\nitems (group, item, made)\n" to:f
	for it in g_items do format "I % | % | %\n" it[1] it[2] it[3] to:f
	format "\nnodes, in the order of the scene\n" to:f
	for o in objects do
	(
		try ( listNode f o ) catch ( format "N [%] not listed: %\n" o.name (getCurrentException()) to:f )
	)
	format "\nmaterials of the scene\n" to:f
	for m in sceneMaterials do
	(
		try ( listMaterial f m "" ) catch ( format "material not listed: %\n" (getCurrentException()) to:f )
	)
	format "\nsample slots 1 and 2\n" to:f
	try ( listMaterial f meditMaterials[1] "" ) catch ()
	try ( listMaterial f meditMaterials[2] "" ) catch ()
	close f
)

-- =============================================================================================
-- The machine's own export of the shapes (for the host checks; last, may fail alone)

-- the NeL objects, the patches and the targets give no shape
fn ts_isNelObject o =
(
	local c = (classOf o) as string
	local noShape = #("nel_pacs_box", "nel_pacs_cylinder", "nel_ps", "nel_wave_maker", "RklPatch", "Targetobject")
	(findItem noShape c) > 0
)

-- nodes the machine's 2014 export plugin cannot take (none since lod_twin_lister left the file); a node named here
-- is written into export_log.txt as skipped
global g_exportSkip = #()
-- exported after all the others: nodes round 1 did not reach that the old plugin may not take
global g_exportLast = #("lod_morph_lister", "morph_base", "skin_mesh", "skin_clod", "lod_skin_lister")

fn ts_exportOne o f =
(
	local path = exportDir + o.name + ".shape"
	format "start %\n" o.name to:f
	flush f
	local res = "not run"
	try ( res = (NelExportShapeEx o path false false lightmapDir 0 0.25 1 true false false) as string )
	catch ( res = "exception: " + (getCurrentException()) )
	local sz = -1
	if doesFileExist path do sz = getFileSize path
	format "% | % | size %\n" o.name res sz to:f
	flush f
)

fn referenceExport =
(
	local f = createFile (exportDir + "export_log.txt")
	sliderTime = 0f
	local takes = #()
	local later = #()
	-- the shape-class nodes (rem_a and the spline cases) and the flares, last: no earlier run offered them
	local shapes = #()
	for o in objects do
	(
		local sc = superClassOf o
		if (sc == GeometryClass or sc == shape) and not (ts_isNelObject o) and not (matchPattern o.name pattern:"Bip*") do
		(
			if (findItem g_exportSkip o.name) > 0 then
				format "% | skipped (g_exportSkip)\n" o.name to:f
			else if sc == shape or ((classOf o) as string) == "nel_flare" then append shapes o
			else if (findItem g_exportLast o.name) > 0 then append later o
			else append takes o
		)
	)
	flush f
	for o in takes do ts_exportOne o f
	for o in later do ts_exportOne o f
	for o in shapes do ts_exportOne o f
	close f
)

-- =============================================================================================
-- The run

if alreadyThere then
(
	logLine ("test_scene.max is already in " + outDir + ": nothing made; run the script into an empty folder")
)
else
(
	resetMaxFile #noPrompt
	logLine ("program version " + ((maxVersion())[1] as string))
	try ( logLine ("units " + (units.SystemType as string) + " " + (units.SystemScale as string)) ) catch ()

	runGroup "names" withNames group_names
	runGroup "geometry" withGeometry group_geometry
	runGroup "splines" withSplines group_splines
	runGroup "transforms" withTransforms group_transforms
	runGroup "standard" withStandard group_standard
	runGroup "following" withFollowingEditMaterials group_following
	runGroup "nel" withNel group_nel
	runGroup "placements_nel" withPlacementNel group_placementsNel
	runGroup "placements_standard" withPlacementStandardTwins group_placementsStandard
	runGroup "lod" withLod group_lod
	runGroup "lights" withLights group_lights
	runGroup "collision" withCollision group_collision
	runGroup "nelobjects" withNelObjects group_nelObjects
	runGroup "bones" withBones group_bones
	runGroup "skin" withSkin group_skin
	runGroup "morph" withMorph group_morph
	runGroup "animation" withAnimation group_animation
	runGroup "patches" withPatches group_patches
	runGroup "rows" withPropertyRows group_rows

	sliderTime = 0f
	local saved = false
	try ( saved = saveMaxFile sceneFile quiet:true )
	catch ( logLine ("save error: " + (getCurrentException())) )
	local sz = -1
	if doesFileExist sceneFile do sz = getFileSize sceneFile
	logLine ("saved test_scene.max = " + (saved as string) + ", size " + (sz as string))

	try ( writeListing() ; logLine "listing written" )
	catch ( logLine ("listing not complete: " + (getCurrentException())) )

	if withReferenceExport then
	(
		try ( referenceExport() ; logLine "reference export done" )
		catch ( logLine ("reference export stopped: " + (getCurrentException())) )
	)
	else logLine "reference export: left out by its switch"

	local made = 0
	local notMade = 0
	for it in g_items do ( if it[3] then made += 1 else notMade += 1 )
	logLine ("items made " + (made as string) + ", not made " + (notMade as string))
)
logLine "H_test_scene finished"
close logFile
