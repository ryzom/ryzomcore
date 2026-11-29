# NeL Material Editor (`nl_material_editor`)

A Qt application that edits the NeL materials of the models in the graphics folder of a project:
`.max` files in place, models of the other formats through a materials sidecar beside them
(`<model>.materials.gltf`). The window has the Browse and Models panels, the NeL view with the Zone
Painter's navigation, the Materials grid, the Multi/Sub-Object panel and the Material panel with the
rollouts of the NeL Material script. The panels and the view work on the interfaces of
`ui/edit_interfaces.h`; `ui/document_binding.*` implements them over the documents of `doc/`.

## Layout of the code

| Path | What |
|---|---|
| `main.cpp` | entry: NeL application context, log, command line, style and theme, `CEditorApp` |
| `editor_app.*` | `CEditorApp`: the document session, its binding and the window; switching the project |
| `command_line.*` | `SCommandLine`, `parseCommandLine` |
| `project.*` | `CProject`: the project root (nearest folder with `.nel`) and the graphics folder |
| `editor_settings.*` | `CEditorSettings` over a `QSettings` (`"Ryzom Core"`, `"nl_material_editor"`) |
| `theme.*`, `icons.*` | Fusion with the light, dark and system palettes; icons painted from code |
| `app_log.*` | the log file in the per-user NeL application directory |
| `script_runner.*` | `--script`: commands on the real window without showing it |
| `doc/` | the documents: `CSession` (open files, project paths, the probe), `CDocument` (material tree, shapes, undo stack, saving), the backends `CMaxBackend` (`.max` through the shape exporter's code) and `CAssimpBackend` (generic models and their sidecar, `sidecar.*`), the probe child (`probe.*`), the water preview (`water_preview.*`); library `nl_material_editor_doc` |
| `ui/` | `CMainWindow`, `CPanelFrame`, the Browse model (`CFolderTreeModel`), the Models model (`CModelListModel`, `model_formats`), the Materials panel (`CMaterialsPanel`, `CSampleSlotDelegate`, `CMaterialGridModel`), the Material panel (`CMaterialPanel`, `CMaterialRollouts`), the Multi/Sub-Object panel (`CMultiSubPanel`), the samples (`CSampleCache`), the open models in the window (`CSessionController`), the binding to `doc/` (`document_binding.*`) |
| `ui/edit_interfaces.h` | what the panels and the view need from a document: `IMaterialEditTarget` (one material), `IMaterialList` (the materials and the Multi/Sub-Object slots), `IEditorDocument` (one model), `IDocumentSession` (the open models) |
| `viewport/` | `CViewportCore` (driver, scene, camera, lights, navigation; no Qt), `CViewportWidget` (the native widget, or a hidden native window on the offscreen platform), `CHiddenWindow`, `CNavInput` (Qt input to `NL3D::CNavMouseListener`), `CSampleRenderer`, `CSceneBinding` (a document in the view, picking, the default animations), `buildPreviewMaterial` (textures from exactly the resolved files), the test sphere |
| `widgets/` | the property widgets and dialogs (rollout layout, spinner, colour swatch, map button, Select Texture, Colour Selector) |
| `tests/`, `doc/tests/`, `widgets/tests/` | the three test programs (see Tests) |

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
  browse. Nothing is created: no `.nel`, nothing in the graphics folder. File > Recent Roots
  switches the project (the open models are closed first, with the question about unsaved ones).
- The texture folders come from `DatabaseTextureSearchPaths` of `graphics/nel.cfg` (that file, not
  one of a folder above). Without the file, or with one its reader refuses, the window says so once
  and textures are found by their paths only; a file without `Identifier` is used and the missing
  line is named. The import of a generic model reads `nel.cfg` too: what it cannot use is a load
  message of the model, which opens.
- `--driver` chooses the driver of this run; View > Driver saves the choice for the next start (the
  driver is not switched at run time).
- `--script` and `--offscreen` are for tests: the window is the real one, never shown; the view
  draws into a hidden native window. `--settings` keeps the settings in an ini file instead of the
  user's store. The commands are listed in `script_runner.h`.
- `--probe <file>` is the child process that loads a file for the editor (`doc/probe.h`): it loads
  and builds the file as the document backends do, without a window or a driver, prints one
  `PROBE` line (ok, or failed with the reason) and exits with 0 or 1; a file the libraries stop on
  ends it with their exit code. The editor reads the result before it loads the file itself, so a
  file that would stop the editor fails to open with the reason instead.
- `--write-icon <dir>` writes the application icon at the sizes of the `.ico`. The `.ico` is packed
  from them with Pillow (the externals' Python):
  `Image.open("nl_material_editor_256.png").save("nl_material_editor.ico", sizes=[(16,16), (20,20), (24,24), (32,32), (40,40), (48,48), (64,64), (128,128), (256,256)])`.

## How the window works on documents

| Part | What happens |
|---|---|
| Opening | A folder lists its models without reading them; a model selected in Models opens in the background: the probe child first, then a `.max` scene is read and built in a thread of its own (the status bar says which), a generic model at once. Models marks it opening, then clean, or failed with the reason as tooltip. What is wrong with the model as a whole (textures not found, counted; a damaged sidecar) is said once in the status bar, the details with each material. Models opened before stay open with their undo stacks. |
| Undo | One `QUndoGroup` in the window, one `QUndoStack` per document, the shown model's active; Edit > Undo and Redo, the toolbar and the shortcuts act on it, named after the edit ("Undo Diffuse colour"). An edit request with an interaction id merges into one step (`SInteraction`). |
| Materials | `CMaterialGridModel` over `IMaterialList` in the grid; a Multi/Sub-Object opens its slots under the view; the selected (sub-)material's `IMaterialEditTarget` goes to the Material panel. A left click in the view selects the material under the cursor (`CSceneBinding::pick`). |
| Material panel | `CMaterialRollouts` builds the script's rollouts from the catalogue and binds them to the target; a control the document cannot change is disabled with the reason as tooltip (`IMaterialEditTarget::canEditParam`). Select Texture opens with the session's folders (`ITextureChooser`). Problems are listed under the title, coloured by level. |
| Multi/Sub-Object | The slots with their stored material ids and on/off switches. The number of slots, their order and the switches are not editable: in a `.max` file they change with new objects of the scene, which the editor does not write; a generic model has no Multi/Sub-Object. |
| View | `CSceneBinding`: the document's nodes, live materials, texture sets, the flash of the selection (View > Highlight Selection). View > Play Animation plays the default animations of the nodes, texture matrix tracks included, as the game does; a generic model's tracks are kept, not played (the game does not play them either). Water shapes are built again from the edited parameters, so water edits show; the exporter's output is unchanged. |
| Saving | Save, Save All and Revert act on the documents, disabled with the reason as tooltip; dirty models have a star in Models and in the title bar; closing asks once for every unsaved model (Save All, Discard, Cancel); a file changed on disk shows a bar at the top of the Material panel (Reload, Overwrite). A sidecar keeps what the editor does not own (other glTF members, foreign keys of an entry) through a save; a read-only sidecar is not replaced; a damaged one makes the model read-only. |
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
- Models are drawn at their finest level of detail (a load balancing group of its own), multi-LOD
  shapes in both passes whatever their opacity flags say.
- The framing and the closest approach follow the size of the scene
  (`CNavMouseListener::setMinFrameRadius`, `setMinTargetDistance`), so small models frame closely.
- Frames are drawn on a timer while the view is shown and its window not minimised; losing the
  focus does not slow it.
- The key light follows the camera (View > Lighting sets its direction and colour, and the ambient
  colour); the background colour is in View > Background Colour.

## Tests

`ctest -R nl_material_editor` runs the three programs (with the externals and Qt on `PATH`):

- `nl_material_editor_widgets_test`: the widgets and dialogs.
- `nl_material_editor_doc_test`: documents, commands, backends, sidecar, probe.
- `nl_material_editor_shell_test`: the window on the offscreen Qt platform with the real documents
  and real drivers drawing into a hidden native window (Windows): opening every kind of model,
  selection, editing every kind of control, undo, saving, the animation, water, the Multi/Sub-Object
  panel, robustness (`ut_mtled_robustness.it.cpp`), `--script`, and the review pictures. It depends
  on the driver libraries of the build and on `nl_material_editor` (the probe) and `mesh_export`.

Scratch trees are made under `tests/scratch` of the build tree; pictures of the window and of the
drivers' output go to `tests/screenshots` there, the review pictures of the panels to `review`, and
those of the application on real models to `review_app`. Tests on files of the graphics checkout
read `NEL_GRAPHICS_DIR` (its `graphics` folder) and copy the files into a scratch project; without
it they are skipped, and the rest runs on generated models and the repository's `street.max`.
`tests/memory_document.*` (`CMemorySession`) holds documents in memory for the tests of the panels.
