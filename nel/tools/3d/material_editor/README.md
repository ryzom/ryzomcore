# NeL Material Editor (`nl_material_editor`)

A Qt application that edits the NeL materials of the models in the graphics folder of a project:
`.max` files in place, models of the other formats through a materials sidecar beside them. This
directory holds the application shell: the window, the Browse and Models panels, the NeL view with
the Zone Painter's navigation, material samples, settings and tests. Loading, editing and saving
come in later stages through the seams listed below.

## Layout of the code

| Path | What |
|---|---|
| `main.cpp` | entry: NeL application context, log, command line, style and theme, the window |
| `command_line.*` | `SCommandLine`, `parseCommandLine` |
| `project.*` | `CProject`: the project root (nearest folder with `.nel`) and the graphics folder |
| `editor_settings.*` | `CEditorSettings` over a `QSettings` (`"Ryzom Core"`, `"nl_material_editor"`) |
| `theme.*`, `icons.*` | Fusion with the light, dark and system palettes; icons painted from code |
| `app_log.*` | the log file in the per-user NeL application directory |
| `script_runner.*` | `--script`: commands on the window without showing it |
| `ui/` | `CMainWindow`, `CPanelFrame`, the Browse model (`CFolderTreeModel`), the Models model (`CModelListModel`, `model_formats`), the Materials panel (`CMaterialsPanel`, `CMaterialListModel`), the Material panel (`CMaterialPanel`) |
| `viewport/` | `CViewportCore` (driver, scene, camera, lights, navigation; no Qt), `CViewportWidget` (the native widget), `CNavInput` (Qt input to `NL3D::CNavMouseListener`), `CSampleRenderer`, the test sphere |
| `widgets/` | the property widgets and dialogs (rollout layout, spinner, colour swatch, map button, Select Texture, Colour Selector); added by `CMakeLists.txt` when present |
| `tests/` | `nl_material_editor_shell_test` (GoogleTest on the offscreen Qt platform) |

Everything except `main.cpp` is the static library `nl_material_editor_lib`, which the tests link.

## Command line

```
nl_material_editor [--root <dir>] [--graphics <dir>] [--driver opengl|opengl3|direct3d]
                   [--script <file>] [--offscreen] [--settings <ini>] [--probe <file>]
                   [--write-icon <dir>] [file or folder]
```

- The project root is the nearest folder containing a `.nel` directory, searched upward from
  `--root`, else from the opened file or folder, else from the current directory. The graphics
  folder is `<root>/graphics`, or `--graphics`. No root: the window says so and offers nothing to
  browse. Nothing is created: no `.nel`, nothing in the graphics folder.
- `--driver` chooses the driver of this run; View > Driver saves the choice for the next start (the
  driver is not switched at run time).
- `--script` and `--offscreen` are for tests; `--settings` keeps the settings in an ini file instead
  of the user's store, so a test leaves the user's settings alone. The commands are listed in
  `script_runner.h`.
- `--probe` is reserved for the child process that loads a file for the editor: it prints
  "probe not implemented" and exits with code 2 until the loaders are in.
- `--write-icon <dir>` writes the application icon at the sizes of the `.ico`. The `.ico` is packed
  from them with Pillow (the externals' Python):
  `Image.open("nl_material_editor_256.png").save("nl_material_editor.ico", sizes=[(16,16), (20,20), (24,24), (32,32), (40,40), (48,48), (64,64), (128,128), (256,256)])`.

## Where the later stages plug in

| Stage | Seam |
|---|---|
| Project configuration | `CProject` (`project.h`): read `graphics/nel.cfg` through `NLPIPELINE::CProjectConfig` (texture search paths, remapped extensions) where the comment marks it. |
| Model formats | `modelFileExtensions()` (`ui/model_formats.cpp`): replace the provisional list after `max` with the extensions the importer reports. `isModelFileName` keeps sidecars (`*.materials.gltf`) out. |
| Loading a model | `CMainWindow::modelActivated(path)` is emitted when a model is selected; nothing is loaded by the window. Load in a `--probe` child first (the `.max` library stops on input it does not expect); mark failures with `CMainWindow::setModelState(path, ModelFailed, reason)`. |
| The scene | `CMainWindow::viewport()->core()`: `clear()` (also removes the test sphere), `addInstance(shape, matrix)` per node (the viewport keeps the shape in the driver's shape bank and removes it with its last instance), `instance(id)` for its materials, `frameAll()`, `selectTextureSet(n)`, `setAnimationTime(seconds)`. The scene API works before the driver exists: instances are made when it is created. |
| Material samples | `viewport()->samples()` (`CSampleRenderer::renderImage(material, size, error)`): the material on a lit sphere, on the checker when blended or alpha tested, drawn with the view's driver into a render target. A sample is at most as large as the view's window; a null image comes back with the reason otherwise. |
| Materials panel | implement `CMaterialListModel` (roles in `ui/material_list_model.h`) over the document and give it to `materialsPanel()->setModel()`; `materialSelected(id)` reports the selection. `CPlaceholderMaterialList` is the stand-in. |
| Material panel | `materialPanel()->setTitle()`, `addRollout(widget)` in the script's rollout order, `clearRollouts()`. Revert and Save at its bottom follow `revertAction()` and `saveAction()`. |
| Multi/Sub-Object | `setMultiSubContent(widget)`, `setMultiSubVisible(bool)`: the container under the view. |
| Timeline | `setTimelineContent(widget)`, `setTimelineVisible(bool)`: the strip between the view and Multi/Sub-Object. |
| Undo | add one `QUndoStack` per document to `undoGroup()` and make the open one active; Edit > Undo / Redo and the toolbar follow it. |
| Saving | enable `saveAction()`, `saveAllAction()`, `revertAction()` (disabled with a tooltip until then) and connect `saveRequested()`, `saveAllRequested()`, `revertRequested()`; `setModelState(path, ModelDirty, ...)` marks unsaved files in Models. |
| Errors | `showError(text)` keeps a message in the status bar (and the log) until dismissed; `showHint(text)` is a passing message. |

## The view

- A plain widget with a native window; the driver binds its own context to it. It is created when
  the widget is first shown. Mouse, wheel and keys come from Qt and go to
  `NL3D::CNavMouseListener` through `CNavInput`, with the modifier state Qt reports, so the bindings
  are the Zone Painter's: middle drag pans, Ctrl+middle pans faster, Shift+middle pans along one
  axis, Alt+middle orbits, Ctrl+Alt+middle dollies, the wheel steps toward the view target, Z frames
  everything, Shift+Z and Shift+Y step through the view history. The left and right buttons are
  left for selection.
- The driver gets no native messages of the widget; on Windows it is told the size of the window
  through a WM_SIZE handed to its window procedure (the OpenGL drivers learn the size of a window
  they did not create only from that message), on X11 through `setMode`.
- The framing and the closest approach follow the size of the scene
  (`CNavMouseListener::setMinFrameRadius`, `setMinTargetDistance`), so small models frame closely.
- Frames are drawn on a timer while the view is shown and its window not minimised; losing the
  focus does not slow it.
- The key light follows the camera (View > Lighting sets its direction and colour, and the ambient
  colour); the background colour is in View > Background Colour.

## Tests

`nl_material_editor_shell_test` runs on the offscreen Qt platform. Scratch trees are made under
`tests/scratch` of the build tree; pictures of the window and of the drivers' output go to
`tests/screenshots` there. The view test draws with each driver into a child of a top level window
that is never shown (Windows); a driver whose library is not built is skipped with the reason.
