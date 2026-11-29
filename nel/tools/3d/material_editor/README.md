# NeL Material Editor (`nl_material_editor`)

A Qt application that edits the NeL materials of the models in the graphics folder of a project:
`.max` files in place, models of the other formats through a materials sidecar beside them. This
directory holds the application: the window, the Browse and Models panels, the NeL view with the
Zone Painter's navigation, the Materials grid, the Multi/Sub-Object panel, the Material panel with
the rollouts of the NeL Material script, settings and tests. The panels and the view work on the
interfaces of `ui/edit_interfaces.h`; the document side implements them (`ui/document_binding.*`
over `doc/`), and `CMemorySession` is the implementation of the tests and of `--script`.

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
| `ui/` | `CMainWindow`, `CPanelFrame`, the Browse model (`CFolderTreeModel`), the Models model (`CModelListModel`, `model_formats`), the Materials panel (`CMaterialsPanel`, `CSampleSlotDelegate`, `CMaterialGridModel`), the Material panel (`CMaterialPanel`, `CMaterialRollouts`), the Multi/Sub-Object panel (`CMultiSubPanel`), the samples (`CSampleCache`), the session of open models in the window (`CSessionController`) |
| `ui/edit_interfaces.h` | what the panels and the view need from a document: `IMaterialEditTarget` (one material), `IMaterialList` (the materials and the Multi/Sub-Object slots), `IEditorDocument` (one model), `IDocumentSession` (the open models) |
| `ui/memory_document.*` | `CMemorySession`, `CMemoryDocument`: documents held in memory, for the tests and `--script`, and the editor's session while no loader is connected |
| `viewport/` | `CViewportCore` (driver, scene, camera, lights, navigation; no Qt), `CViewportWidget` (the native widget), `CNavInput` (Qt input to `NL3D::CNavMouseListener`), `CSampleRenderer`, `CSceneBinding` (a document in the view), `buildPreviewMaterial` (textures from exactly the resolved files), the test sphere |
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
- `--probe <file>` is the child process that loads a file for the editor (`doc/probe.h`): it loads
  and builds the file as the document backends do, without a window or a driver, prints one
  `PROBE` line (ok, or failed with the reason) and exits with 0 or 1; a file the libraries stop on
  ends it with their exit code. The editor reads the result before it loads the file itself.
- `--write-icon <dir>` writes the application icon at the sizes of the `.ico`. The `.ico` is packed
  from them with Pillow (the externals' Python):
  `Image.open("nl_material_editor_256.png").save("nl_material_editor.ico", sizes=[(16,16), (20,20), (24,24), (32,32), (40,40), (48,48), (64,64), (128,128), (256,256)])`.

## How the window works on documents

`CMainWindow::setSession(session)` makes a `CSessionController`, which binds an `IDocumentSession`
to the window:

| Part | What happens |
|---|---|
| Opening | A model selected in Models is opened through the session (`open(path)`, in the background); Models marks it opening, then clean, or failed with the reason as tooltip; the status bar follows. Models opened before stay open with their undo stacks. |
| Undo | One `QUndoStack` per document in `undoGroup()`, the shown model's active. An edit request with an interaction id merges into one step (`SInteraction`). |
| Materials | `CMaterialGridModel` over `IMaterialList` in the grid; a Multi/Sub-Object opens its slots under the view; the selected (sub-)material's `IMaterialEditTarget` goes to the Material panel. A left click in the view selects the material under the cursor (`CSceneBinding::pick`). |
| Material panel | `CMaterialRollouts` builds the script's rollouts from the catalogue and binds them to the target; Select Texture opens with the session's folders (`ITextureChooser`). The rollouts take the panel's width up to 1.4 times the legacy width. |
| View | `CSceneBinding`: the document's nodes, live materials, texture sets, the flash of the selection (View > Highlight Selection), the default animations (Play). |
| Saving | Save, Save All and Revert act on the documents, disabled with the reason as tooltip; dirty models have a star in Models and in the title bar; closing asks once for every unsaved model (Save All, Discard, Cancel); a file changed on disk shows a bar at the top of the Material panel (Reload, Overwrite). |
| Errors | `showError(text)` keeps a message in the status bar (and the log) until dismissed; `showHint(text)` is a passing message. |

Still open as seams: the project configuration (`CProject`, `project.h`: `graphics/nel.cfg` through
`NLPIPELINE::CProjectConfig`), the model formats (`modelFileExtensions()` in `ui/model_formats.cpp`),
and the timeline (`setTimelineContent(widget)`, `setTimelineVisible(bool)`).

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
`tests/screenshots` there, the review pictures of the panels to `review` of the build tree. The view
tests draw with each driver into a child of a top level window that is never shown (Windows); the
test target depends on the driver libraries of the build, so a driver is skipped only when the build
does not configure it.
