import fnmatch
import threading
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from panda3d.core import KeyboardButton, PNMImage, Texture as PandaTexture

from imgui_bundle import icons_fontawesome_6 as fa_icons, imgui, imgui_ctx

from pynel.ryzom_bnp import BnpReader, BnpError

from . import settings as app_settings
from .commands import CommandRegistry
from .ui.box import Box, STRETCH
from .ui.box_panel import (
	DEFAULT_WIDGET_MARGIN, ComboWidget, IconButtonWidget, SeparatorWidget, TextInputWidget, TreeListWidget, Widget)

BNP_EXTENSIONS = (".bnp", ".bnpe")
DEFAULT_FILTER = "*"
FILTER_PRESETS = ["*.shape", "*.skel", "*.anim", "*"]
# Leaf-file icons by extension -- a plain filename alone doesn't read at a
# glance as "this is a 3D mesh" vs "this is a skeleton" vs "this is an
# animation clip" the way folders/.bnp archives already have their own icon.
_LEAF_ICONS = {
	".shape": fa_icons.ICON_FA_CUBE,
	".skel": fa_icons.ICON_FA_PERSON,
	".anim": fa_icons.ICON_FA_FILM,
}
_DEFAULT_LEAF_ICON = fa_icons.ICON_FA_FILE
# Formats load_panda_texture() can actually decode (see shape_geometry.py) --
# a real thumbnail replaces the generic file icon for these in the Wexplorer
# (see _draw_leaf()'s show_thumbnail param).
_TEXTURE_EXTENSIONS = {".tga", ".dds", ".png", ".jpg", ".jpeg", ".bmp"}
_THUMBNAIL_SIZE = 16  # inline with the row's own text, not a separate big preview
# Downscaled to this before ever reaching the GPU -- a source texture can be
# up to 4096x4096 (a real one seen in testing took over a second to decode
# and 100+ms just to upload at full size, for a 16px inline icon); this many
# concurrent background decode threads at once, so expanding a folder with
# hundreds of files doesn't spawn hundreds of threads together.
_THUMBNAIL_DECODE_SIZE = 32
_MAX_CONCURRENT_THUMBNAIL_DECODES = 4
_MAX_VISIBLE_PATH_SUGGESTIONS = 8  # box scrolls instead of growing past this many rows
_FAVORITE_STAR_COLOR = (1.0, 0.8, 0.0, 1.0)
_NON_FAVORITE_STAR_COLOR = (0.5, 0.5, 0.5, 1.0)


@dataclass
class ExplorerItem:
	"""A selectable entry in the explorer tree: either a real filesystem
	path, or a virtual file living inside a `.bnp` archive (in which case
	`bnp_path` is the archive's path and `name` is the entry name inside
	it, not a real path on disk).
	"""

	path: Path
	name: str
	bnp_path: Optional[Path] = None

	@property
	def suffix(self) -> str:
		return Path(self.name).suffix

	def read_bytes(self) -> bytes:
		if self.bnp_path is not None:
			return BnpReader(self.bnp_path).read_file(self.name)
		return self.path.read_bytes()


class Explorer:
	"""Standard left-panel file browser for Ryzom Forgery tool apps.

	A filesystem tree that also expands `.bnp` archives to browse their
	contents, with a name search filter, an extension filter, multi
	selection (ctrl+click to add/remove), and a right-click context menu
	built from a CommandRegistry.
	"""

	def __init__(self, app, root: Path, commands: CommandRegistry,
	             default_filter: str = DEFAULT_FILTER, extension_presets=None):
		self.app = app
		self.root = Path(root)
		self.commands = commands

		self.search = ""
		self.extension_filter = default_filter
		self.extension_presets = list(extension_presets) if extension_presets else list(FILTER_PRESETS)

		self._favorites = app_settings.load().explorer_favorites

		self._path_input = str(self.root)  # edited text of the path bar, synced from self.root when it changes elsewhere
		self._path_input_root = self.root  # which self.root the above was last synced from
		self._path_suggestions: list[Path] = []  # this frame's folder-name autocomplete candidates
		self._path_suggestion_index = -1  # keyboard-highlighted suggestion, -1 = none
		self._focus_path_input = False  # consumed once, right before the next input_text("##path", ...) call
		self._path_input_active = False  # set by _PathInputWidget, read by _draw_path_suggestions_rows (same frame, drawn right after)

		self._current_bnp: Optional[Path] = None  # set while browsing a .bnp's flat entry list; None = browsing self.root
		self._show_hidden = False  # dotfiles/dotfolders, toggled via the list's right-click context menu

		self._selection: dict[str, ExplorerItem] = {}

		# Listing a directory or a .bnp's header table is real disk I/O;
		# draw() runs every ImGui frame, so without caching this happened
		# 60 times/sec for every visible entry (this crushed the framerate
		# on a real, large Ryzom data tree). Cleared by refresh().
		self._dir_cache: dict = {}
		self._bnp_cache: dict = {}
		# Filtering a .bnp's entries was being redone every frame for every
		# .bnp row in the current directory -- even collapsed ones, just to
		# decide whether to show the row at all -- which was the real cost
		# in a folder full of .bnp archives. Cached per (bnp, filter state),
		# cleared whenever search/extension_filter actually change.
		self._bnp_visible_cache: dict = {}
		# Same reasoning for the rows themselves: is_dir() is a syscall per
		# entry, the hidden/search/extension filters a loop over all of them,
		# and draw() ran both for every entry of a (possibly huge) folder at
		# every frame. _dir_rows: (path, kind) per entry; _dir_visible_rows:
		# those that pass the filters, per (dir, search, extension_filter,
		# show_hidden); _virtual_sorted: sorted bucket of a virtual category.
		# All cleared by refresh().
		self._dir_rows_cache: dict = {}
		self._dir_visible_rows_cache: dict = {}
		self._dir_visible_count_cache: dict = {}
		self._virtual_sorted_cache: dict = {}
		# Wexplorer texture thumbnails (see _get_thumbnail_ref()) -- own
		# state, separate from any shape-editing app's own texture state
		# (e.g. object_editor.py's _texture_cache, which is shape-load-
		# lifecycle-scoped), keyed by absolute file path. Never cleared: a
		# workspace's own tex/ folder isn't expected to grow into the
		# thousands the way a full Ryzom data tree might. Decoding a real
		# texture file (some Ryzom textures are 4096x4096) can take over a
		# second synchronously -- _decode_thumbnail_worker() does the actual
		# file read + decode + downscale off the main/render thread (own
		# background thread per texture, same reasoning as
		# search_paths_dialog.py's own _reload_worker()); _thumbnail_lock
		# guards the two dicts below since both threads touch them.
		self._thumbnail_lock = threading.Lock()
		self._thumbnail_pending: set = set()  # paths currently being decoded in the background
		self._thumbnail_ready: dict = {}  # path -> decoded (already downscaled) PNMImage, or None if decode failed -- consumed (popped) by _get_thumbnail_ref() on the main thread, which does the actual (cheap, small-image) GPU upload
		self._thumbnail_tex_refs: dict = {}  # path -> uploaded ImTextureRef, main-thread-only

		self.on_selection_changed = None  # optional callback(list[ExplorerItem])
		self.extra_header = None  # optional callback(), drawn first, above the Wexplorer (see draw())
		self.extra_toolbar = None  # optional callback(), draws extra icon buttons next to Refresh
		# [(label, Path), ...] -- each drawn as its own expandable tree section
		# above Favorites, always reachable regardless of where the Explorer is
		# currently browsing (e.g. object_editor.py's active-workspace
		# folders). Unlike the main flat/click-to-navigate view
		# (_draw_dir_contents()), sub-folders expand in place here.
		self.pinned_folders = []
		# Optional callable() -> {category_name: [Path, ...]} -- when set
		# (e.g. object_editor.py's active workspace, see the
		# forgery-workspace-projects chantier), drawn the same way as
		# pinned_folders above (persistent, expandable, above Favorites)
		# but flat per category rather than mirroring real subfolders: a
		# workspace's files are grouped by virtual category (shapes/
		# textures/3d files/masks/anims/skels/others -- see
		# virtual_categories.py) regardless of where they actually live on
		# disk. Deliberately decoupled from virtual_categories.py itself
		# (no import here) -- the host app owns the scan/caching/exclusion-
		# rules concerns, this just draws whatever dict it hands back, in
		# the order its keys already come in (virtual_categories.scan_workspace()
		# builds them in a stable, deliberate category order).
		self.virtual_categories_source = None

		# Persistent AutoHeightWidget instances (build_content_box()) --
		# unlike every other node in that tree (rebuilt fresh each frame,
		# same as sysinfo.py's own build_content_box()), these specifically
		# must survive across frames: an AutoHeightWidget's `v` is measured
		# THIS frame but only consumed by the layout computation of the
		# NEXT one (same one-frame lag Panel.resizable already accepts) --
		# a fresh instance every frame would reset `v` to 0 every time,
		# collapsing its reserved slot and overlapping whatever's drawn
		# below it. Kept as separate instances (not one Separator reused at
		# every position) purely for readability -- reusing the same object
		# at several tree positions in one frame would work too (Box.layout()
		# fully completes, side effects included, before it's touched
		# again), but reads as a stamp rather than a Box.
		# TreeListWidget (auto_height=True, no_scrollbar): reserved space
		# grows to fit the whole pinned-folders/virtual-categories tree
		# rather than scrolling -- matches the old draw()'s behavior (no
		# internal scroll, the rest of the panel just shifts down), and
		# confines every row's right edge to this widget's own allotted
		# width, unlike a bare flow-drawn tree (User 2026-09-20: found via
		# .test_tree_list_widget.py -- the free-flow version didn't respect
		# the panel's own right padding, a properly `begin_child`-confined
		# one does, same as _ExplorerListWidget already did).
		self._wexplorer_widget = TreeListWidget(
			self._draw_wexplorer_rows, "##wexplorer",
			extra_window_flags=imgui.WindowFlags_.no_scrollbar.value, auto_height=True, dock="top")
		# Suggestions dropdown below the path input -- capped at
		# _MAX_VISIBLE_PATH_SUGGESTIONS rows (max_height, recomputed each
		# frame in build_content_box() since it depends on the current
		# font/DPI scale), scrolling (extra_window_flags has NO
		# no_scrollbar, unlike Wexplorer above) past that instead of
		# growing forever. Only added to build_content_box()'s tree while
		# self._path_suggestions is non-empty.
		self._path_suggestions_widget = TreeListWidget(
			self._draw_path_suggestions_rows, "##path-suggestions",
			child_flags=imgui.ChildFlags_.borders.value, child_bg_color=(0.15, 0.15, 0.15, 1.0),
			auto_height=True, dock="top")
		self._header_separator = SeparatorWidget(dock="top")
		self._toolbar_separator = SeparatorWidget(dock="top")
		self._filter_separator = SeparatorWidget(dock="top")
		self._list_separator = SeparatorWidget(dock="top")

	def selected_items(self) -> list:
		return list(self._selection.values())

	def refresh(self):
		"""Clear the cached directory/.bnp listings so the next draw() re-reads them from disk."""
		self._dir_cache.clear()
		self._bnp_cache.clear()
		self._bnp_visible_cache.clear()
		self._dir_rows_cache.clear()
		self._dir_visible_rows_cache.clear()
		self._dir_visible_count_cache.clear()
		self._virtual_sorted_cache.clear()

	def _navigate_to(self, path: Path):
		self.root = path
		self._current_bnp = None
		self._selection.clear()

	def _enter_bnp(self, bnp_path: Path):
		self._current_bnp = bnp_path
		self._selection.clear()

	def _exit_bnp(self):
		self._current_bnp = None
		self._selection.clear()

	def _draw_path_input(self, w):
		"""Content of the path input row (_PathInputWidget, fixed-height,
		build_content_box()) -- explicit `imgui.set_next_item_width(w)`
		instead of the old `-1` (fill the enclosing window) fixes the same
		class of right-edge padding bug TreeListWidget fixes for Wexplorer
		(User 2026-09-20)."""
		# _path_input is the text being edited; resynced from self.root
		# whenever something else changed it (favorites, "..", autocomplete
		# pick) rather than every frame, so mid-edit keystrokes aren't clobbered.
		if self._path_input_root != self.root:
			self._path_input = str(self.root)
			self._path_input_root = self.root
			self._path_suggestion_index = -1

		if self._focus_path_input:
			imgui.set_keyboard_focus_here()
			self._focus_path_input = False

		imgui.set_next_item_width(w)
		flags = imgui.InputTextFlags_.enter_returns_true.value
		submitted, new_text = imgui.input_text("##path", self._path_input, flags)
		if new_text != self._path_input:
			self._path_suggestion_index = -1
		self._path_input = new_text

		self._path_input_active = imgui.is_item_active()
		if self._path_input_active:
			self._path_suggestions = self._compute_path_suggestions()

		if self._path_input_active and self._path_suggestions:
			if imgui.is_key_pressed(imgui.Key.down_arrow):
				self._path_suggestion_index = min(self._path_suggestion_index + 1, len(self._path_suggestions) - 1)
			elif imgui.is_key_pressed(imgui.Key.up_arrow):
				self._path_suggestion_index = max(self._path_suggestion_index - 1, -1)

		if submitted:
			if 0 <= self._path_suggestion_index < len(self._path_suggestions):
				self._select_suggestion(self._path_suggestions[self._path_suggestion_index])
			else:
				self._try_navigate_to(self._path_input)

		# If no suggestions are left this frame, _draw_path_suggestions_rows()
		# won't run at all (build_content_box() only adds that widget while
		# self._path_suggestions is non-empty) -- so it can't do its own
		# "clear if neither side is interacted" check in that case, but
		# there's nothing left to clear either.

	def _try_navigate_to(self, text: str):
		candidate = Path(text).expanduser()
		if candidate.is_dir():
			self._navigate_to(candidate)

	def _select_suggestion(self, candidate: Path):
		"""Picking a suggestion (click or Enter) navigates there, appends a
		trailing `/` (it's necessarily a directory) and refocuses the path
		bar with fresh suggestions for it already showing -- so typing a
		path can flow continuously, slash by slash, without touching the mouse."""
		self._navigate_to(candidate)
		self._path_input = f"{candidate}/"
		self._path_input_root = self.root  # matches self.root already -- keeps the trailing "/" from being wiped next frame
		self._path_suggestions = []
		self._path_suggestion_index = -1
		self._focus_path_input = True

	def _compute_path_suggestions(self) -> list:
		"""Folder-name autocomplete candidates: sibling directories whose
		name starts with whatever's typed after the last `/` -- or, if the
		text itself already ends with `/`, every child of that directory."""
		typed = self._path_input
		if not typed:
			return []

		if typed.endswith(("/", "\\")):
			parent = Path(typed)
			prefix = ""
		else:
			parent = Path(typed).parent
			prefix = Path(typed).name
		try:
			if not parent.is_dir():
				return []
			candidates = sorted(
				(p for p in parent.iterdir()
				 if p.is_dir() and p.name.lower().startswith(prefix.lower()) and not self._is_hidden(p.name)),
				key=lambda p: p.name.lower())
		except OSError:
			return []

		if prefix and len(candidates) == 1 and candidates[0].name.lower() == prefix.lower():
			return []
		return candidates

	def _draw_path_suggestions_rows(self, w):
		"""Content of self._path_suggestions_widget (TreeListWidget,
		build_content_box(), only added to the tree while
		self._path_suggestions is non-empty) -- a freestanding overlay
		window (a real ImGui popup) was tried first for this box, but
		clicking inside it never registered (moving focus off the path
		input mid-click seemingly broke selectable hit-testing for that
		same click), hence a confined child window in the normal layout
		flow instead. Does its own "keep showing while hovered/focused,
		even though the input itself lost focus on this same click" check
		here, since it's the only place with access to both `_path_input_
		active` (set moments earlier this same frame by _draw_path_input())
		and this box's own interaction state."""
		interacted = imgui.is_window_hovered() or imgui.is_window_focused()
		for i, candidate in enumerate(self._path_suggestions):
			clicked, _ = imgui.selectable(candidate.name, i == self._path_suggestion_index)
			if clicked:
				self._select_suggestion(candidate)
		if not self._path_input_active and not interacted:
			self._path_suggestions = []

	def _draw_wexplorer_rows(self, w):
		"""`draw_rows` callback for `self._wexplorer_widget` (TreeListWidget,
		build_content_box())."""
		self._draw_pinned_folders()
		self._draw_pinned_virtual_categories()

	def _draw_pinned_folders(self):
		for label, path in self.pinned_folders:
			if not path.is_dir():
				continue
			visible_count = self._visible_count(path)
			imgui.push_id(str(path))
			opened = imgui.tree_node_ex(
				"##pinned-root", imgui.TreeNodeFlags_.open_on_arrow.value,
				f"{fa_icons.ICON_FA_FOLDER_OPEN} {label} ({visible_count})")
			if opened:
				self._draw_tree_children(path)
				imgui.tree_pop()
			imgui.pop_id()

	def _virtual_sorted(self, category, paths):
		"""A virtual category's files sorted by name, cached while the
		bucket the host app hands back is the same list of paths."""
		cached = self._virtual_sorted_cache.get(category)
		if cached is None or cached[0] is not paths or cached[1] != len(paths):
			cached = (paths, len(paths), sorted(paths, key=lambda path: path.name.lower()))
			self._virtual_sorted_cache[category] = cached
		return cached[2]

	def _draw_pinned_virtual_categories(self):
		"""Same visual slot/pattern as _draw_pinned_folders() above (one
		expandable tree section each), but for virtual_categories_source()'s
		category -> files buckets instead of real subfolders -- each
		category is a flat list (no further nesting: the whole point is
		that a file's real location on disk no longer matters), reusing
		_draw_leaf() as-is so selecting/double-click-to-load/the
		right-click command menu all behave exactly like every other entry
		in the Wexplorer."""
		if self.virtual_categories_source is None:
			return
		buckets = self.virtual_categories_source()
		for category, paths in buckets.items():
			imgui.push_id(f"virtual-{category}")
			opened = imgui.tree_node_ex(
				"##virtual-category-root", imgui.TreeNodeFlags_.open_on_arrow.value,
				f"{fa_icons.ICON_FA_FOLDER_OPEN} {category} ({len(paths)})")
			if opened:
				ordered = self._virtual_sorted(category, paths)
				clipper = imgui.ListClipper()
				clipper.begin(len(ordered))
				while clipper.step():
					for i in range(clipper.display_start, clipper.display_end):
						entry = ordered[i]
						self._draw_leaf(ExplorerItem(path=entry, name=entry.name), show_thumbnail=True)
				imgui.tree_pop()
			imgui.pop_id()

	def _draw_tree_children(self, dir_path: Path):
		"""Recursive, expand-in-place listing of `dir_path`'s own entries --
		unlike _draw_dir_contents() (the main view: flat, click-to-navigate,
		affected by the shared search/extension_filter), the Wexplorer is a
		persistent browse-everything pane: every file shows regardless of
		extension/search (not filtered by the main arborescence's own search
		box), each with its own icon (_draw_leaf()'s _LEAF_ICONS, extended
		with a real thumbnail for texture files -- see
		_draw_leaf()'s show_thumbnail param / _get_thumbnail_ref()).
		Otherwise reuses _draw_leaf() as-is, so selecting/double-click-to-
		load/the right-click command menu all behave exactly like the main
		view."""
		rows = [(entry, kind) for entry, kind in self._dir_rows(dir_path) if not self._is_hidden(entry.name)]
		index = 0
		while index < len(rows):
			entry, kind = rows[index]
			if kind == "dir":
				visible_count = self._visible_count(entry)
				opened = imgui.tree_node_ex(
					str(entry), imgui.TreeNodeFlags_.open_on_arrow.value,
					f"{fa_icons.ICON_FA_FOLDER} {entry.name} ({visible_count})")
				if opened:
					self._draw_tree_children(entry)
					imgui.tree_pop()
				index += 1
			elif kind == "bnp":
				opened = imgui.tree_node_ex(
					str(entry), imgui.TreeNodeFlags_.open_on_arrow.value, f"{fa_icons.ICON_FA_BOX_ARCHIVE} {entry.name}")
				if opened:
					bnp_entries = self._bnp_entries(entry)
					clipper = imgui.ListClipper()
					clipper.begin(len(bnp_entries))
					while clipper.step():
						for i in range(clipper.display_start, clipper.display_end):
							self._draw_leaf(
								ExplorerItem(path=entry, name=bnp_entries[i].name, bnp_path=entry), show_thumbnail=True)
					imgui.tree_pop()
				index += 1
			else:
				# A run of plain files: only the rows on screen are drawn
				# (a folder can hold tens of thousands).
				end = index
				while end < len(rows) and rows[end][1] == "file":
					end += 1
				clipper = imgui.ListClipper()
				clipper.begin(end - index)
				while clipper.step():
					for i in range(index + clipper.display_start, index + clipper.display_end):
						file_path = rows[i][0]
						self._draw_leaf(ExplorerItem(path=file_path, name=file_path.name), show_thumbnail=True)
				index = end

	def _draw_favorites_popup(self):
		"""Dropdown content of the Favorites combo (build_content_box()) --
		popup content isn't managed by Box (ImGui already positions its own
		floating overlay window for it), so this stays plain, direct ImGui."""
		if not self._favorites:
			imgui.text_disabled("(none yet -- click the star to add the current folder)")
		for favorite in list(self._favorites):
			imgui.push_id(favorite)
			clicked, _ = imgui.selectable(Path(favorite).name or favorite, False)
			if imgui.is_item_hovered():
				imgui.set_tooltip(favorite)
			if clicked:
				self._navigate_to(Path(favorite))
				imgui.close_current_popup()
			imgui.pop_id()

	def _toggle_favorite(self, path: str):
		if path in self._favorites:
			self._favorites.remove(path)
		else:
			self._favorites.append(path)
		# Re-loads fresh and overwrites only our own section -- other
		# components (export, search paths, data_root) persist independently
		# and may have changed their own section since our own __init__.
		fresh = app_settings.load()
		fresh.explorer_favorites = self._favorites
		app_settings.save(fresh)

	def _on_search_changed(self, new_value: str):
		if new_value != self.search:
			self._bnp_visible_cache.clear()
		self.search = new_value

	def _draw_filter_popup(self):
		"""Dropdown content of the filter combo (build_content_box()): a
		text box for a custom glob plus the preset list -- popup content
		isn't managed by Box, stays plain, direct ImGui."""
		_, typed = imgui.input_text("##custom-filter", self.extension_filter)
		if typed != self.extension_filter:
			self._bnp_visible_cache.clear()
			self.extension_filter = typed
		imgui.separator()
		for preset in self.extension_presets:
			clicked, _ = imgui.selectable(preset, preset == self.extension_filter)
			if clicked:
				if preset != self.extension_filter:
					self._bnp_visible_cache.clear()
				self.extension_filter = preset
				imgui.close_current_popup()

	def build_content_box(self):
		"""Rebuilt fresh every frame (box_ui_migration__explorer_panel.md),
		same principle as sysinfo.py's own build_content_box() -- every
		visible row of the Explorer panel is a real Box/Widget child, never
		a single opaque callback wrapping this class's own drawing logic
		(docs/ui.md's Historique/pièges). Returns a Box (never draws
		anything itself -- that happens when the caller lays this tree out).
		Top-to-bottom order matches the old draw(): host app's own header
		(e.g. object_editor.py's active-workspace row), the Wexplorer
		(pinned folders, always fully reachable), the Refresh/Import
		toolbar, then everything that filters/navigates the main flat
		arborescence below (search+filter, path bar, Favorites), then the
		list itself filling whatever's left."""
		root = Box(h=STRETCH, v=STRETCH)
		# A row (or a dock="left"/"right" icon button's own h) holding
		# exactly one default-margin Widget must reserve
		# frame_height + 2*DEFAULT_WIDGET_MARGIN, not frame_height alone --
		# see Widget's own docstring (ui/box_panel.py) for why (User
		# 2026-09-20: "4 pixel en top, mais 7 en bottom" / "y a plus de
		# margin la", found via .test_widget_margin.py).
		row_height = imgui.get_frame_height() + 2 * DEFAULT_WIDGET_MARGIN

		if self.extra_header is not None:
			for row in self.extra_header():
				root.add(row)
			root.add(self._header_separator)

		root.add(self._wexplorer_widget)
		root.add(self._toolbar_separator)

		# Both icon buttons dock="right" (User 2026-09-20: "les 2 buttons a
		# droite avec un espace de 5px entre les 2") -- added in this order
		# since a dock="right" child lands flush against the CURRENT right
		# edge, then shrinks it for the next one: extra_toolbar first (ends
		# up rightmost), then a 5px spacer, then Refresh (ends up to its
		# left) -- reads left-to-right as [Refresh][gap][Import], same
		# relative order as before, just anchored to the row's right edge.
		toolbar_row = root.add(Box(dock="top", v=row_height))
		toolbar_row.add(_ExtraToolbarWidget(self, dock="right", h=row_height))
		toolbar_row.add(Box(dock="right", h=5.0))
		toolbar_row.add(IconButtonWidget(
			fa_icons.ICON_FA_ARROWS_ROTATE, "Refresh", on_click=self.refresh,
			dock="right", h=row_height))
		root.add(self._filter_separator)

		# Search input and filter combo both h=STRETCH -- Box's own equal-
		# share-among-stretch-siblings rule splits the row 50/50 (User
		# 2026-09-20: "Search <combo> étirés"), instead of each pinned to a
		# fixed 150px that left the rest of a widened panel empty.
		filter_row = root.add(Box(dock="top", v=row_height))
		filter_row.add(TextInputWidget(
			hint="Search...", value=self.search, on_change=self._on_search_changed,
			dock="left", h=STRETCH))
		filter_row.add(ComboWidget(
			"##filter", self.extension_filter, self._draw_filter_popup,
			dock="left", h=STRETCH))

		root.add(_PathInputWidget(self, dock="top", v=row_height))
		if self._path_suggestions:
			style = imgui.get_style()
			# A little extra beyond the exact line-height sum -- without it,
			# the child's own content region came out a couple pixels short
			# of what it actually needed, permanently showing a scrollbar
			# even when all rows already fit.
			self._path_suggestions_widget.max_height = (
				imgui.get_text_line_height_with_spacing() * _MAX_VISIBLE_PATH_SUGGESTIONS + style.window_padding.y * 2 + 4)
			root.add(self._path_suggestions_widget)

		favorites_row = root.add(Box(dock="top", v=row_height))
		is_favorite = str(self.root) in self._favorites
		star_tooltip = "Remove current folder from favorites" if is_favorite else "Add current folder to favorites"
		star_color = _FAVORITE_STAR_COLOR if is_favorite else _NON_FAVORITE_STAR_COLOR
		favorites_row.add(IconButtonWidget(
			fa_icons.ICON_FA_STAR, star_tooltip, color=star_color,
			on_click=lambda: self._toggle_favorite(str(self.root)),
			dock="left", h=row_height))
		favorites_row.add(ComboWidget(
			"##favorites", "Favorites", self._draw_favorites_popup,
			dock="left", h=STRETCH))
		root.add(self._list_separator)

		root.add(_ExplorerListWidget(self, dock="top", h=STRETCH, v=STRETCH))
		return root

	def _draw_list_context_menu(self):
		"""Right-click on empty space in the list (not on an item, so it
		doesn't fight with _draw_leaf's own per-item context menu)."""
		flags = imgui.PopupFlags_.mouse_button_right.value | imgui.PopupFlags_.no_open_over_items.value
		if imgui.begin_popup_context_window("explorer-list-context", flags):
			_, self._show_hidden = imgui.menu_item("Show hidden files/folders", "", self._show_hidden, True)
			imgui.end_popup()

	def _is_hidden(self, name: str) -> bool:
		return not self._show_hidden and name.startswith(".")

	def _matches_filters(self, name: str) -> bool:
		if self.search and self.search.lower() not in name.lower():
			return False
		if self.extension_filter and not fnmatch.fnmatchcase(name.lower(), self.extension_filter.lower()):
			return False
		return True

	def _list_dir(self, dir_path: Path) -> list:
		"""dir_path's own entries, sorted (folders/.bnp first, alphabetical) --
		cached (see __init__'s _dir_cache comment: draw() runs every ImGui
		frame, real disk I/O isn't free at that rate), cleared by refresh()."""
		key = str(dir_path)
		entries = self._dir_cache.get(key)
		if entries is None:
			try:
				entries = sorted(dir_path.iterdir(), key=lambda p: (p.is_file(), p.name.lower()))
			except OSError:
				entries = []
			self._dir_cache[key] = entries
		return entries

	def _dir_rows(self, dir_path: Path) -> list:
		"""(path, kind) for every entry of `dir_path`, kind being "dir",
		"bnp" or "file" -- cached, so the is_dir() syscall happens once."""
		key = str(dir_path)
		rows = self._dir_rows_cache.get(key)
		if rows is None:
			rows = []
			for entry in self._list_dir(dir_path):
				if entry.is_dir():
					kind = "dir"
				elif entry.suffix.lower() in BNP_EXTENSIONS:
					kind = "bnp"
				else:
					kind = "file"
				rows.append((entry, kind))
			self._dir_rows_cache[key] = rows
		return rows

	def _visible_count(self, dir_path: Path) -> int:
		"""Entries of `dir_path` that are not hidden -- cached per show_hidden."""
		key = (str(dir_path), self._show_hidden)
		count = self._dir_visible_count_cache.get(key)
		if count is None:
			count = sum(1 for entry in self._list_dir(dir_path) if not self._is_hidden(entry.name))
			self._dir_visible_count_cache[key] = count
		return count

	def _visible_rows(self, dir_path: Path) -> list:
		"""The rows of `dir_path` the main view shows (hidden files, search
		and extension filter applied) -- cached per filter state."""
		key = (str(dir_path), self.search, self.extension_filter, self._show_hidden)
		rows = self._dir_visible_rows_cache.get(key)
		if rows is None:
			rows = []
			for entry, kind in self._dir_rows(dir_path):
				if self._is_hidden(entry.name):
					continue
				if kind == "bnp":
					if not self._matches_filters(entry.name) and not self._bnp_has_visible_entries(entry):
						continue
				elif kind == "file" and not self._matches_filters(entry.name):
					continue
				rows.append((entry, kind))
			self._dir_visible_rows_cache[key] = rows
		return rows

	def _draw_dir_contents(self, dir_path: Path):
		"""Flat, single-click listing of `dir_path`'s own entries only --
		clicking a sub-folder or `.bnp` navigates into it (no tree/expand).
		Only the rows on screen are drawn (ListClipper)."""
		if dir_path.parent != dir_path:
			clicked, _ = imgui.selectable("..", False)
			if clicked:
				self._navigate_to(dir_path.parent)

		rows = self._visible_rows(dir_path)
		clipper = imgui.ListClipper()
		clipper.begin(len(rows))
		while clipper.step():
			for i in range(clipper.display_start, clipper.display_end):
				entry, kind = rows[i]
				if kind == "dir":
					clicked, _ = imgui.selectable(f"{fa_icons.ICON_FA_FOLDER} {entry.name}", False)
					if clicked:
						self._navigate_to(entry)
				elif kind == "bnp":
					clicked, _ = imgui.selectable(f"{fa_icons.ICON_FA_BOX_ARCHIVE} {entry.name}", False)
					if clicked:
						self._enter_bnp(entry)
				else:
					self._draw_leaf(ExplorerItem(path=entry, name=entry.name))

	def _bnp_entries(self, bnp_path: Path) -> list:
		"""Every entry in `bnp_path`, unfiltered -- cached (a .bnp's own
		header table is real disk I/O, see __init__'s _bnp_cache comment)."""
		key = str(bnp_path)
		entries = self._bnp_cache.get(key)
		if entries is None:
			try:
				entries = BnpReader(bnp_path).list()
			except BnpError:
				entries = []
			self._bnp_cache[key] = entries
		return entries

	def _bnp_has_visible_entries(self, bnp_path: Path) -> bool:
		return bool(self._bnp_visible_entries(bnp_path))

	def _bnp_visible_entries(self, bnp_path: Path) -> list:
		key = str(bnp_path)
		visible_entries = self._bnp_visible_cache.get(key)
		if visible_entries is None:
			visible_entries = [e for e in self._bnp_entries(bnp_path) if self._matches_filters(e.name)]
			self._bnp_visible_cache[key] = visible_entries
		return visible_entries

	def _draw_bnp_contents(self, bnp_path: Path):
		clicked, _ = imgui.selectable("..", False)
		if clicked:
			self._exit_bnp()

		visible_entries = self._bnp_visible_entries(bnp_path)

		# A .bnp's contents are always a flat list (no sub-folders in the
		# format), so it's a good fit for ImGuiListClipper: a .bnp with
		# thousands of entries was redrawing every single row every frame,
		# which is what tanked the framerate.
		clipper = imgui.ListClipper()
		clipper.begin(len(visible_entries))
		while clipper.step():
			for i in range(clipper.display_start, clipper.display_end):
				entry = visible_entries[i]
				self._draw_leaf(ExplorerItem(path=bnp_path, name=entry.name, bnp_path=bnp_path))

	def _get_thumbnail_ref(self, path: Path):
		"""Resolves+decodes+caches an ImTextureRef thumbnail for the image
		file at `path`. Decoding is kicked off on a background thread the
		first time a path is requested (see _decode_thumbnail_worker()) --
		some real Ryzom textures are 4096x4096, over a second to decode
		synchronously, which stalled the whole frame the first time a folder
		full of them was expanded. Returns None (falls back to the generic
		file icon) while the decode is still pending or failed; once ready,
		the main thread does the actual GPU upload here (cheap: the
		decoded image is already downscaled, see _THUMBNAIL_DECODE_SIZE)."""
		key = str(path)
		tex_ref = self._thumbnail_tex_refs.get(key)
		if tex_ref is not None:
			return tex_ref

		with self._thumbnail_lock:
			if key in self._thumbnail_ready:
				pnm_image = self._thumbnail_ready.pop(key)
			elif key in self._thumbnail_pending:
				return None
			elif len(self._thumbnail_pending) >= _MAX_CONCURRENT_THUMBNAIL_DECODES:
				return None  # retried next frame once a decode slot frees up
			else:
				self._thumbnail_pending.add(key)
				threading.Thread(target=self._decode_thumbnail_worker, args=(key,), daemon=True).start()
				return None

		if pnm_image is None:
			return None
		texture = PandaTexture()
		texture.load(pnm_image)
		# loadTexture() flips the given Texture in-place (see
		# object_editor.py's _get_preview_texture_ref() for the same note) --
		# harmless here since this Texture is never used for anything besides
		# this one imgui thumbnail (own dedicated cache, not shared with any
		# live 3D material).
		tex_ref = self.app.imgui.loadTexture(texture)
		self._thumbnail_tex_refs[key] = tex_ref
		return tex_ref

	def _decode_thumbnail_worker(self, key: str):
		"""Runs off the main/render thread (own thread per texture, see
		_get_thumbnail_ref()): resolves+decodes the image at `key` via
		shape_geometry.load_panda_texture() (an absolute path short-circuits
		its usual by-name search-dir resolution, see resolve_texture_ref()),
		then downscales it to _THUMBNAIL_DECODE_SIZE (a 16px inline icon
		never needs the source's full resolution) before handing it back --
		the GPU upload itself still has to happen on the main thread (Panda3D
		graphics calls aren't thread-safe), but is fast once the image is
		this small. Imported locally, not at module level: shape_geometry.py
		-> search_paths.py -> explorer.py (for BNP_EXTENSIONS) is already a
		cycle, which a top-level import here would turn into an unimportable
		one (explorer.py wouldn't have defined BNP_EXTENSIONS yet by the
		time search_paths.py needs it)."""
		from .shape_geometry import load_panda_texture

		panda_texture = load_panda_texture(key)
		pnm_image = None
		if panda_texture is not None:
			pnm_image = PNMImage()
			panda_texture.store(pnm_image)
			if pnm_image.get_x_size() > _THUMBNAIL_DECODE_SIZE or pnm_image.get_y_size() > _THUMBNAIL_DECODE_SIZE:
				downscaled = PNMImage(_THUMBNAIL_DECODE_SIZE, _THUMBNAIL_DECODE_SIZE, pnm_image.get_num_channels())
				downscaled.quick_filter_from(pnm_image)
				pnm_image = downscaled

		with self._thumbnail_lock:
			self._thumbnail_pending.discard(key)
			self._thumbnail_ready[key] = pnm_image

	def _draw_leaf(self, item: ExplorerItem, show_thumbnail: bool = False):
		key = self._item_key(item)
		flags = imgui.TreeNodeFlags_.leaf.value | imgui.TreeNodeFlags_.no_tree_push_on_open.value
		if key in self._selection:
			flags |= imgui.TreeNodeFlags_.selected.value

		# Thumbnails aren't available for a file living inside a .bnp (no
		# standalone path on disk to decode -- item.path is the archive's own
		# path, not the entry's).
		thumbnail_ref = None
		if show_thumbnail and item.bnp_path is None and item.suffix.lower() in _TEXTURE_EXTENSIONS:
			thumbnail_ref = self._get_thumbnail_ref(item.path)

		if thumbnail_ref is not None:
			imgui.image(thumbnail_ref, (_THUMBNAIL_SIZE, _THUMBNAIL_SIZE))
			imgui.same_line()
			imgui.tree_node_ex(key, flags, item.name)
		else:
			icon = _LEAF_ICONS.get(item.suffix.lower(), _DEFAULT_LEAF_ICON)
			imgui.tree_node_ex(key, flags, f"{icon} {item.name}")

		if imgui.is_item_hovered():
			tooltip = str(item.path) if item.bnp_path is None else f"{item.path} ! {item.name}"
			imgui.set_tooltip(tooltip)

		if imgui.is_item_clicked():
			additive = self.app.mouseWatcherNode.isButtonDown(KeyboardButton.control())
			self._select(item, key, additive)
			# Runs the extension's click action (first command registered for
			# it, see CommandRegistry.click_command_for_selection()) -- not
			# necessarily listed in the context menu.
			command = self.commands.click_command_for_selection([item])
			if command is not None:
				command.callback([item])

		if imgui.begin_popup_context_item(f"ctx-{key}"):
			if key not in self._selection:
				self._select(item, key, additive=False)
			self._draw_context_menu_items()
			imgui.end_popup()

	def _select(self, item: ExplorerItem, key: str, additive: bool):
		if not additive:
			self._selection.clear()

		if key in self._selection:
			del self._selection[key]
		else:
			self._selection[key] = item

		if self.on_selection_changed:
			self.on_selection_changed(self.selected_items())

	def _item_key(self, item: ExplorerItem) -> str:
		if item.bnp_path is not None:
			return f"{item.bnp_path}!{item.name}"
		return str(item.path)

	def _draw_context_menu_items(self):
		items = self.selected_items()
		for command in self.commands.commands_for_selection(items):
			clicked, _ = imgui.menu_item(command.label, "", False, True)
			if clicked:
				command.callback(items)


class _ExtraToolbarWidget(Widget):
	"""Wraps Explorer.extra_toolbar -- content owned by another, not yet
	migrated module (e.g. object_editor.py's import button); draws at its
	natural size within its allotted rect (a single icon button, same
	dimensions as Refresh's own IconButtonWidget).

	KNOWN RESIDUAL (User 2026-09-21, confirmed via debug rects -- Box's own
	layout is correct here, this widget's own external_rect already ends
	exactly where the other right-docked icon buttons do): the callback
	(`object_editor_mixins/mesh_import.py`'s `_draw_import_toolbar_button`)
	draws through ITS OWN local `_icon_button` copy, which calls
	`imgui.button(icon)` with no explicit size -- unlike `IconButtonWidget`
	(`ui/box_panel.py`), which always passes `(w, h)` to force-fit its
	allotted rect. That natural-size button can render wider than this
	widget's own allotted rect, overflowing past the panel's right padding
	toward its true edge. This is one of the 7 other `_icon_button` copies
	`docs/ui.md` already notes as a separate follow-up chantier (migrating
	them all to `IconButtonWidget`) -- left as-is here, not fixed in
	box_ui_migration__explorer_panel.md's own scope."""

	def __init__(self, explorer: Explorer, **kwargs):
		super().__init__(**kwargs)
		self._explorer = explorer

	def draw_content(self, w, h):
		if self._explorer.extra_toolbar is not None:
			self._explorer.extra_toolbar()


class _PathInputWidget(Widget):
	"""The path input row -- fixed height (a single line, like any other
	simple row), no confinement needed: _draw_path_input() already passes
	an explicit width to imgui.set_next_item_width() rather than -1."""

	def __init__(self, explorer: Explorer, **kwargs):
		super().__init__(**kwargs)
		self._explorer = explorer

	def draw_content(self, w, h):
		self._explorer._draw_path_input(w)


class _ExplorerListWidget(Widget):
	"""The main scrollable listing (directory or open .bnp contents) plus
	its right-click context menu -- fills whatever's left after every fixed-
	height row above it (h=STRETCH, v=STRETCH in build_content_box())."""

	def __init__(self, explorer: Explorer, **kwargs):
		super().__init__(**kwargs)
		self._explorer = explorer

	def draw_content(self, w, h):
		child_flags = imgui.WindowFlags_.horizontal_scrollbar.value
		with imgui_ctx.begin_child("explorer-list", size=(w, h), window_flags=child_flags):
			if self._explorer._current_bnp is not None:
				self._explorer._draw_bnp_contents(self._explorer._current_bnp)
			else:
				self._explorer._draw_dir_contents(self._explorer.root)
			self._explorer._draw_list_context_menu()
