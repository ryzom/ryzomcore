"""ObjectEditorApp mixin: Settings tab drawers and their file-dialog polling
-- external image/text editor pickers, workspace sync folder, exclusion
rules, UI font/DPI, plus the panel's bottom bar (scene panel, Quit). Live
data / repository paths / Ryzom tools folder settings live in
ryzom_paths_section.py instead (a standalone, cross-app component, not a
method here -- see its own module docstring). Split out of object_editor.py, see the "Split
object_editor.py into theme files" chantier in
project-todos/ryzom-core/forgery-object-editor.md for the split's rationale
and ordering.

Imports _icon_button/_colored_button/button-color constants from
ui.widgets, NOT from object_editor.py itself -- see
ui/widgets.py's module docstring for why a mixin must never import back from
object_editor.py (circular-import trap specific to how this app is
launched).
"""

from pathlib import Path

from imgui_bundle import icons_fontawesome_6 as fa_icons, imgui, portable_file_dialogs as pfd

from ryzom_forgery.app import _AVAILABLE_FONTS, _dpi_scale
from ryzom_forgery import settings as app_settings
from ryzom_forgery.apps.object_editor_mixins.creature_bind import _panda_mat4_to_nel_matrix
from ryzom_forgery.shape_export import EXPORT_FORMATS
from ryzom_forgery.workspace_setup_dialog import _truncate_path_to_width
from ryzom_forgery.ui.widgets import (
	_colored_button, _icon_button, _QUICK_EXPORT_BUTTON_COLOR, _QUIT_BUTTON_COLOR, _SAVE_BUTTON_COLOR,
	_SYNC_NOW_COLOR, _EXPORT_AS_BUTTON_COLOR, _WRITABLE_SHAPE_TYPES,
)


class SettingsDialogsMixin:
	def _poll_skeleton_file_dialog(self):
		if self._skeleton_file_dialog is None or not self._skeleton_file_dialog.ready(0):
			return
		result = self._skeleton_file_dialog.result()
		self._skeleton_file_dialog = None
		if result:
			path = Path(result[0])
			self._load_skeleton_bytes(path.read_bytes(), path.name)

	def _poll_animation_file_dialog(self):
		if self._animation_file_dialog is None or not self._animation_file_dialog.ready(0):
			return
		result = self._animation_file_dialog.result()
		self._animation_file_dialog = None
		if result:
			path = Path(result[0])
			self._apply_bone_preview_animation_bytes(path.read_bytes(), path.name)

	def _poll_image_editor_dialog(self):
		if self._image_editor_dialog is None or not self._image_editor_dialog.ready(0):
			return
		result = self._image_editor_dialog.result()
		self._image_editor_dialog = None
		if result:
			fresh = app_settings.load()
			fresh.image_editor_path = result[0]
			app_settings.save(fresh)

	def _poll_text_editor_dialog(self):
		if self._text_editor_dialog is None or not self._text_editor_dialog.ready(0):
			return
		result = self._text_editor_dialog.result()
		self._text_editor_dialog = None
		if result:
			fresh = app_settings.load()
			fresh.text_editor_path = result[0]
			app_settings.save(fresh)

	def _draw_image_editor_settings(self):
		"""Settings tab -- lets the user pick an external image editor
		executable, used by the Textures tab's "Edit" button (see
		_draw_texture_edit_button()) once a texture already lives in the
		active workspace."""
		settings = app_settings.load()
		label = "Image editor: "
		path_text = settings.image_editor_path or "(not set)"

		style = imgui.get_style()
		button_width = imgui.calc_text_size(fa_icons.ICON_FA_FOLDER_OPEN).x + style.frame_padding.x * 2
		available = (imgui.get_content_region_avail().x - imgui.calc_text_size(label).x
		             - button_width - style.item_spacing.x)

		flashing = self._begin_attention_flash("image_editor_path")
		imgui.text(label)
		imgui.same_line()
		imgui.text(_truncate_path_to_width(path_text, max(available, 20)))
		if settings.image_editor_path and imgui.is_item_hovered():
			imgui.set_tooltip(settings.image_editor_path)
		imgui.same_line()
		if _icon_button(f"{fa_icons.ICON_FA_FOLDER_OPEN}##image-editor", "Choose an image editor executable..."):
			self._image_editor_dialog = pfd.open_file("Choose image editor executable")
		self._end_attention_flash(flashing)

	def _draw_text_editor_settings(self):
		"""Settings tab -- lets the user pick an external text editor
		executable, used by the Panoply section's "Edit" button (see
		_draw_global_panoply_section()) once a workspace panoply.cfg already
		exists. Same pattern as _draw_image_editor_settings() above."""
		settings = app_settings.load()
		label = "Text editor: "
		path_text = settings.text_editor_path or "(not set)"

		style = imgui.get_style()
		button_width = imgui.calc_text_size(fa_icons.ICON_FA_FOLDER_OPEN).x + style.frame_padding.x * 2
		available = (imgui.get_content_region_avail().x - imgui.calc_text_size(label).x
		             - button_width - style.item_spacing.x)

		flashing = self._begin_attention_flash("text_editor_path")
		imgui.text(label)
		imgui.same_line()
		imgui.text(_truncate_path_to_width(path_text, max(available, 20)))
		if settings.text_editor_path and imgui.is_item_hovered():
			imgui.set_tooltip(settings.text_editor_path)
		imgui.same_line()
		if _icon_button(f"{fa_icons.ICON_FA_FOLDER_OPEN}##text-editor", "Choose a text editor executable..."):
			self._text_editor_dialog = pfd.open_file("Choose text editor executable")
		self._end_attention_flash(flashing)

	def _poll_workspace_sync_folder_dialog(self):
		if self._workspace_sync_folder_dialog is None or not self._workspace_sync_folder_dialog.ready(0):
			return
		result = self._workspace_sync_folder_dialog.result()
		self._workspace_sync_folder_dialog = None
		workspace_name = self.workspace_setup_dialog.active_workspace_name
		if not result or workspace_name is None:
			return
		fresh = app_settings.load()
		fresh.workspace_sync_folders[workspace_name] = result
		fresh.last_workspace_sync_folder = result
		app_settings.save(fresh)
		self.workspace_sync.set_sync_folder(result)

	def _draw_workspace_sync_settings(self):
		"""Settings tab -- lets the user pick an external folder the active
		workspace's .shape/.anim/.skel/.dds files get auto-mirrored into,
		flat (see workspace_sync.py). Per-workspace: switching the active
		workspace shows/edits that workspace's own folder, not a single
		global one (see _on_active_workspace_changed())."""
		workspace_name = self.workspace_setup_dialog.active_workspace_name
		label = "Sync folder: "
		path_text = "(no active workspace)" if workspace_name is None else (
			app_settings.load().workspace_sync_folders.get(workspace_name) or "(not set)")

		style = imgui.get_style()
		button_width = imgui.calc_text_size(fa_icons.ICON_FA_FOLDER_OPEN).x + style.frame_padding.x * 2
		available = (imgui.get_content_region_avail().x - imgui.calc_text_size(label).x
		             - button_width - style.item_spacing.x)

		imgui.text(label)
		imgui.same_line()
		imgui.begin_disabled(workspace_name is None)
		imgui.text(_truncate_path_to_width(path_text, max(available, 20)))
		if workspace_name is not None and imgui.is_item_hovered():
			imgui.set_tooltip(path_text)
		imgui.same_line()
		if _icon_button(f"{fa_icons.ICON_FA_FOLDER_OPEN}##sync-folder", "Choose a folder to mirror this workspace's .shape/.anim/.skel/.dds files into..."):
			current = app_settings.load().workspace_sync_folders.get(workspace_name) if workspace_name else None
			self._workspace_sync_folder_dialog = pfd.select_folder("Choose sync folder", current or "")
		imgui.end_disabled()

		# Only relevant once a sync folder is actually configured -- catches
		# up anything that predates the live watch (see
		# WorkspaceSyncWatcher.refresh_fully_synced()).
		sync_folder_set = workspace_name is not None and app_settings.load().workspace_sync_folders.get(workspace_name)
		if sync_folder_set and not self.workspace_sync.is_fully_synced():
			imgui.begin_disabled(self.workspace_sync.is_syncing())
			if _colored_button("Sync now", _SYNC_NOW_COLOR):
				self.workspace_sync.sync_now()
			imgui.end_disabled()
			if self.workspace_sync.is_syncing():
				imgui.same_line()
				imgui.text_disabled("Syncing...")

	def _draw_exclusion_rules_settings(self):
		"""Settings tab, "Paths" section -- edits Settings.exclusion_rules
		(see settings.py's ExclusionRule, and workspaces.py's virtual
		category scan / search-path indexing, both of which consume it):
		a folder-kind rule hides everything under it everywhere (Wexplorer
		display and search/indexing alike); a file-kind rule only hides
		from search -- matching files still show, bucketed into "others"
		(see ExclusionRule's own docstring). Same immediate-save-on-change,
		no separate Save button, convention as every other Settings field
		in this tab. Ships with two folder defaults (exports/, build/, see
		settings.py's _default_exclusion_rules()) but nothing here treats
		those specially -- removable/editable like any other entry."""
		imgui.text("Excluded:")
		if imgui.is_item_hovered():
			imgui.set_tooltip(
				"Excluded from every workspace -- folders are hidden everywhere, "
				"file patterns only from search (still shown, under \"others\")")
		settings = app_settings.load()
		remove_index = None
		for index, rule in enumerate(settings.exclusion_rules):
			imgui.push_id(f"exclusion-rule-{index}")
			is_folder = rule.kind == app_settings.EXCLUSION_KIND_FOLDER
			icon = fa_icons.ICON_FA_FOLDER if is_folder else fa_icons.ICON_FA_FILE
			tooltip = "Folder (click to switch to file pattern)" if is_folder \
				else "File pattern (click to switch to folder)"
			if _icon_button(icon, tooltip, active=is_folder):
				rule.kind = app_settings.EXCLUSION_KIND_FILE if is_folder else app_settings.EXCLUSION_KIND_FOLDER
				app_settings.save(settings)
			imgui.same_line()
			imgui.set_next_item_width(220)
			changed, new_pattern = imgui.input_text("##exclusion-rule-pattern", rule.pattern)
			if changed:
				rule.pattern = new_pattern
				app_settings.save(settings)
			imgui.same_line()
			if _icon_button(fa_icons.ICON_FA_TRASH, "Remove this exclusion rule"):
				remove_index = index
			imgui.pop_id()
		if remove_index is not None:
			del settings.exclusion_rules[remove_index]
			app_settings.save(settings)

		if _icon_button(f"{fa_icons.ICON_FA_PLUS}##add-exclusion-rule", "Add exclusion rule"):
			settings.exclusion_rules.append(app_settings.ExclusionRule(pattern="", kind=app_settings.EXCLUSION_KIND_FOLDER))
			app_settings.save(settings)

	def _draw_ui_font_settings(self):
		"""Settings tab -- lets the user pick the UI text font/size (see
		ForgeryApp._load_ui_font(), Settings.ui_font_name/ui_font_size).
		Takes effect on the next launch only -- no live font-atlas rebuild."""
		settings = app_settings.load()
		font_names = list(_AVAILABLE_FONTS)
		current_index = font_names.index(settings.ui_font_name) if settings.ui_font_name in font_names else 0

		imgui.text("Font: ")
		imgui.same_line()
		imgui.set_next_item_width(200)
		changed, new_index = imgui.combo("##ui-font-name", current_index, font_names)
		if changed:
			settings.ui_font_name = font_names[new_index]
			app_settings.save(settings)

		imgui.text("Size: ")
		imgui.same_line()
		imgui.set_next_item_width(100)
		changed, new_size = imgui.drag_float("##ui-font-size", settings.ui_font_size, v_speed=0.5, v_min=8.0, v_max=32.0)
		if changed:
			settings.ui_font_size = new_size
			app_settings.save(settings)

		imgui.text("DPI scale: ")
		imgui.same_line()
		imgui.set_next_item_width(100)
		changed, new_dpi_scale = imgui.drag_float(
			"##ui-dpi-scale", settings.dpi_scale, v_speed=0.01, v_min=0.5, v_max=3.0, format="%.2fx")
		if changed:
			new_dpi_scale = max(0.5, min(3.0, new_dpi_scale))
			settings.dpi_scale = new_dpi_scale
			app_settings.save(settings)
			# Text preview only (see app.py's set_live_ui_scale_preview()) --
			# paddings/spacing/button sizes still need a manual restart, see
			# the text below (no in-app restart button: doesn't work when
			# launched through ryztart).
			self.set_live_ui_scale_preview(_dpi_scale() * new_dpi_scale)

		imgui.text_disabled("Restart Patina manually for a font/size/DPI change to fully take effect.")

	def _draw_bottom_bar(self):
		"""Pinned at the very bottom of the panel: the scene panel (editable
		scene name, [Load] [Save] [Export] [Export as], see
		_draw_scene_panel()), the list of the scene's elements (see
		_draw_scene_elements()), and Quit flush against the right
		edge. Always drawn (even with nothing loaded) so Quit stays reachable.
		The active-workspace row used to live here too -- moved to the top of
		the Explorer window instead (see Explorer.extra_header in __init__),
		always reachable there regardless of what's loaded in this panel."""
		imgui.separator()

		writable = self.shape_file is not None and self.shape_file.type_name in _WRITABLE_SHAPE_TYPES

		self._draw_scene_panel()

		imgui.separator()
		self._draw_scene_elements(writable)

		quit_label = "Quit"
		quit_width = imgui.calc_text_size(quit_label).x + imgui.get_style().frame_padding.x * 2
		avail = imgui.get_content_region_avail().x
		if avail > quit_width:
			imgui.set_cursor_pos_x(imgui.get_cursor_pos_x() + avail - quit_width)
		if _colored_button(quit_label, _QUIT_BUTTON_COLOR):
			self.request_exit()

		if writable:
			self._draw_save_confirmation_popup()
		if self._save_status:
			imgui.text_wrapped(self._save_status)

	def _draw_scene_panel(self):
		"""Scene name (editable -- only the name Save / Export use, nothing is
		renamed on disk) and [Load] [Save] [Export] [Export as]. [Export] and
		[Export as] need a creature displayed in the Bind preview. Every
		open_popup is paired with its draw call in this same ID scope."""
		workspace_dir = self.workspace_setup_dialog.active_workspace_dir
		if self._scene_title_synced != self._scene_name:
			self._scene_title_synced = self._scene_name
			self._scene_title_input = Path(self._scene_name).stem
		imgui.text_colored((0.7, 0.7, 0.7, 1.0), "SCENE")
		imgui.same_line()
		imgui.set_next_item_width(max(imgui.get_content_region_avail().x, 60))
		_, self._scene_title_input = imgui.input_text("##scene-title", self._scene_title_input)
		stem = self._scene_panel_name()

		imgui.begin_disabled(workspace_dir is None)
		if _colored_button("Load##scene-panel", _EXPORT_AS_BUTTON_COLOR):
			self._open_scene_load_popup()
		imgui.end_disabled()
		self._draw_scene_load_popup()
		imgui.same_line()

		imgui.begin_disabled(workspace_dir is None or not stem)
		if _colored_button(f"{fa_icons.ICON_FA_FLOPPY_DISK} Save##scene-panel", _SAVE_BUTTON_COLOR):
			self._request_scene_save(stem)
		imgui.end_disabled()
		if imgui.is_item_hovered():
			imgui.set_tooltip(f"Write the scene as {stem}.scene (a new file: the previous one stays)"
			                  if workspace_dir is not None and stem else "Save unavailable -- needs an active workspace and a valid name")
		self._draw_scene_overwrite_popup()
		imgui.same_line()

		# Exportable as soon as one shape is shown: the creature when displayed,
		# standalone shapes alone otherwise (no skeleton then).
		scene_shown = self._scene_has_exportable_content()
		imgui.begin_disabled(not scene_shown or workspace_dir is None or not stem)
		if _colored_button("Export##scene-panel", _QUICK_EXPORT_BUTTON_COLOR):
			imgui.open_popup("##scene-export-format-popup")
		imgui.end_disabled()
		if imgui.is_item_hovered():
			imgui.set_tooltip(
				f"Export every shown shape of the scene (the creature with its animation, if displayed) to {workspace_dir / 'exports'}/{stem}.<format>"
				if scene_shown and workspace_dir is not None and stem
				else "Export unavailable -- needs a shown shape in the scene, an active workspace and a valid name")
		if imgui.begin_popup("##scene-export-format-popup"):
			for export_format in self._scene_export_formats():
				clicked, _ = imgui.selectable(f"{export_format.label} (.{export_format.extension})", False)
				if clicked and workspace_dir is not None and stem:
					exports_dir = workspace_dir / "exports"
					exports_dir.mkdir(parents=True, exist_ok=True)
					shape_values, rigid_attachments, static_shapes, skeleton, animation = self._scene_export_payload()
					self.export_dialog.quick_export_assembled_creature(
						shape_values, skeleton, animation,
						stem, export_format, self.search_paths_dialog.find_file,
						exports_dir, rigid_attachments=rigid_attachments, static_shapes=static_shapes)
			imgui.end_popup()
		imgui.same_line()

		imgui.begin_disabled(not scene_shown or not stem)
		if _colored_button("Export as##scene-panel", _EXPORT_AS_BUTTON_COLOR):
			imgui.open_popup("##scene-export-as-format-popup")
		imgui.end_disabled()
		if imgui.is_item_hovered():
			imgui.set_tooltip("Export every shown shape of the scene (the creature with its animation, if displayed): format, name and folder asked"
			                  if scene_shown and stem else "Export unavailable -- needs a shown shape in the scene and a valid name")
		if imgui.begin_popup("##scene-export-as-format-popup"):
			for export_format in self._scene_export_formats():
				clicked, _ = imgui.selectable(f"{export_format.label} (.{export_format.extension})", False)
				if clicked and stem:
					shape_values, rigid_attachments, static_shapes, skeleton, animation = self._scene_export_payload()
					default_folder = workspace_dir / "exports" if workspace_dir is not None else None
					self.export_dialog.export_assembled_creature(
						shape_values, skeleton, animation,
						stem, export_format, self.search_paths_dialog.find_file,
						rigid_attachments=rigid_attachments, static_shapes=static_shapes,
						source_folder=default_folder if default_folder is not None and default_folder.is_dir() else None)
			imgui.end_popup()

	@staticmethod
	def _scene_export_formats():
		"""Skin-capable formats only (see export_dialog.py's _SKIN_CAPABLE_EXTENSIONS)."""
		return [f for f in EXPORT_FORMATS if f.extension in ("dae", "fbx", "gltf", "glb")]

	def _scene_has_exportable_content(self):
		"""True if the scene export has something to write: the creature
		displayed in the Bind preview, or at least one shown shape (the edited
		one when shown and loaded, or a shown scene entry)."""
		if self._show_assembled_creature and self._bind_creature_name and self._bind_skeleton is not None:
			return True
		if self.shape_file is not None and self._main_shape_shown():
			return True
		return any(entry.id != self._scene.edited_id and self._scene.is_shown(entry) for entry in self._scene.entries)

	def _standalone_node_matrix(self, node_path):
		"""`node_path`'s world matrix (relative to self.render, the same Z-up
		space the creature is built in) as the 4x4 column-convention matrix
		assimp_py.Node expects (see _panda_mat4_to_nel_matrix())."""
		return _panda_mat4_to_nel_matrix(node_path.get_mat(self.render))

	@staticmethod
	def _content_root_local_matrix(content_root):
		"""`content_root`'s LOCAL matrix (relative to its anchored parent, i.e.
		the bone world matrix node) as the column-convention 4x4 matrix
		assimp_py.Node expects; identity when there is no live content root.
		Panda's v' = v * M and NeL/assimp's v' = M * v are the same transform
		(plain transpose, see _panda_mat4_to_nel_matrix())."""
		if content_root is None or content_root.is_empty():
			return ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 1.0))
		return _panda_mat4_to_nel_matrix(content_root.get_mat())

	def _scene_export_payload(self):
		"""(shape_values, rigid_attachments, static_shapes, skeleton, animation)
		of EVERY SHOWN shape of the scene for
		shape_export.export_assembled_creature(): the creature's pieces, a
		skinned scene shape replacing the piece of its slot, every rigid
		scene shape bound on an attach point as (name, shape_value,
		bone_name, matrix4) -- matrix4 = its content root's LOCAL matrix
		relative to the bone (edited shape: model_root's matrix, position/
		rotation/scale edits included; other shapes: default_rot_quat only,
		as in the viewport), and every shown shape bound on nothing as
		(name, shape_value, matrix4) -- its viewport node's world matrix
		(_reference_root entry node, or model_root for the edited shape),
		exported static in bind pose (no bones, even when skinned). Same
		resolution as the viewport (_apply_edited_shape_to_creature() for the
		edited shape, _apply_scene_shapes_to_creature() for the others).
		`skeleton` / `animation` are None when no creature is displayed."""
		creature = self._creature_displayed() and self._show_assembled_creature
		shape_values = dict(self._assembled_creature_shape_values) if creature else {}
		skeleton = self._bind_skeleton if creature else None
		animation = self._bind_animation if creature else None
		rigid_attachments = []
		static_shapes = []
		edited = self._scene.entry(self._scene.edited_id)
		edited_name = self._scene_entry_label(edited) if edited is not None else "edited"
		if self.shape_file is not None and self._main_shape_shown():
			if creature and self._bind_slot_override and self._assembled_creature_loaded_shape_node is not None:
				shape_values[self._bind_slot_override] = self.shape_file.value
			elif creature and self._bind_attach_point:
				local_matrix = self._content_root_local_matrix(self._assembled_creature_loaded_shape_content_root)
				rigid_attachments.append((edited_name, self.shape_file.value, self._bind_attach_point, local_matrix))
			else:
				matrix = self._standalone_node_matrix(self.model_root)
				static_shapes.append((edited_name, self.shape_file.value, matrix))
		for entry in self._scene.entries:
			if entry.id == self._scene.edited_id:
				continue
			label = self._scene_entry_label(entry)
			if not self._scene.is_shown(entry):
				continue
			shape_file = self._get_scene_shape(entry)
			if shape_file is None:
				continue
			if creature and self._scene_entry_bound_on_creature(entry):
				if entry.bind_slot:
					shape_values[entry.bind_slot] = shape_file.value
				else:
					bound = self._scene_bound.get(entry.id) or {}
					local_matrix = self._content_root_local_matrix(bound.get("content_root"))
					rigid_attachments.append((label, shape_file.value, entry.bind_attach_point, local_matrix))
				continue
			node_path = self._reference_root.find(entry.id)
			if node_path.is_empty():
				continue
			matrix = self._standalone_node_matrix(node_path)
			static_shapes.append((label, shape_file.value, matrix))
		return shape_values, rigid_attachments, static_shapes, skeleton, animation

	# ------------------------------------------------------------------
	# Scene elements list (shapes / anims / skels)
	# ------------------------------------------------------------------

	def _draw_scene_elements(self, writable):
		"""Every element of the scene, grouped shapes / anims / skels, icons
		only (text in the tooltips). Shapes: every self._scene.entries entry
		(Save, Export, Export as, Remove). Anims: the animation of the active
		Bind preview level (none at "Pose") (Export, Export as, Remove = back to
		Pose). Skels: the displayed creature's skeleton (Export, Export as,
		Remove = remove the creature). Remove never touches a file. No push_id
		around the rows: _on_save_clicked() opens the overwrite popup in the ID
		scope of this panel, where _draw_save_confirmation_popup() looks for
		it, so every widget carries its own unique ##id instead."""
		workspace_dir = self.workspace_setup_dialog.active_workspace_dir
		imgui.text_colored((0.7, 0.7, 0.7, 1.0), "SHAPES")
		if not self._scene.entries:
			imgui.text_disabled("(no shape in the scene)")
		for entry in list(self._scene.entries):
			self._draw_scene_shape_row(entry, workspace_dir, writable)

		creature = self._creature_displayed() and self._show_assembled_creature
		anim_name = self._scene_anim_name() if creature else None
		if anim_name is not None:
			imgui.text_colored((0.7, 0.7, 0.7, 1.0), "ANIMS")
			self._draw_scene_anim_row(anim_name, workspace_dir)
		if creature:
			imgui.text_colored((0.7, 0.7, 0.7, 1.0), "SKELS")
			self._draw_scene_skel_row(workspace_dir)

	def _scene_anim_name(self):
		"""The .anim played at the active Bind preview level, or None at level
		Pose / when nothing is picked or loaded."""
		if self._bind_anim_level == "pose" or self._bind_animation is None:
			return None
		record = self._bind_creatures.get(self._bind_creature_name)
		if record is None:
			return None
		return self._resolve_bind_animation_name(record)

	def _scene_format_popup(self, popup_id, formats):
		"""The format popup of an element's Export / Export as (opened with
		imgui.open_popup(popup_id) in this same ID scope): the chosen
		ExportFormat or None."""
		chosen = None
		if imgui.begin_popup(popup_id):
			for export_format in formats:
				clicked, _ = imgui.selectable(f"{export_format.label} (.{export_format.extension})", False)
				if clicked:
					chosen = export_format
			imgui.end_popup()
		return chosen

	def _draw_scene_shape_row(self, entry, workspace_dir, writable):
		label = self._scene_entry_label(entry)
		is_edited = entry.id == self._scene.edited_id
		uid = entry.id
		is_temp = is_edited and not entry.kept
		imgui.text(label + (" (temporary)" if is_temp else ""))
		imgui.same_line()

		# --- Save ---
		stash = self._scene_dirty.get(entry.id)
		if is_edited:
			save_path = self._workspace_shape_save_path() if writable else None
			save_tooltip = (f"Save {label} to {save_path}" if save_path is not None
			                else "Save unavailable -- needs an active workspace and a writable shape type")
		elif stash is not None:
			save_path = self._workspace_shape_save_path_for(stash["name"])
			save_tooltip = (f"Save the modified {label} to {save_path}" if save_path is not None
			                else "Save unavailable -- needs an active workspace")
		else:
			save_path = None
			save_tooltip = f"Save unavailable -- {label} has no unsaved change (only the shape being edited or a modified one can be saved)"
		if _icon_button(f"{fa_icons.ICON_FA_FLOPPY_DISK}##elt-save-{uid}", save_tooltip, disabled=save_path is None):
			if is_edited:
				self._on_save_clicked()
			else:
				self._save_unsaved_item({"entry_id": entry.id, "name": stash["name"] or entry.id})
		imgui.same_line()

		# --- Export / Export as ---
		shape_file = self.shape_file if is_edited else self._get_scene_shape(entry)
		can_export = shape_file is not None
		if is_edited:
			name = self._shape_source_name or label
			skeleton, animation = self._bone_preview_skeleton, self._bone_preview_animation
			source_folder = self._shape_source_path.parent if self._shape_source_path is not None else None
		else:
			name = label
			skeleton = animation = None
			source_folder = None
		quick_popup = f"##elt-export-fmt-{uid}"
		if _icon_button(f"{fa_icons.ICON_FA_FILE_EXPORT}##elt-export-{uid}",
		                f"Export {label} straight to {workspace_dir / 'exports'}, no prompts" if workspace_dir is not None and can_export
		                else "Export unavailable -- needs an active workspace and a loaded shape",
		                disabled=workspace_dir is None or not can_export):
			imgui.open_popup(quick_popup)
		export_format = self._scene_format_popup(quick_popup, EXPORT_FORMATS)
		if export_format is not None and workspace_dir is not None and can_export:
			exports_dir = workspace_dir / "exports"
			exports_dir.mkdir(parents=True, exist_ok=True)
			self.export_dialog.quick_export(
				shape_file.value, name, export_format, self.search_paths_dialog.find_file, exports_dir,
				skeleton=skeleton, animation=animation)
		imgui.same_line()

		as_popup = f"##elt-export-as-fmt-{uid}"
		if _icon_button(f"{fa_icons.ICON_FA_UP_RIGHT_FROM_SQUARE}##elt-export-as-{uid}",
		                f"Export {label} as...: format, folder and textures asked" if can_export
		                else "Export unavailable -- the shape is not loaded", disabled=not can_export):
			imgui.open_popup(as_popup)
		export_format = self._scene_format_popup(as_popup, EXPORT_FORMATS)
		if export_format is not None and can_export:
			self.export_dialog.export(
				shape_file.value, name, export_format, self.search_paths_dialog.find_file,
				source_folder=source_folder, skeleton=skeleton, animation=animation)
		imgui.same_line()

		# --- Remove (from the scene only, the file is never touched) ---
		if is_temp:
			remove_tooltip = "Not in the scene yet (temporary shape): nothing to remove"
		elif is_edited:
			remove_tooltip = f"Remove {label} from the scene (it stays loaded as the temporary shape; the file is untouched)"
		else:
			remove_tooltip = f"Remove {label} from the scene (the file is untouched)"
		if _icon_button(f"{fa_icons.ICON_FA_TRASH}##elt-remove-{uid}", remove_tooltip, disabled=is_temp):
			if is_edited:
				entry.kept = False
			else:
				self._remove_scene_shape(entry)

	def _draw_scene_creature_part_row(self, kind, label, animation, workspace_dir):
		"""Export / Export as of an anim or a skel row: the displayed creature's
		pieces with its skeleton (Skel: no animation; Anim: with the animation),
		through the assembled-creature export -- a skeleton / animation file
		always carries a mesh (see ExportDialog._run_skel_anim_export())."""
		creature_values = dict(self._assembled_creature_shape_values)
		can_export = bool(creature_values) and self._bind_skeleton is not None
		stem = Path(label).stem
		quick_popup = f"##elt-{kind}-export-fmt"
		if _icon_button(f"{fa_icons.ICON_FA_FILE_EXPORT}##elt-{kind}-export",
		                f"Export {label} (with the creature's mesh) straight to {workspace_dir / 'exports'}, no prompts"
		                if workspace_dir is not None and can_export
		                else "Export unavailable -- needs an active workspace and a displayed creature",
		                disabled=workspace_dir is None or not can_export):
			imgui.open_popup(quick_popup)
		export_format = self._scene_format_popup(quick_popup, self._scene_export_formats())
		if export_format is not None and workspace_dir is not None and can_export:
			exports_dir = workspace_dir / "exports"
			exports_dir.mkdir(parents=True, exist_ok=True)
			self.export_dialog.quick_export_assembled_creature(
				creature_values, self._bind_skeleton, animation, stem, export_format,
				self.search_paths_dialog.find_file, exports_dir)
		imgui.same_line()

		as_popup = f"##elt-{kind}-export-as-fmt"
		if _icon_button(f"{fa_icons.ICON_FA_UP_RIGHT_FROM_SQUARE}##elt-{kind}-export-as",
		                f"Export {label} (with the creature's mesh) as...: format, name and folder asked"
		                if can_export else "Export unavailable -- needs a displayed creature", disabled=not can_export):
			imgui.open_popup(as_popup)
		export_format = self._scene_format_popup(as_popup, self._scene_export_formats())
		if export_format is not None and can_export:
			default_folder = workspace_dir / "exports" if workspace_dir is not None else None
			self.export_dialog.export_assembled_creature(
				creature_values, self._bind_skeleton, animation, stem, export_format,
				self.search_paths_dialog.find_file,
				source_folder=default_folder if default_folder is not None and default_folder.is_dir() else None,
				exports_dir=default_folder)
		imgui.same_line()

	def _draw_scene_anim_row(self, anim_name, workspace_dir):
		imgui.text(anim_name)
		imgui.same_line()
		self._draw_scene_creature_part_row("anim", anim_name, self._bind_animation, workspace_dir)
		if _icon_button(f"{fa_icons.ICON_FA_TRASH}##elt-anim-remove",
		                f"Remove {anim_name} from the scene (Bind preview back to Pose; the file is untouched)"):
			self._bind_anim_level = "pose"
			self._rebuild_assembled_creature()

	def _draw_scene_skel_row(self, workspace_dir):
		label = self._bind_skeleton_name or self._bind_creature_name
		imgui.text(label)
		imgui.same_line()
		self._draw_scene_creature_part_row("skel", label, None, workspace_dir)
		if _icon_button(f"{fa_icons.ICON_FA_TRASH}##elt-skel-remove",
		                f"Remove the creature {self._bind_creature_name} (and its skeleton) from the scene; nothing on disk is touched"):
			self._select_bind_creature("")
