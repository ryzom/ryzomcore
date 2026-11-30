# import_watcher

**Fichier :** `nel/tools/forgery/ryzom_forgery/import_watcher.py`

## Rôle

Surveille **tout le workspace** (excluant les chemins exclus, `Settings.exclusion_rules`)
pour des fichiers `.obj`/`.dae`/`.fbx`/`.gltf`/`.glb` créés ou modifiés (`IMPORT_EXTENSIONS`,
n'importe quel dossier), et maintient `<workspace>/shapes/` synchronisé automatiquement :
import complet si la shape cible n'existe pas encore, mise à jour de la géométrie + texture
diffuse si elle existe déjà. C'est le mécanisme "auto-export -> shapes/", chantier terminé
(voir Points notables).

**Reworké** (chantier "Workspace watcher: extension-based triggers anywhere +
duplicate-name guard", `project-todos/ryzom-core/forgery-object-editor.md`) : déclenché
sur une source n'importe où dans le workspace désormais, plus seulement `imports/` (ce
dossier reste créé comme emplacement de dépôt suggéré par défaut, mais n'est plus spécial
pour le watcher lui-même).

**Dossier `exports/`** : tout chemin sous `<workspace>/exports/` est ignoré (`_is_in_exports_dir`, chemins résolus) par `_import_sources()` (scan initial / `reconcile`) et par `handle_settled()` (événement fichier), même si l'utilisateur a retiré la règle d'exclusion par défaut de `exports/`. Les exports de scène y sont donc écrits sans préfixe `__skip__` (voir `export_dialog.md`) ; le préfixe `__skip__` reste filtré pour les autres dossiers (« Export as » ailleurs).

## API principale

- `IMPORT_EXTENSIONS` — `{".obj", ".dae", ".fbx", ".gltf", ".glb"}`, dérivé de
 `shape_import.IMPORTERS`.
- `_INVALID_NAME_CHARS = re.compile(r"[^A-Za-z0-9_-]")`, `sanitize_shape_name`, `target_shape_path` — dérivent le nom de fichier `.shape`
 cible à partir du fichier importé. Placement libre (`project-todos/forgery/free_placement_migration.md`) : `target_shape_path()` cherche d'abord ce nom n'importe où dans le workspace (`virtual_categories.find_existing_file()`), et ne retombe sur `<workspace>/shapes/<nom_sanitizé>.shape` que si le fichier n'existe nulle part encore.
- `export_new_shape` — cible absente : import complet headless via
 `find_importer` (même chemin que `apps/shape_importer.py`).
- `update_existing_shape` — cible présente : remplace uniquement la
 géométrie (`shape_file.value.geom = mesh.geom`) et met à jour la texture
 diffuse de chaque matériau si elle a changé (`_update_diffuse_texture`) —
 tout le reste (blend, alpha-test, 2-sided, autres stages Multi Bitmap) est préservé.
- Exceptions : `MaterialCountMismatch` (levée ) si le nombre de
 matériaux diffère entre l'existant et le nouveau mesh ; `UnsupportedShapeTypeError` si la shape existante n'est pas un `CMesh` simple.
- `_backup_and_reexport` — en cas de `MaterialCountMismatch` : renomme la
 cible en `<stem>_backup_<YYYYMMDD_HHMMSS><suffix>` puis ré-exporte le nouveau mesh sous
 le nom cible d'origine (flux 100% automatique, sans popup de conflit).
- `_maybe_export_skeleton(source_path)` — appelé après chaque écriture réussie d'un `.shape`
 (nouvel export, mise à jour, ou backup-and-reexport). Appelle `shape_import.extract_skeleton()` ;
 si un squelette en ressort, l'écrit sous `<nom d'armature sanitizé, en minuscule>.skel`,
 trouvé n'importe où dans le workspace (`find_existing_file`) ou à défaut dans
 `<workspace>/skels/`. **Squelette partagé** (`project-todos/forgery/
 mesh_skel_anim_io.md`) : ce `.skel` peut être utilisé par plusieurs fichiers sources
 différents (plusieurs pièces d'un même rig) -- une fois qu'il existe, seul le fichier
 source dont le nom (sanitizé, minuscule) correspond exactement au nom de l'armature est
 autorisé à le réécrire (n'importe quelle source peut le CRÉER la première fois). Chaque
 source, propriétaire ou non, obtient en plus son propre `<nom source>.skeleton` (voir
 `_write_skeleton_pointer()`) pointant vers le `.skel` réellement utilisé.
- `_write_skeleton_pointer(source_path, skel_name)` — écrit `<workspace>/build/<nom
 source sanitizé>.skeleton`, toujours réécrit (comme le `.anim`), contenu = juste le nom
 du `.skel` partagé (ex. `armature.skel`). Convention interne Forgery, jamais lue par le
 vrai client Ryzom (aucune extension `.skeleton` dans `ryzom-core`).
- `_maybe_export_animations(source_path, skeleton)` — appelé par `_maybe_export_skeleton()`
 juste après le traitement du `.skel`. Appelle `shape_import.extract_animation()` ; un
 `.anim` par clip trouvé, nommé d'après le clip (pas la source), **toujours réécrit**
 (contrairement au `.skel` -- une anim n'est pas partagée entre shapes comme peut l'être
 un squelette).
- `class ImportWatcher` — orchestre le tout, avec hooks `is_shape_open`,
 `on_open_shape_conflict`, `on_status`, `on_name_conflict` (docstrings détaillées) pour
 gérer le cas où la shape cible est actuellement ouverte dans le viewport de Patina, et
 le cas où deux sources différentes cibleraient le même `.shape`.
- **Ne possède pas son propre `Observer`.** `set_workspace_dir` mémorise le workspace
 actif, crée `imports/` (toujours créé, juste plus spécial au watcher), et lance sur un
 thread de fond un scan complet du workspace pour reconstruire l'index anti-doublon (sans
 rien réimporter par lui-même). `handle_settled` est enregistrée par `apps/object_editor.py`
 sur un `workspace_watch.WorkspaceWatcher` partagé via `register_extension(IMPORT_EXTENSIONS,
 ...)`.
- `reconcile()` / `_reconcile_worker()` — (chantier
 `workspace_switch_reconcile`, `project-todos/forgery/`) : rattrapage automatique sur un
 thread de fond, appelé par `apps/object_editor.py::_on_active_workspace_changed()` à
 chaque ouverture/changement de workspace (lancement de Patina inclus). Scanne toutes les
 sources connues comme sûres (`_import_sources()` + `DuplicateNameGuard.scan`) et appelle
 `_process(source_path)` pour celles dont le `.shape` cible n'existe pas ou dont la source
 est plus récente (`source.stat().st_mtime > target.stat().st_mtime`) — même moteur que
 `handle_settled`/`_process` (gestion du conflit shape-ouverte, du `MaterialCountMismatch`,
 des messages de statut, incluse gratuitement). Même principe que `tex_dds_sync.reconcile()`
 pour les textures.

## Garde-fou anti-doublon

Deux sources différentes (n'importe où dans le workspace) partageant le même nom de base
une fois sanitizé (`sanitize_shape_name(stem)`, insensible à la casse) cibleraient le même
`shapes/<nom>.shape` — collision silencieuse depuis que le déclenchement n'est plus limité
à `imports/`. Un `DuplicateNameGuard` (voir `duplicate_name_guard.py`) suit l'ensemble des
sources connues par cette clé ; une collision route vers le hook `on_name_conflict(path_a,
path_b)` au lieu d'exporter/mettre à jour l'un ou l'autre fichier — popup de résolution
côté `apps/object_editor_mixins/shape_io.py` (`_draw_name_conflict_popup`, partagée avec
`tex_dds_sync`/`workspace_sync`). Vérifié au démarrage (scan complet, avant tout import
pour une paire en conflit) et à chaque création/renommage réglé. Quand un côté du conflit
disparaît (suppression, ou renommage du fichier), le survivant est traité automatiquement
(`DuplicateNameGuard.remove()` le renvoie).

## Utilisation

- `apps/object_editor.py` : instancie `ImportWatcher`, fournit les hooks
 `is_shape_open`/`on_open_shape_conflict` (popup si la shape cible est ouverte dans le
 viewport), `on_name_conflict` (popup de doublon, voir ci-dessus), remonte `on_status`
 dans la sysbar (`_on_import_status` / `_flush_pending_import_status`), et enregistre
 `handle_settled` sur le `WorkspaceWatcher` partagé via `register_extension`.
- Utilise en interne le même moteur que `apps/shape_importer.py` (`find_importer`).

## Points notables / pièges

- **Pas de suivi d'état "dirty" dans Patina** (mentionné explicitement ) :
 si la shape cible est ouverte dans le viewport avec des modifications non
 sauvegardées, l'auto-import peut écraser ces modifications — d'où les hooks de
 conflit fournis à `ImportWatcher`.
- Le design a changé en cours de route pour le cas `MaterialCountMismatch` : un popup de
 confirmation était initialement prévu, remplacé par le flux 100% automatique
 (backup + ré-export), voir `_backup_and_reexport`.
- Chantier "Auto-export imports/ -> shapes/" **terminé** (5/5 steps). Journal narratif
 détaillé : `logs/forgery-object-editor.md`.
