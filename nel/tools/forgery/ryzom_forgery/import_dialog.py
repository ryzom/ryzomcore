"""Import flow UI for .obj/.dae/.fbx/.gltf/.glb -> .shape: asks for a source
mesh file (native dialog), then how to bring it in -- as a brand-new shape,
or replacing the currently open one's geometry while keeping its materials
(and any edits made to them: blend/alpha-test/2-sided/Multi Bitmap...).
"""

from pathlib import Path

from imgui_bundle import imgui, portable_file_dialogs as pfd

from ryzom_forgery.ui.popups import center_next_popup
from ryzom_forgery.shape_import import ShapeImportError, find_importer

_MODE_POPUP_ID = "Import mesh"
_ERROR_POPUP_ID = "Import failed"
_ERROR_COLOR = (1.0, 0.35, 0.35, 1.0)


class ImportDialog:
	"""`on_new_shape(mesh, source_path)` and `on_replace(mesh, source_path)`
	are called with the parsed `pynel.ryzom_shape.Mesh` once the user picks a
	mode in the popup -- `source_path` is the imported mesh file's own
	path, handed back so the new-shape flow can default its name/save
	location to it, and both flows can fall back to looking for the mesh's
	textures next to it (see object_editor.py's _texture_search_dirs)."""

	def __init__(self, on_new_shape, on_replace):
		self._on_new_shape = on_new_shape
		self._on_replace = on_replace

		self._file_dialog = None
		self._pending_mesh = None  # parsed Mesh, waiting on the mode popup
		self._pending_path = None  # the source file it was parsed from
		self._has_current_shape = False
		self._status = ""
		self._error_path = None  # file the error in _status refers to
		self._open_error_popup = False

	def open(self, has_current_shape):
		"""Opens a native file picker for a source mesh file (see
		shape_import.IMPORTERS for the supported extensions). `has_current_shape`
		gates whether "Replace in current shape" is offered in the mode popup."""
		self._has_current_shape = has_current_shape
		self._file_dialog = pfd.open_file(
			"Import mesh", "", ["Mesh files", "*.obj *.dae *.fbx *.gltf *.glb"])

	def draw(self):
		"""Call once per ImGui frame."""
		self._poll_file_dialog()
		self._draw_mode_popup()
		self._draw_error_popup()

	def _poll_file_dialog(self):
		if self._file_dialog is None or not self._file_dialog.ready(0):
			return
		dialog, self._file_dialog = self._file_dialog, None
		result = dialog.result()
		if not result:
			return

		path = Path(result[0])
		importer = find_importer(path)
		if importer is None:
			self._fail(path, f"Unsupported mesh format: {path.suffix!r}")
			return

		try:
			self._pending_mesh = importer(path)
		except (OSError, ShapeImportError) as exc:
			self._fail(path, f"Import failed: {exc}")
			return

		self._pending_path = path
		self._status = ""
		imgui.open_popup(_MODE_POPUP_ID)

	def _fail(self, path, message):
		self._status = message
		self._error_path = path
		self._open_error_popup = True

	def _draw_error_popup(self):
		if not self._status:
			return

		if self._open_error_popup:
			self._open_error_popup = False
			imgui.open_popup(_ERROR_POPUP_ID)

		center_next_popup()
		imgui.set_next_window_size_constraints((360, 0), (640, 600))
		flags = imgui.WindowFlags_.always_auto_resize.value
		opened, _ = imgui.begin_popup_modal(_ERROR_POPUP_ID, None, flags)
		if not opened:
			return

		if self._error_path is not None:
			imgui.text(f"File: {self._error_path.name}")
			imgui.separator()
		imgui.push_style_color(imgui.Col_.text.value, _ERROR_COLOR)
		imgui.push_text_wrap_pos(imgui.get_cursor_pos_x() + 440)
		imgui.text_unformatted(self._status)
		imgui.pop_text_wrap_pos()
		imgui.pop_style_color()
		imgui.separator()
		if imgui.button("OK"):
			self._status = ""
			self._error_path = None
			imgui.close_current_popup()

		imgui.end_popup()

	def _draw_mode_popup(self):
		if self._pending_mesh is None:
			return

		center_next_popup()
		flags = imgui.WindowFlags_.always_auto_resize.value
		opened, _ = imgui.begin_popup_modal(_MODE_POPUP_ID, None, flags)
		if not opened:
			return

		imgui.text(f"{len(self._pending_mesh.materials)} material(s) in the imported mesh.")
		imgui.separator()

		if imgui.button("Import as new shape"):
			mesh, self._pending_mesh = self._pending_mesh, None
			path, self._pending_path = self._pending_path, None
			imgui.close_current_popup()
			self._on_new_shape(mesh, path)

		imgui.begin_disabled(not self._has_current_shape)
		if imgui.button("Replace in current shape"):
			mesh, self._pending_mesh = self._pending_mesh, None
			path, self._pending_path = self._pending_path, None
			imgui.close_current_popup()
			self._on_replace(mesh, path)
		imgui.end_disabled()

		imgui.begin_disabled(True)
		imgui.button("Add to current shape (coming soon)")
		imgui.end_disabled()

		imgui.separator()
		if imgui.button("Cancel"):
			self._pending_mesh = None
			self._pending_path = None
			imgui.close_current_popup()

		imgui.end_popup()
