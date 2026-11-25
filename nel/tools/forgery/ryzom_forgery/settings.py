"""Single unified TOML settings file for every Ryzom Forgery tool app
preference (export flow, Explorer favorites, generic search paths,
workspaces) -- one file at `config_dir()/"settings.toml"` instead of one
JSON file per concern, since a single, easy to read/edit-by-hand file is
what actually matters here over any of these being independently loadable.

`workspaces_root` is the one actual "data root" concept: a single folder,
shared across every Forgery app, containing one subfolder per editable
workspace (see workspaces.py). It is unrelated to `search_paths`, which
stays a read-only, priority-ordered list of extra folders to resolve assets
from (shapes' textures, .skel/.anim compatibility, panoply) -- see
search_paths_dialog.py.
"""

import copy
from dataclasses import asdict, dataclass, field
from typing import Dict, List, Optional

import tomlkit

from .config_dir import config_dir

TEXTURE_MODE_COPY_PNG = "copy_png"
TEXTURE_MODE_REFERENCE_ONLY = "reference_only"
TEXTURE_MODE_ZIP = "zip"

_SETTINGS_FILE_NAME = "settings.toml"


@dataclass
class SearchPathDir:
	path: str
	recursive: bool = False


EXCLUSION_KIND_FOLDER = "folder"
EXCLUSION_KIND_FILE = "file"


@dataclass
class ExclusionRule:
	"""One entry of Settings.exclusion_rules -- see workspaces.py's virtual
	category scan for how these are actually applied. `pattern` is a plain
	relative path (folder kind) or glob (file kind), relative to a
	workspace's own root.

	kind="folder": nothing under this folder counts anywhere -- not in the
	Wexplorer's virtual categories, not in search-path indexing.
	kind="file": matching files still show (bucketed into the "others"
	virtual category), but are never returned by search/indexing."""
	pattern: str
	kind: str = EXCLUSION_KIND_FOLDER


def _default_exclusion_rules() -> List[ExclusionRule]:
	"""exports/ avoids an import -> shape -> export loop (an exported file
	re-imported as if it were a source); build/ is derived/final output,
	not source -- dds/ lives inside it (build/dds/) rather than being its
	own top-level workspace subfolder, so it's covered by this same rule
	with no dedicated dds entry needed."""
	return [
		ExclusionRule(pattern="exports", kind=EXCLUSION_KIND_FOLDER),
		ExclusionRule(pattern="build", kind=EXCLUSION_KIND_FOLDER),
	]


@dataclass
class PanelState:
	"""One floating ImGui panel's remembered state (see
	object_editor_mixins/viewport_transform.py's own panel taskbar, and
	panel_improvements.md) -- open/closed plus its last on-screen position,
	restored at the next launch instead of always resetting to that
	panel's own hardcoded default spot."""
	open: bool
	x: float
	y: float


@dataclass
class Settings:
	explorer_favorites: List[str] = field(default_factory=list)
	search_paths: List[SearchPathDir] = field(default_factory=list)
	# Root folder containing one subfolder per workspace (see workspaces.py)
	# -- shared across every Forgery app.
	workspaces_root: Optional[str] = None
	# Name of the active workspace (subfolder of workspaces_root), or None
	# if no workspace is currently active.
	active_workspace: Optional[str] = None
	# Name of the active project (subfolder of workspaces_root, itself
	# holding one subfolder per workspace -- see workspaces.py). None is
	# also the marker used to detect a config that predates projects
	# (workspaces_root/active_workspace already set, but this still None)
	# -- same pattern as dpi_scale being None before this field existed,
	# see workspace_setup_dialog.py's migration flow.
	active_project: Optional[str] = None
	# User-editable exclusion rules applied to every workspace's virtual
	# category scan (see workspaces.py) and to search-path indexing -- see
	# ExclusionRule's own docstring for the folder/file distinction.
	# Defaults to _default_exclusion_rules() (exports/, build/) rather than
	# an empty list, since those two are needed for basic sane behavior
	# (see that function's docstring), not just examples.
	exclusion_rules: List[ExclusionRule] = field(default_factory=_default_exclusion_rules)
	# Per-workspace external mirror folder (see workspace_sync.py) -- keyed
	# by workspace name, same as active_workspace above. A workspace absent
	# from this dict has no sync folder configured (auto-mirroring is a
	# no-op for it). last_workspace_sync_folder is the most recently set
	# value across any workspace, used only to pre-fill a newly-created
	# workspace's own entry as a convenience default (see
	# workspace_setup_dialog.py's "Create" flow) -- never read back for an
	# existing workspace, which always uses its own dict entry instead.
	workspace_sync_folders: Dict[str, str] = field(default_factory=dict)
	last_workspace_sync_folder: Optional[str] = None
	# Restore-on-launch session state (see object_editor.py's
	# _save_session_state()/_restore_session_state()) -- where the Explorer
	# was browsing and which shape was loaded, so relaunching the app looks
	# like it was never closed. last_shape_bnp/last_bnp are set only when
	# the shape/folder being browsed lives inside a .bnp archive (a .bnp
	# has no real sub-folder concept of its own, so browsing "inside" one
	# is really still browsing last_folder, just displaying that archive's
	# contents -- see explorer.py's _current_bnp).
	last_folder: Optional[str] = None
	last_bnp: Optional[str] = None
	last_shape_path: Optional[str] = None
	last_shape_bnp: Optional[str] = None
	last_shape_name: Optional[str] = None
	last_scene_name: Optional[str] = None  # scenes/ file the last session was working on
	# Path to an external image editor executable (e.g. GIMP/Krita/Photoshop),
	# used by the Textures tab's "Edit" button (see object_editor.py) once a
	# texture already lives in the active workspace. None until the user
	# picks one in Settings -- the button stays disabled until then.
	image_editor_path: Optional[str] = None
	# Same idea as image_editor_path, but for plain text files (e.g. VS Code,
	# Notepad++, gedit) -- used by the Panoply section's "Edit" button once a
	# workspace panoply.cfg already exists (see object_editor.py's
	# _draw_global_panoply_section()).
	text_editor_path: Optional[str] = None
	# Folder containing the native Ryzom pipeline tool executables -- e.g.
	# zone_welder (never a Python port -- too slow, decision Nuno 2026-09-08),
	# used by Atyscape's "Build" pipeline (land_build.py) and other tools
	# (e.g. zone_dependencies) resolved by name from the same folder without
	# a settings field of their own. Generic, suite-wide
	# path like live_data_path/repository_paths -- editable from every
	# Forgery app's own Settings, not just the one(s) that happen to consume
	# it today (see ryzom_tools_setup_dialog.py).
	ryzom_tools_path: Optional[str] = None
	# UI text font -- key into app.py's _AVAILABLE_FONTS, and its size in
	# points. Applied once at startup (ForgeryApp.__init__ builds the font
	# atlas before the first frame) -- a change here only takes effect after
	# restarting the app, no live atlas rebuild.
	ui_font_name: str = "Roboto Bold"
	ui_font_size: float = 14.0
	# Manual DPI multiplier, set from the first-launch setup popup (see
	# workspace_setup_dialog.py) or Settings > UI later -- combined with the
	# auto-detected _dpi_scale() (app.py, RYZOM_FORGERY_DPI_SCALE env var
	# from ryztart) via app.py's _effective_ui_scale(), rather than
	# replacing it: ryztart's own detection stays the base, this is the
	# user's manual fine-tune on top. Same "next launch only" caveat as
	# ui_font_size/ui_font_name above. Defaults to 2.0 rather than 1.0 (no
	# scaling) -- picked as a starting point that reads reasonably on both
	# FullHD and 4K displays, since ryztart's own auto-detection isn't
	# always available/correct (e.g. launched directly via dev.sh).
	dpi_scale: float = 2.0
	# Root of the Ryzom Live client's own game-data folder (creature.packed_sheets,
	# item.packed_sheets, sheet_id.bin, .bnp archives, etc) -- distinct from
	# both workspaces_root (Forgery's own editable data) and search_paths
	# (arbitrary extra asset folders): this one is specifically the real
	# client install's "data" folder, needed to build the real skel/anim
	# lookup caches (see creature_ref.py, live_data.py). Auto-detected at
	# first launch via ryzom.ini (see live_data.py's detect_atys_live_data_path())
	# when possible -- see live_data_setup_dialog.py -- None until then or
	# until the user sets/confirms it.
	live_data_path: Optional[str] = None
	# Atyscape's Release/Dev toggle (project-todos/forgery/
	# landscape_editor__land_preview.md step 4) -- "visualisation" or
	# "edition", or None if the user has never touched the button yet (auto-
	# detected from ryzom-data's own configuration in that case, see
	# _detect_app_mode() in landscape_editor.py).
	landscape_editor_mode: Optional[str] = None
	# Remembered open/closed + on-screen position of each floating panel
	# (see PanelState's own docstring, panel_improvements.md) -- keyed by a
	# short panel id ("wind"/"bone_preview"/"bind"/"light"/"info"). A panel
	# absent from this dict just uses its own hardcoded first-launch default
	# spot, same as before this field existed.
	panel_states: Dict[str, PanelState] = field(default_factory=dict)
	# Atyscape's per-build-stage zone color overrides (project-todos/forgery/
	# landscape_editor__land_composition.md step 4's live color-tuning UI,
	# Nuno 2026-09-12) -- keyed by stage ("0".."3", zone_geometry.
	# zone_build_stage()'s own scale), each a ["#RRGGBB", "#RRGGBB"] low/high
	# pair (hex, hand-editable). A stage absent from this dict just uses
	# zone_geometry._STAGE_COLORS' own built-in default for it.
	landscape_zone_stage_colors: Dict[str, List[str]] = field(default_factory=dict)
	# Atyscape's "Low Poly" terrain toggle (project-todos/forgery/
	# landscape_editor__low_poly_mode.md, Nuno 2026-09-14, for weak GPUs) --
	# halves each patch's tessellation grid; False (normal quality) by
	# default.
	landscape_low_poly: bool = False
	# Patina's orbit camera turns around world Y instead of Z (the Y-up
	# convention of most 3D tools, vs Ryzom's Z-up) -- see OrbitCamera.y_up.
	orbit_y_up: bool = False
	# Last continent successfully opened in Atyscape's landscape editor
	# (project-todos/forgery/landscape_editor__startup_prefs.md, Nuno
	# 2026-09-19), offered for reload at the next launch -- same
	# restore-on-launch idea as last_folder/last_shape_path above, applied
	# to landscape_editor.py instead of object_editor.py. None until a
	# continent has ever been opened. Both names are needed to actually
	# reselect it later (landscape_editor.py's own _select_continent()
	# docstring: continent_name and selection_name can genuinely differ).
	last_landscape_continent_name: Optional[str] = None
	last_landscape_selection_name: Optional[str] = None


_load_cache: Optional[Settings] = None
_load_cache_mtime: Optional[float] = None


def load() -> Settings:
	"""Cached by the settings file's own mtime (checked via a cheap stat()
	call) -- tomlkit.parse() (needed to preserve comments/formatting for
	hand-editing, see this module's docstring) is slow enough that calling
	this uncached from a hot per-frame UI path (e.g. a texture row's Edit
	button, drawn once per material every frame) measurably cost several
	ms per call, per texture, found 2026-09-05 chasing a 60->30fps drop on
	the Textures/Materials tabs. save() below keeps this cache in sync
	directly (write-through) instead of relying on the stat() mtime alone,
	since two saves within the same filesystem mtime tick would otherwise
	serve the first save's stale content back. Returns a deepcopy of the
	cached instance either way (cache hit or miss) -- callers that mutate
	their own `load()` result without calling save() (there are some,
	e.g. one-off in-memory tweaks) must not see that mutation leak into
	every other caller sharing the same cached object."""
	global _load_cache, _load_cache_mtime
	path = config_dir() / _SETTINGS_FILE_NAME
	try:
		mtime = path.stat().st_mtime
	except OSError:
		mtime = None
	if _load_cache is not None and mtime == _load_cache_mtime:
		return copy.deepcopy(_load_cache)
	try:
		data = tomlkit.parse(path.read_text())
	except (OSError, tomlkit.exceptions.TOMLKitError):
		_load_cache = Settings()
		_load_cache_mtime = mtime
		return _load_cache

	settings = Settings()
	settings.explorer_favorites = list(data.get("explorer_favorites", []))
	settings.workspaces_root = data.get("workspaces_root") or None
	settings.active_workspace = data.get("active_workspace") or None
	settings.active_project = data.get("active_project") or None
	settings.workspace_sync_folders = {
		str(name): str(path) for name, path in data.get("workspace_sync_folders", {}).items()
	}
	settings.last_workspace_sync_folder = data.get("last_workspace_sync_folder") or None
	settings.last_folder = data.get("last_folder") or None
	settings.last_bnp = data.get("last_bnp") or None
	settings.last_shape_path = data.get("last_shape_path") or None
	settings.last_shape_bnp = data.get("last_shape_bnp") or None
	settings.last_shape_name = data.get("last_shape_name") or None
	settings.last_scene_name = data.get("last_scene_name") or None
	settings.image_editor_path = data.get("image_editor_path") or None
	settings.text_editor_path = data.get("text_editor_path") or None
	settings.ryzom_tools_path = data.get("ryzom_tools_path") or None
	settings.ui_font_name = data.get("ui_font_name") or settings.ui_font_name
	settings.ui_font_size = data.get("ui_font_size") or settings.ui_font_size
	settings.dpi_scale = data.get("dpi_scale") or settings.dpi_scale
	settings.live_data_path = data.get("live_data_path") or None
	settings.landscape_editor_mode = data.get("landscape_editor_mode") or None
	settings.landscape_low_poly = bool(data.get("landscape_low_poly", False))
	settings.orbit_y_up = bool(data.get("orbit_y_up", False))
	settings.last_landscape_continent_name = data.get("last_landscape_continent_name") or None
	settings.last_landscape_selection_name = data.get("last_landscape_selection_name") or None
	settings.panel_states = {
		str(name): PanelState(open=bool(entry.get("open", False)), x=float(entry.get("x", 0.0)), y=float(entry.get("y", 0.0)))
		for name, entry in data.get("panel_states", {}).items() if isinstance(entry, dict)
	}
	settings.landscape_zone_stage_colors = {
		str(stage): [str(c) for c in pair]
		for stage, pair in data.get("landscape_zone_stage_colors", {}).items()
		if isinstance(pair, list) and len(pair) == 2
	}

	settings.search_paths = [
		SearchPathDir(path=entry["path"], recursive=bool(entry.get("recursive", False)))
		for entry in data.get("search_paths", []) if isinstance(entry, dict) and "path" in entry
	]

	if "exclusion_rules" in data:
		# Key present (even as an empty list) means the user's own saved
		# state -- respected as-is, including a deliberately cleared list.
		# Malformed entries (missing "pattern") are silently skipped, same
		# tolerance as search_paths above.
		settings.exclusion_rules = [
			ExclusionRule(pattern=entry["pattern"], kind=entry.get("kind", EXCLUSION_KIND_FOLDER))
			for entry in data.get("exclusion_rules", []) if isinstance(entry, dict) and "pattern" in entry
		]
	# else: key absent (config predates this field) -- settings already
	# holds _default_exclusion_rules() from the Settings() constructor
	# above, nothing to do.

	_load_cache = settings
	_load_cache_mtime = mtime
	return copy.deepcopy(settings)


def save(settings: Settings) -> None:
	doc = tomlkit.document()
	doc.add(tomlkit.comment("Ryzom Forgery settings -- safe to edit by hand."))

	doc["explorer_favorites"] = settings.explorer_favorites

	if settings.workspaces_root is not None:
		doc["workspaces_root"] = settings.workspaces_root
	if settings.active_workspace is not None:
		doc["active_workspace"] = settings.active_workspace
	if settings.active_project is not None:
		doc["active_project"] = settings.active_project
	doc["workspace_sync_folders"] = dict(settings.workspace_sync_folders)
	if settings.last_workspace_sync_folder is not None:
		doc["last_workspace_sync_folder"] = settings.last_workspace_sync_folder
	if settings.last_folder is not None:
		doc["last_folder"] = settings.last_folder
	if settings.last_bnp is not None:
		doc["last_bnp"] = settings.last_bnp
	if settings.last_shape_path is not None:
		doc["last_shape_path"] = settings.last_shape_path
	if settings.last_shape_bnp is not None:
		doc["last_shape_bnp"] = settings.last_shape_bnp
	if settings.last_shape_name is not None:
		doc["last_shape_name"] = settings.last_shape_name
	if settings.last_scene_name is not None:
		doc["last_scene_name"] = settings.last_scene_name
	if settings.image_editor_path is not None:
		doc["image_editor_path"] = settings.image_editor_path
	if settings.text_editor_path is not None:
		doc["text_editor_path"] = settings.text_editor_path
	if settings.ryzom_tools_path is not None:
		doc["ryzom_tools_path"] = settings.ryzom_tools_path
	doc["ui_font_name"] = settings.ui_font_name
	doc["ui_font_size"] = settings.ui_font_size
	doc["dpi_scale"] = settings.dpi_scale
	if settings.live_data_path is not None:
		doc["live_data_path"] = settings.live_data_path
	if settings.landscape_editor_mode is not None:
		doc["landscape_editor_mode"] = settings.landscape_editor_mode
	doc["panel_states"] = {name: asdict(state) for name, state in settings.panel_states.items()}
	doc["landscape_zone_stage_colors"] = dict(settings.landscape_zone_stage_colors)
	doc["landscape_low_poly"] = settings.landscape_low_poly
	doc["orbit_y_up"] = settings.orbit_y_up
	if settings.last_landscape_continent_name is not None:
		doc["last_landscape_continent_name"] = settings.last_landscape_continent_name
	if settings.last_landscape_selection_name is not None:
		doc["last_landscape_selection_name"] = settings.last_landscape_selection_name

	doc["search_paths"] = [asdict(entry) for entry in settings.search_paths]
	doc["exclusion_rules"] = [asdict(entry) for entry in settings.exclusion_rules]

	directory = config_dir()
	directory.mkdir(parents=True, exist_ok=True)
	dest = directory / _SETTINGS_FILE_NAME
	dest.write_text(tomlkit.dumps(doc))

	global _load_cache, _load_cache_mtime
	_load_cache = copy.deepcopy(settings)
	try:
		_load_cache_mtime = dest.stat().st_mtime
	except OSError:
		_load_cache_mtime = None
