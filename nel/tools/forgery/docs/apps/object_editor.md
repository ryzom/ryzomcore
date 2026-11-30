# Patina (object_editor.py)

**Fichier :** `nel/tools/forgery/ryzom_forgery/apps/object_editor.py` (~3861 lignes)

## Rôle

Patina est l'application principale de Ryzom Forgery : un éditeur/visualiseur de fichiers `.shape` NeL/Ryzom, construit sur Panda3D (rendu 3D) + ImGui (interface). `APP_INFO` (object_editor.py) la déclare avec l'id `"object_editor"`, le nom `"Patina"`, le sous-titre `"Object Editor"` et l'icône `"patina.png"` (fichier du paquet `ryzom_forgery`, utilisé par ryztart pour les raccourcis `.desktop`/`.lnk`).

Elle permet de :
- Parcourir l'arborescence de fichiers via l'Explorer hérité de `ForgeryApp` (filtre par défaut `*.shape`, object_editor.py).
- Charger et visualiser un `.shape` en 3D — le rendu ne couvre que `CMesh`, `CMeshMRM` (LOD le plus fin) et `CMeshMultiLod` (slot 0), voir la docstring de module lignes 1-7 ; les autres types de shapes (squelette, eau, flare, particules...) n'affichent que leurs propriétés (onglet "All Properties"), sans rendu 3D.
- Inspecter/éditer les matériaux : textures simples, Multi Bitmap (variantes qualité/écosystème/saison), transparence (Blend/Alpha Test/Opacité), couleur diffuse, overrides de couleur visuels.
- Intégrer le pipeline Panoply (recoloration peau/couleur utilisateur/cheveux/yeux) en lecture seule sur le rendu.
- Synchroniser les textures modifiées sur disque en direct (détection de fraîcheur, recalcul Panoply à la volée).
- Importer des mesh externes (.obj/.dae/.fbx) via `ImportDialog`, avec un flux d'auto-export watché (`ImportWatcher`) et un flux de résolution de conflit si le shape cible est déjà ouvert.
- Prévisualiser une animation squelettique (Skinning preview) et le vent (WindTreeParams) sur les shapes qui en disposent.
- Gérer un système de "workspace" actif (voir `docs/workspaces.md`), avec synchronisation externe (`docs/workspace_sync.md`).

Point d'entrée : `main(argv=None)` (object_editor.py) instancie `ObjectEditorApp` et appelle `.run` (hérité de `ForgeryApp`) ; le bloc `if __name__ == "__main__"` (object_editor.py) permet de lancer le fichier directement.

## Architecture générale

**Split en cours (voir `project-todos/ryzom-core/forgery-object-editor.md`) :**
`ObjectEditorApp` est progressivement découpée en mixins par thème, sous
`apps/object_editor_mixins/` (pur déplacement de code, aucun changement de
comportement) — `ObjectEditorApp` elle-même en hérite toujours. À ce stade :
`SettingsDialogsMixin` (`settings_dialogs.py`, l'onglet Settings et la barre
du bas), `ReferenceShapesMixin` (`reference_shapes.py`, les 3 shapes de
référence à l'échelle), `MeshImportMixin` (`mesh_import.py`, import/
remplacement de géométrie), `ViewportTransformMixin` (`viewport_transform.py`,
grille/axes, transparence, wireframe, mode de shading, vent, panneau transform, framing caméra,
`_rebuild_geometry`), `ShapeIOMixin` (`shape_io.py`, chargement/sauvegarde,
session, popups liées au shape), `TextureWidgetsMixin` (`texture_widgets.py`,
miniatures/couleurs, éditeur Multi Bitmap, combo texture, copie workspace),
`PanoplyUIMixin` (`panoply_ui.py`, section Panoply globale, fraîcheur/bake)
et `MaterialsMixin` (`materials.py`, application/edition des matériaux,
overlay specular, onglets Textures/Materials) sont faits ; le reste des
méthodes ci-dessous annotées "(object_editor.py)"
vivra ailleurs au fur et à mesure des prochaines étapes -- ces annotations ne
seront remises à jour dans l'ensemble du document qu'une fois le split
terminé, pour éviter une réécriture partielle à chaque étape.

### Classe principale

`class ObjectEditorApp(ForgeryApp)` (object_editor.py) est la seule classe applicative du fichier. Son `__init__` (object_editor.py) :

1. Détermine la racine initiale de l'Explorer depuis les search paths configurés, ou `Path.home` en fallback (object_editor.py).
2. Construit l'arbre de nœuds Panda3D : `_object_pivot` (pivot manipulé par Ctrl+drag) → `model_root` (racine de la géométrie du shape courant, détruite/recréée à chaque chargement/remplacement) — object_editor.py.
3. Initialise l'état des helpers de viewport (grille, axes monde/pivot, transparence) — object_editor.py.
4. Initialise tout l'état "shape courant" à `None`/vide : `shape_file`, `shape_error`, caches de textures, matériaux, sélection Panoply, etc. (object_editor.py).
5. Instancie les composants externes assemblés ici : `OrbitCamera`, `ObjectManipulator`, `NavigationCube` (object_editor.py), puis `ExportDialog`, `ImportDialog`, `SearchPathsDialog`, `WorkspaceSetupDialog`, `ImportWatcher`, `WorkspaceSyncWatcher` (object_editor.py).
6. Enregistre les tâches Panda3D (`taskMgr.add`) pour le vent, la fraîcheur des textures, le temps de preview d'animation et le re-skinning (object_editor.py, 735, 743).
7. Enregistre les commandes contextuelles de l'Explorer pour `.shape`/`.skel`/`.anim` (object_editor.py).
8. Termine par `_restore_session_state` (object_editor.py) qui recharge le dernier dossier/shape de la session précédente — appelé en dernier, une fois tout le reste de l'état initialisé.

### Boucle de mise à jour (par frame)

`draw_panel` (object_editor.py) est le point d'entrée ImGui appelé chaque frame par `ForgeryApp`. Il :
- Dessine les contrôles flottants du viewport (nav cube, panneau de transform, toggles, vent, skinning preview, toggles de shapes de référence) — object_editor.py.
- Dessine/poll les dialogues (`export_dialog`, `import_dialog`, `search_paths_dialog`, `workspace_setup_dialog`) et les file pickers en attente (squelette, animation, éditeur d'image, dossier de sync) — object_editor.py.
- Dessine les popups modales spécifiques à Patina (match de matériaux au remplacement, scan en cours après restauration de session, conflit d'import) et vide la file de statuts en attente de l'`ImportWatcher` — object_editor.py.
- Affiche l'onglet actif (Textures / Materials / All Properties / Settings) — object_editor.py — et la barre du bas (Save/Export/Quit) — object_editor.py.

Trois tâches Panda3D tournent en continu indépendamment du dessin ImGui :
- `_update_wind` (object_editor.py) : anime les vertices d'un shape avec `WindTreeParams`, port de `meshvp_wind_tree.cpp`.
- `_update_skin_preview_time` (object_editor.py) et `_update_skin_preview` (object_editor.py) : avancent le temps d'animation et re-skinnent en direct un `CMeshMRMSkinned`.
- `_update_texture_freshness` (object_editor.py) : revérifie une fois par seconde si des textures (Panoply ou non) ont changé sur disque dans le workspace actif, et force un réaffichage des matériaux si besoin.

## Fonctionnalités principales

### Ouverture / affichage d'un shape

- `_load_shape(item)` (object_editor.py) : parse un `.shape` depuis un `ExplorerItem` (fichier ou entrée de `.bnp`), remplit `_shape_source_path`/`_shape_source_bnp_path`/`_shape_source_name`/`_texture_search_dirs`, puis appelle `_display_shape`.
- `_display_shape(shape_file)` (object_editor.py) : affecte `self.shape_file`, applique la rotation par défaut du shape (`CMeshBase::DefaultRotQuat`) au pivot (object_editor.py), appelle `_rebuild_geometry` puis `_auto_select_multi_bitmap_slot`.
- `_reset_shape_state` (object_editor.py) : réinitialise tout l'état d'édition avant d'afficher un nouveau shape (matériaux, expansions UI, caches de textures...).
- `_rebuild_geometry` (object_editor.py) : cœur du rendu — reconstruit `model_root`, itère `iter_render_passes` (shape_geometry.py, documenté ailleurs) pour construire un `GeomNode` par passe, applique les matériaux (`_apply_material`), construit l'état vent/skin si applicable, recadre la caméra sur la bbox, reconstruit les helpers de viewport et les shapes de référence.
- Explorer : le clic gauche exécute la première commande enregistrée pour l'extension (`.shape` → `_on_load_command`, `.skel`/`.anim` → chargement en tant que squelette/animation de preview de skinning, object_editor.py), enregistrées avec `in_menu=False` donc absentes du menu contextuel. Le menu contextuel ne contient que « Copy file name » et « Copy file path » (globales ; un fichier dans un `.bnp` donne `chemin_bnp @ nom`, un élément par ligne en sélection multiple).

### Rendu 3D et matériaux

- `_apply_material_common` / `_apply_material_texture` / `_apply_material` (object_editor.py) : appliquent respectivement l'état commun (two-sided, depth-write selon les flags CMaterial), la texture+blend+alpha-test, puis l'ensemble complet (y compris l'override de couleur manuel). Constantes de flags `CMaterial` reprises de `material.h` : `_IDRV_MAT_ZWRITE`, `_IDRV_MAT_BLEND`, `_IDRV_MAT_DOUBLE_SIDED`, `_IDRV_MAT_ALPHA_TEST` (object_editor.py).
- Note de correction documentée dans le code : BLEND et ALPHA_TEST sont deux états indépendants côté moteur (`driver_opengl_material.cpp`), c'était auparavant un `if`/`elif` ici qui perdait silencieusement l'alpha test dès que le blend était actif également — corrigé (object_editor.py).
- **Bug réel trouvé et corrigé : alpha test appliqué au mauvais stage sur un matériau multi-texture non-spéculaire.** `_apply_material_texture` n'a toujours regardé que `textures[0]` pour l'alpha test (via `LoadGrayscaleAsAlpha`) — juste pour ce matériau à un seul stage actif, c'est correct. Mais un matériau à 2 stages (ex. `fy_hof_visage.shape` : stage 0 = peau de base, stage 1 = `visage_makeup00.tga`) a son propre `TexEnv` par stage (`Material.tex_envs`, déjà parsé par pynel mais jamais consulté ici) ; si le `TexEnv` du dernier stage a `op_alpha=Replace` sourcé sur `Diffuse` (couleur du vertex, ~1.0 opaque) plutôt que sur `Texture`, l'alpha final du matériau ne dépend **jamais** de la texture — alpha-tester `textures[0]` seul teste une valeur que le vrai moteur n'utilise jamais. Symptôme observé : le visage de Fyros Female entièrement invisible (alors que Fyros Male, même structure de matériau, s'affichait) — pas un bug racial, juste que la zone UV couverte par ce stage tombait sous le seuil 0.5 sur la texture HOF et au-dessus sur la texture HOM, par pure coïncidence de contenu, alors que dans les deux cas le test n'aurait jamais dû s'appliquer. Corrigé par `_material_alpha_from_texture(material)` (object_editor.py) : suit la chaîne de composition alpha stage par stage (`_stage_alpha_sources`, gère `Replace` vs les autres opérateurs qui combinent `arg0`+`arg1`) et ne pose `AlphaTestAttrib` que si l'alpha final remonte réellement à une texture. Ne modélise que l'alpha, pas le RGB (le stage 1 manquant en RGB reste un vrai manque — voir "Seul le slot 0 des textures est rendu" plus bas — mais ça rend juste le rendu incomplet, pas invisible). Concerne le viewer normal autant que l'assembleur de creature (`docs/apps/object_editor.md`'s section Bind/creature, à venir) — pas un bug spécifique à l'un ou l'autre.
- Mode `CMaterial::TShader::Specular` (`_IDRV_MAT_SHADER_SPECULAR = 4`, object_editor.py) : quand `material.shader_type` vaut 4 et qu'un stage 1 existe, `_apply_material_texture` charge cette 2e texture (fichier plat ou `CTextureCube` via `shape_geometry.load_panda_cube_texture()`, qui assemble une cube map Panda3D à partir des 6 faces — l'ordre NeL positive_x/negative_x/positive_y/negative_y/positive_z/negative_z correspond déjà à l'ordre attendu par Panda3D) puis appelle `_update_specular_overlay`. Celui-ci instancie la géométrie (`NodePath.instance_to()`, pas de duplication de vertex — attention, un simple `attach_new_node(node.node())` sous le même parent ne crée PAS une vraie 2e instance chez Panda3D, cf. commentaire dans le code) sur un nœud dessiné en 2e passe additive (`ColorBlendAttrib` one/one, depth test `less_equal`, pas d'écriture de profondeur, bin "transparent"), avec un petit shader GLSL dédié (`_SPECULAR_OVERLAY_VERTEX_SHADER`/`_SPECULAR_OVERLAY_FRAGMENT_SHADER`) qui calcule `specular_map(reflectDir).rgb * diffuse_map(texcoord).a` — un shader est nécessaire ici car le `TexGenAttrib` fixed-function (reflet cube-map) ne fonctionne pas du tout sous le pipeline OpenGL moderne (core profile) utilisé par Panda3D (confirmé empiriquement). Cette passe reste non éclairée par conception (comme la vraie passe spéculaire additive du moteur), donc ce shader ne réimplémente pas l'éclairage ambient/diffuse/lights de la passe de base, qui reste inchangée.
- `_reapply_material` / `_reapply_all_materials` (object_editor.py) : réappliquent un ou tous les matériaux sur les `NodePath` déjà construits, sans reconstruire toute la géométrie — utilisé après édition ou changement Panoply.
- Override de couleur manuel (visualisation, jamais sauvegardé) : `_draw_material_color_button`/`_set_material_override_color` (object_editor.py) — désactive texture/material/light pour montrer une couleur plate par matériau.
- Édition réelle de la couleur diffuse (sauvegardée) pour un matériau sans texture : `_draw_texture_color_button`/`_set_material_diffuse_color` (object_editor.py).
- Vent (`_update_wind`, `_build_wind_state`, `_WindState`) : object_editor.py, 1588-1698 — décodage du canal `PrimaryColor` en poids/branches de phase, exactement comme `wind_tree_vp.glsl`.
- Re-skinning de `CMeshMRMSkinned` (`_SkinState`, `_build_skin_state`, `_update_skin_preview`) : object_editor.py, 1028-1069 — vectorisé numpy, réutilise le squelette/l'animation choisis dans le panneau "Skinning preview".
- Panneau flottant "Skinning preview" (`_draw_bone_preview_controls`, creature_bind.py) : choix squelette/animation (scannés via `search_paths_dialog`), mis en évidence en vert. Priorité aux vraies données réelles (`creature_full_index.creatures_for_shape()` — le shape chargé est retrouvé dans le vrai `.creature` qui l'équipe, via `settings.live_data_path`, voir `live_data.py`/`creature_full_index.py`/`live_data_index_dialog.py`) ; repli sur l'ancienne heuristique par comparaison de noms d'os (`SearchPathsDialog.compatible_for()`/`compatible_animations_for()`) uniquement pour un shape absent de cet index.
- Scène multi-shapes (`self._scene`, modèle `scene.py`, cf. `docs/scene.md`), barre haut-gauche (`_draw_reference_shapes_toggles`, `reference_shapes.py`) :
  - **Temp shape** : le shape chargé depuis l'Explorer est la première colonne de la barre (`_draw_temp_shape_column` : indicateur « shape édité » orange, afficher/masquer, afficher seul). Grisée quand il n'y a pas de temp shape. Un chargement suivant depuis l'Explorer le remplace sur place (entrée `kept=False`).
  - **Shapes de la scène** : colonnes à droite du temp shape (`_draw_scene_entry_column`) avec toutes les options : afficher/masquer, placement origine/pivot (masqué pour un shape bindé sur le PNJ, `_scene_entry_bound_on_creature`), 50 % transparent, afficher seul, retirer. Un shape de la scène en édition garde la transparence du viewport ; son « retirer » le redevient temp shape.
  - **Colonne [+]** : menu (3 shapes de référence, « Add the current shape » qui fait passer le temp shape dans la liste, « <add a .shape file> ») ; dessous, deux icônes Load / Save the scene as... (popups ; le nom est pré-rempli, sans extension ; écraser un fichier demande un second clic).
  - **Shape édité** = celui dont l'icône est orange (`_select_edited_scene_shape`). Les non-édités sont rendus en lecture seule (`_rebuild_reference_shapes`) ou bindés (voir ci-dessous). Un shape modifié non sauvé garde ses modifs en mémoire (`_scene_dirty`) quand on en édite un autre.
  - **Bind** : un seul PNJ partagé ; chaque entrée a son slot / point d'attache (section « Scene shapes » du panneau Bind, `_apply_scene_shapes_to_creature`, reskin par frame dans `_update_assembled_creature_skin`). Le morceau de base du PNJ d'un slot est caché seulement tant que le shape qui le remplace est affiché (eye / solo compris). Le skin panoply du PNJ choisi est conservé au changement de shape (`_creature_forced_skin`).
  - **Slot Multi Bitmap** : le bouton Select de l'onglet Textures enregistre le slot dans l'entrée (`texture_slot`) ; la comparaison « modifié » sérialise le shape avec le slot 0 (`_slot_neutral_dumps`). Un changement de matériau reconstruit la copie bindée du shape édité (`_refresh_bound_edited_shape`, `materials.py`).
  - **Textures** : un shape de la scène est construit avec le dossier de son propre fichier comme dossier de recherche (`_scene_entry_textures`) ; un échec de texture n'est plus mis en cache (`shape_geometry.load_panda_texture`).
  - **Sauvegarde** (`scene_io.py`, `SceneIOMixin`) : seul le shape édité est sauvé en `.shape`. La scène est du JSON dans `<workspace>/scenes/*.scene` avec caméra, panneaux ouverts et positions, lumières, vent, toggles du viewport, PNJ. À la sortie, la scène est sauvée dans son fichier courant, et Patina propose de la recharger au lancement. Un shape modifié par rapport au disque (`_edited_shape_modified`, comparaison des octets `dumps`) fait demander Sauvegarder / Abandonner à la sortie (`request_exit`, fermeture de fenêtre interceptée par `app.py`).
- Helpers de viewport (grille au sol, axes monde/pivot, transparence objet, wireframe, mode de shading) : `_rebuild_viewport_helpers` (object_editor.py), toggles associés (object_editor.py). Transparence (`_object_transparent`/`_apply_object_transparency`, `viewport_transform.py`) indépendante et combinable avec le wireframe et le shading -- `TransparencyAttrib`/`ColorScaleAttrib`, ré-appliquée après chaque `_rebuild_geometry` puisque `model_root` est détruit/recréé à chaque chargement/remplacement de shape. Dessinés par `_draw_viewport_toggles` (object_editor.py).
- **Wireframe à 3 états** (`self._wireframe_mode`, `"off"`/`"overlay"`/`"pure"`, `_apply_object_wireframe`/`_cycle_object_wireframe`/`_set_object_wireframe_mode`, `viewport_transform.py`, project-todos/forgery/`wireframe_cycle_states.md` -- remplace l'ancien booléen on/off) : `"off"` aucune surcharge ; `"overlay"` (ancien comportement) `set_render_mode_filled_wireframe((0, 0, 0, 1), 1)` -- arêtes noires par-dessus le rendu texturé/ombré normal, ne le remplace jamais (`object_editor__wireframe_overlay.md`) ; `"pure"` (nouveau) `set_render_mode_wireframe(1)` + `set_texture_off(1)` -- filaire seul, sans texture ni remplissage. Même bouton/icône dans les 3 états (`ICON_FA_DRAW_POLYGON`, actif dès que l'état n'est pas `"off"`), clic gauche cycle, clic droit ouvre un popup listant les 3 états pour y sauter directement -- même convention générale que le bouton de shading ci-dessous. Ré-appliqué après chaque `_rebuild_geometry` comme la transparence.
- **Bouton cyclique de mode de shading** (`self._shading_mode`, `"shading"`/`"constant"`/`"unshaded"`, `_apply_shading_mode`/`_cycle_shading_mode`/`_set_shading_mode`, `viewport_transform.py`) : `"shading"` (défaut) n'applique aucune surcharge, hérite normalement de l'ambiant + `self.sun_light_np` comme le reste de la scène ; `"constant"` coupe uniquement `self.sun_light_np` sur `model_root` (`set_light_off(light, priority)`, la forme à une seule lumière, pas la forme "toutes lumières") -- l'ambiant globale reste active, donnant un rendu plat sans ombre/relief directionnel mais toujours texturé ; `"unshaded"` coupe toute lumière (`set_light_off(1)`) et toute texture (`set_texture_off(1)`) et peint `self._unshaded_color` en couleur unie sur tout le modèle (`set_color(..., 1)`). Convention générale pour tout bouton à cycle dans Forgery : clic gauche = `_cycle_shading_mode()` (état suivant) ; clic droit = popup (`imgui.begin_popup_context_item`) listant les 3 états pour y sauter directement. En mode `"unshaded"`, une pastille de couleur (`imgui.color_edit3`, flag `no_inputs`) apparaît à côté du bouton pour choisir `self._unshaded_color` (non persisté, blanc par défaut). **Intensité ambiante au maximum en `"constant"`** : `_transition_shading_mode()` (appelée par `_cycle_shading_mode()`/`_set_shading_mode()`, jamais par `_apply_shading_mode()` elle-même -- qui ne fait que ré-appliquer l'état courant après `_rebuild_geometry`, sans re-déclencher la sauvegarde) sauvegarde `self._ambient_light_intensity` dans `self._saved_ambient_light_intensity` et la monte à `_LIGHT_INTENSITY_MAX` en entrant dans `"constant"`, la restaure en le quittant vers `"shading"` ou `"unshaded"`. Indépendant de la transparence/du wireframe, combinable avec les deux. Ré-appliqué après chaque `_rebuild_geometry` comme les deux autres.
- Couleur de fond de la viewport (`_draw_background_color_bar`, `viewport_transform.py`) : barre verticale flottante juste au-dessus de `_draw_viewport_toggles`, même position x/même mécanisme d'auto-mesure. 5 pastilles (`self._viewport_bg_colors`, object_editor.py) : noir, gris (`(0.41, 0.41, 0.41)`, couleur de fond par défaut de Panda3D), vert écran, et 2 emplacements libres. Clic gauche applique la couleur (`self.setBackgroundColor`, `_set_viewport_background_color`) ; clic droit sur un des 2 emplacements libres ouvre un color picker (`imgui.color_edit3`) pour le recolorer. Aucune couleur n'est forcée au démarrage — l'app garde la couleur de fond par défaut du moteur tant que l'utilisateur n'a pas cliqué une pastille.
- Panneau Position/Rotation/Scale (`_draw_transform_panel` et méthodes associées, object_editor.py) : verrouillage par axe et par "pivot" (édite `model_root` local au lieu de `_object_pivot`), reset par ligne ou global (bouton Home du nav cube via `reset_object_transform`, object_editor.py). Champs X/Y/Z en `imgui.drag_float` (`_TRANSFORM_DRAG_PARAMS`, object_editor.py) — glisser pour ajuster, double-clic/Ctrl+clic pour taper une valeur exacte. Ligne Rotation uniquement : bouton « Orbit around Y » à droite (`viewport_transform.py`), bascule `orbit_camera.y_up` (voir `docs/camera.md`, navcube incluse) et mémorise `orbit_y_up` dans les settings, appliquée immédiatement ; la ligne Position garde un `imgui.dummy` à la même place pour aligner les boutons de reset. Ligne Scale uniquement : icône de lien à bascule (`self._scale_axes_linked`, object_editor.py) — actif, éditer un axe X/Y/Z impose sa valeur aux deux autres axes non verrouillés individuellement (`_set_transform_axis`, viewport_transform.py) ; activer le lien seul ne change rien tant qu'aucun axe n'est ensuite édité. État transitoire, jamais persisté (comme les verrous d'axe). Le Ctrl+drag du gizmo 3D lui-même (`camera.py::ObjectManipulator._scale()`) est déjà uniforme par nature, indépendamment de ce lien.
- **Verrou de pivot : bake dans les sommets, pas dans le pivot** (`_bake_locked_edit_into_vertices`, `_bake_transform_into_shape`, shape_io.py) : le fichier `.shape` ne stocke qu'une seule position/rotation/scale par shape (`base.default_pos`/`default_rot_quat`/`default_scale`), sans notion séparée de "pivot" — `_bake_transform_into_shape` ne lit donc que `_object_pivot`, jamais `model_root`, pour ces champs, si bien que le pivot n'est jamais modifié par une édition verrouillée. À la sauvegarde, l'offset local courant de `model_root` (l'édition verrouillée) est appliqué directement aux sommets du mesh (`geom.vertex_buffer.channels["Position"]`/`"Normal"]`, translation + rotation + scale autour de l'origine locale, `bbox` recalculée), puis `model_root` est remis à l'identité — uniquement pour un `CMesh` classique (`MRM`/`MRMSkinned`/`MultiLod` : géométrie non éditable par pynel, le bouton de verrou de pivot est grisé pour ces types). Le binding de skin (`Weight`/`PaletteSkin`) n'est pas affecté par ce bake, seule la position de repos des sommets change — un pivot verrouillé reste donc éditable sur un `CMesh` skinné, contrairement au reste du panneau (qui édite `base.default_*`, sans effet en jeu pour un skinné, `transform.cpp:946`).

### Édition des matériaux — Textures / Materials tabs

- `_draw_textures_tab` (object_editor.py) : section Panoply globale, puis liste des matériaux "simple bitmap" (`_draw_simple_material_row`, object_editor.py), puis l'éditeur Multi Bitmap.
- Ligne "Specular" éditable (`_draw_simple_material_row` et, pour le Multi Bitmap, la boucle par-matériau de `_draw_multi_bitmap_editor`, object_editor.py) : n'apparaît que si `material.shader_type == 4` et qu'un stage 1 existe — mêmes contrôles qu'une ligne de texture normale (aperçu avec badge "S", combo, parcourir, copier). `_set_specular_material_texture`/le closure `_set_specular_slot` (selon Simple/Multi) appliquent le nom choisi aux 6 faces à la fois si le stage 1 est une `CTextureCube` (le contenu réel duplique toujours le même fichier sur les 6 faces).
- `_draw_texture_name_combo` (object_editor.py) : première entrée toujours "(none)" — seul moyen de vider un emplacement de texture directement depuis ce combo (Parcourir ne permet que de choisir un vrai fichier, jamais de vider).
- `_draw_materials_tab` (object_editor.py) : une ligne par matériau avec bouton couleur/texture, combo compact Single/Multi sans label (`_draw_material_kind_selector`, `##bitmap-kind`, remplace l'ancien badge texte + boutons de conversion séparés — Single→Multi toujours possible, Multi→Single seulement si sans perte, mêmes contraintes qu'avant), combo compact Render mode sans label (`_draw_material_render_mode_section`, `##render-mode` — voir `_SHADER_MODE_OPTIONS` : Normal/Specular cliquables, LightMap listé grisé car réellement utilisé par des shapes mais pas encore implémenté, UserColor/PerPixelLighting/Water absents car jamais utilisés dans `ryzom-data`), flèche d'expansion. En mode déplié : case Double-sided (déplacée hors de la ligne compacte), Blend (avec presets Alpha/Additive), Alpha Test (seuil), Opacité (alpha diffuse — masqué si ni Blend ni Alpha Test actif, ces réglages ne sont plus regroupés sous un intitulé "Transparency" repliable, ce sont des items plats directement visibles), puis les sections repliables Texture filtering et Texture offset/tiling/rotation.
- Section dépliable "Texture filtering" (`_draw_material_texture_filtering_section`, object_editor.py) : Wrap S/T, Mag/Min Filter et la case "grayscale = alpha mask" du slot 0 (`Texture.wrap_s`/`wrap_t`/`mag_filter`/`min_filter`/`load_grayscale_as_alpha`, voir `pynel`). Toute édition vide `self._texture_cache` avant de réappliquer le matériau (`load_panda_texture()` ne relit ces réglages qu'au premier décodage d'un nom donné, pas sur un cache hit). Un import frais (sans vraie valeur de `wrap_s`/`wrap_t`) retombe sur l'heuristique existante `_uvs_need_repeat()` jusqu'à ce que l'utilisateur choisisse explicitement une valeur.
- Section dépliable "Texture offset/tiling/rotation" (`_draw_material_texture_transform_section`, object_editor.py) : plus de case à cocher "activer" (retirée, jugée sans utilité réelle — les sliders sont toujours visibles et affectent directement `Material.flags` dès qu'une vraie valeur est modifiée). Édite `Material.tex_user_mat[0]` via `decompose_uv_matrix`/`compose_uv_matrix` (shape_geometry.py), qui traduisent la matrice générique NeL en (offset U/V, échelle U/V, rotation) en supposant l'absence de cisaillement — vrai pour tout usage réel connu (rollout UV Offset/Tiling/Angle de 3dsMax). Reflété dans le viewport 3D via `NodePath.set_tex_transform()` (`_apply_material_texture`, object_editor.py) et `shape_geometry.py`'s `uv_matrix_to_panda_mat4()` — Offset U/V, l'inversion de l'axe V et le sens de la Rotation sont confirmés corrects par test contre le vrai client. Scale U/V et Rotation sont mutuellement exclusifs dans l'UI (grisés tant que l'autre n'est pas à sa valeur neutre) : leur combinaison produit un artefact de répétition GPU (voir `docs/material_options.md`'s "Matrice de texture exportée"), et n'est utilisée par aucun shape réel du jeu (0/2600 shapes scannés dans `ryzom_live/data`).
- Section dépliable "Smoothing" (`_draw_material_smoothing_section`, materials.py) : case "Smooth normals" + slider d'angle 0-180° + bouton "Apply", lisent/écrivent `Material.smoothing_angle` (champ natif `.shape`, sentinelle `-1.0` = jamais réglé — voir `docs/material_options.md`'s "Lissage des normales"). Bouger le slider seul ne change rien à l'affichage : le recalcul (`smooth_normals_per_material`/`_bake_smoothed_normals_into_shape`, shape_geometry.py/shape_io.py) ne se déclenche qu'au clic Apply, à la sauvegarde, ou à l'ouverture suivante du fichier — toujours reparti d'un snapshot pristine de la géométrie capturé au chargement (`_display_shape`), jamais du buffer déjà baké, pour que remonter/redescendre l'angle plusieurs fois avant de sauvegarder reste réversible. `_apply_smoothed_normals`/le rafraîchissement post-Save utilisent `_rebuild_geometry_preserving_camera` (pas `_rebuild_geometry` directement) pour ne pas recentrer la caméra à chaque clic. Portée actuelle : `CMesh` uniquement (un seul `VertexBuffer` partagé par tous les `rdr_pass`) -- `CMeshMRM`/`CMeshMultiLod`/`CMeshMRMSkinned` (plusieurs LODs/geomorphs partageant un buffer) pas encore supportés.
- Conversions de type de matériau : `_convert_to_multi_bitmap` (texture simple → `CTextureMultiFile` à un seul slot rempli), `_convert_multi_bitmap_to_simple` (seul le slot 0/Low Quality est rempli), `_convert_multi_bitmap_to_color` (aucun slot rempli) — object_editor.py.
- Indices de bulles d'aide contextuelles tirées de `material_docs.py`/`docs/material_options.md`, affichées dans la barre de statut au survol (`_doc_hint_if_hovered`, object_editor.py ; mécanisme similaire pour le Multi Bitmap, object_editor.py).

### Onglet Geometry

Onglet `_draw_geometry_tab` (`geometry_ui.py`, `GeometryUIMixin`, icône `ICON_FA_CUBE`, 3e position
après Materials, avant All Properties) : statut de skinning du shape chargé, et, pour un `CMesh`
classique uniquement, les contrôles pour l'activer/désactiver, l'effacer, ou en importer un nouveau.

- **Statut** (tout type de shape) : "Skinning: Yes/No" en tête. Si Yes : nombre d'os utilisés,
  nombre de sommets réellement pondérés vs total (`_skinning_summary`), et le type de mesh réel
  (`self.shape_file.type_name`). Chaque type stocke ses poids différemment : un `Mesh`/`MeshMRM`
  via le canal `Weight` du `VertexBuffer`/la liste `skin_weights`, un `MeshMRMSkinned` via
  `packed_vertices[i].weights` (quantifiés en uint8, non-zéro = pondéré).
- **Case "Skinned"** (`CMesh` uniquement) : reflète directement `geom.skinned` — cocher/décocher
  la modifie immédiatement en mémoire, persistant au prochain Save, sans confirmation (réservée à
  [Clear Skinning] ci-dessous, qui efface des données). Grisée avec infobulle tant qu'aucune vraie
  donnée de skin n'existe (`bones_name` vide ou canaux `Weight`/`PaletteSkin` absents), pour ne
  jamais produire un fichier avec `skinned=True` sans poids réels derrière. `_draw_transform_panel`
  (viewport_transform.py) lit déjà `_is_shape_skinned` en direct pour geler la transform globale
  d'un shape skinné — aucun câblage supplémentaire nécessaire.
- **[Clear Skinning]** (`_clear_skinning`, actif seulement si le `CMesh` a des données de skin) :
  popup de confirmation (`_draw_clear_skinning_popup`, boutons "Clear"/"Cancel", mêmes couleurs
  que les autres popups de confirmation de Patina — vert = action qui procède, rose = annuler).
  Une fois confirmé : vide `bones_name`, retire les canaux `Weight`/`PaletteSkin`, fusionne tous
  les `matrix_blocks` existants en un seul (plus besoin de la subdivision par groupe d'os une fois
  non skinné), `skinned=False`. Les positions de sommets ne sont pas touchées.
- **[Import rig]** (`_import_rig`, `CMesh` uniquement) : sélecteur de fichier natif filtré
  `.dae`/`.fbx` (`portable_file_dialogs`, pollé par `_poll_import_rig_dialog` comme le Skinning
  preview's "load a .skel/.anim"). `shape_import.import_rig_bone_weights(path)` parse le fichier
  via assimp-py et ne retourne QUE les poids par sommet (pas sa géométrie, qui reste celle du
  shape déjà chargé) — erreur explicite si le fichier n'a aucun os. Le nombre de sommets doit
  correspondre EXACTEMENT à celui du shape chargé, sinon erreur explicite, aucun import partiel.
  Réutilise `shape_import._normalize_skin_weights`/`_build_skinned_matrix_blocks` : les
  `rdr_passes` de tous les `matrix_blocks` existants sont aplatis en un seul `pass_indices` avant
  l'appel, pour couvrir aussi bien un mesh jamais skinné qu'un remplacement de skin existant.
  Les sommets dupliqués qu'un skin multi-blocs peut nécessiter (un sommet utilisé dans plus d'un
  bloc, `extra_vertex_sources`) sont répercutés sur `Position`/`Normal`/`TexCoord0`. Écrase le
  skin existant s'il y en avait un, en construit un nouveau sinon ; `skinned=True` dans les deux
  cas.

### Multi Bitmap

- `_MULTI_BITMAP_SLOT_LABELS` (object_editor.py) : mapping index de slot → (qualité, écosystème, saison), les trois conventions Georges/moteur connues (elles ne sont pas mutuellement exclusives, toutes sont affichées).
- `_multi_bitmap_entries` (object_editor.py) : liste chaque matériau dont le slot 0 est un `CTextureMultiFile` — seul le slot 0 est actuellement rendu (`_apply_material` ne regarde que `textures[0]`).
- `_auto_select_multi_bitmap_slot` (object_editor.py) : si l'index sélectionné stocké dans le shape ne résout à rien pour aucun matériau (cas fréquent, ex. `fo_carnitree.shape`), bascule automatiquement sur le premier slot rempli — le vrai client choisit dynamiquement selon qualité/écosystème/saison, il n'y a donc pas de "bon" fallback unique.
- `_select_multi_bitmap_slot(entries, index)` (object_editor.py) : bascule tous les matériaux Multi Bitmap du shape sur le même index en une fois (un choix d'apparence global, pas par matériau). Synchronise aussi le stage 1 (mode Specular) quand il existe : en contenu réel, une `CTextureCube` de stage 1 a ses 6 faces elles-mêmes en `CTextureMultiFile`, suivant le même choix d'index que le stage 0 (ex. nospec/spec_base/spec_luxe) — sans cette synchro, changer de variante ne mettait à jour que la diffuse et la cubemap spéculaire restait bloquée sur l'index d'origine du fichier (souvent `nospec`, donc aucun reflet visible quelle que soit la variante affichée). Bug réel trouvé et corrigé.
- `_draw_multi_bitmap_editor` (object_editor.py) : une ligne par slot (bouton Select, chevron d'expansion, libellé, aperçu du slot 0/représentatif) ; en mode déplié, une ligne par matériau avec combo de texture, bouton parcourir, bouton copier vers le workspace.

### Intégration Panoply

- `_draw_global_panoply_section` (object_editor.py) : sélection globale par axe (skin/user/hair/eyes), affichée en haut des onglets Textures et Materials. Le rendu de la sélection est un pur override — ne modifie jamais les données du shape (`texture.file_name` reste inchangé). Règle particulière : le premier clic sur une sélection vide pré-remplit aussi les autres axes disponibles avec leur première valeur, car aucun fichier réel n'existe pour un seul axe isolé (ex. `..._FY.tga` n'existe pas, seul `..._FY_U1.tga` existe) — et ce même pré-remplissage se déclenche aussi **automatiquement, une seule fois par shape**, dès que de vraies variantes sont détectées (`_panoply_selection_defaulted`, pas juste "sélection vide" — sinon un clic sur "skin" qui vide délibérément la sélection pour revenir à la texture de base du shape se re-remplirait tout seul à l'image suivante) ; sans ça, un shape fraîchement chargé avec de vraies variantes restait blanc tant que l'utilisateur ne cliquait pas lui-même un bouton. Affiche à côté de "Panoply:" un bouton engrenage (`_copy_panoply_cfg_to_workspace`, voir plus bas) tant qu'aucun `panoply.cfg` n'existe dans le workspace actif, remplacé par un bouton crayon une fois qu'il existe (lance l'éditeur texte configuré dans Settings > Tools, `settings.text_editor_path`, désactivé tant qu'aucun n'est configuré) ; puis un bouton feu (`_bake_panoply_real_all`) qui bake **toutes** les textures du shape ayant au moins un masque résolu — pendant que le bouton feu par-texture (voir `_draw_panoply_masks_for` ci-dessous) reste disponible pour bake une seule texture.
- `_resolve_panoply_texture_name` / `_panoply_dims_for` / `_resolve_panoply_refs` (object_editor.py) : résolvent le nom de texture réellement chargé compte tenu de la sélection Panoply courante, sans jamais toucher au disque. `_panoply_dims_for` complète aussi les axes de couleur jamais choisis (`user`/`hair`/`eyes`, jamais `skin`) avec la première variante listée par `panoply_files.txt` pour cette texture : avec `live_data` seul, il n'existe que des variantes cuites (`..._fy_u1.dds`), jamais la texture de base, et la section Panoply n'auto-défaut que quand elle est dessinée.
- `_ensure_live_panoply_texture` (object_editor.py) : si le fichier "baked" attendu est manquant/périmé (`panoply_live.is_baked_stale`), recolore la texture de base en mémoire (`panoply_colorize`, paramètres `panoply_config`) et l'insère directement dans `_texture_cache` sous le nom résolu — tout appelant de `load_panda_texture` la récupère alors de façon transparente. **Approximation rapide** (voir `docs/panoply_maker.md`) — pour un bake réel, voir `_bake_panoply_real` ci-dessous.
- Masques Panoply : `_draw_panoply_masks_for` (object_editor.py) affiche les vignettes des masques déjà présents pour un texture donné, et `_create_panoply_mask` (object_editor.py) permet de créer un masque noir (poids nul) vide directement dans `masks/` du workspace actif pour un axe manquant. Affiche aussi le bouton "Bake real Panoply variants" (icône feu) quand au moins un masque est résolu.
- `_bake_panoply_real` (object_editor.py) : bake **réel** d'une texture, port exact `panoply_maker.cpp` (`panoply_bake.py`, voir `docs/panoply_bake.md`) — distinct de l'approximation live ci-dessus. Résout la race depuis le nom de la texture (`panoply_config.RACE_PREFIX_TO_TABLE`), construit les axes candidats (`panoply_bake.axes_for_source`), résout chaque masque via `search_paths_dialog.find_texture` (uniquement des fichiers réels sur disque, `FoundEntry.fs_path` — un fichier vivant seulement dans un `.bnp` ne peut pas être baked depuis ici), puis écrit chaque variante dans `tex/` et le `.hlsinfo`/`panoply_files.txt`/`characters.hlsbank` mis à jour dans `build/` du workspace actif via `panoply_bake.bake_and_write` (sources de départ : `characters.hlsbank`/`panoply_files.txt` réels sous `<ryzom-data>/final_bnps/characters_maps_hr/`, jamais écrasés — voir `docs/panoply_bake.md`). Ne fait plus aucune vérification `ryzom-data`/workspace lui-même — tourne sur le thread de fond de `_start_panoply_bake` (ci-dessous), où ni imgui ni `request_settings_attention` ne sont utilisables ; ces checks vivent désormais dans `_start_panoply_bake`, sur le thread principal, avant même le lancement du thread. Accepte un `on_variant` optionnel, transmis tel quel à `panoply_bake.bake_and_write`.
- `_bake_panoply_real_all` (object_editor.py) : construit la liste des textures du shape ayant au moins un masque résolu (`_panoply_texture_has_mask`, même vérification que `_draw_panoply_masks_for`) et appelle `_start_panoply_bake` — bouton feu à côté du gear/crayon dans `_draw_global_panoply_section`, complète le bouton feu par-texture (qui appelle aussi `_start_panoply_bake`, avec une liste à un seul élément).
- `_start_panoply_bake(texture_names)` / `_run_panoply_bake` / `_update_bake_progress_bar` (`object_editor_mixins/panoply_ui.py`) : le bake tourne sur un thread `threading.Thread` dédié (`daemon=True`) — un bake est lent (~1s/variante, vu lors de la cross-validation) et bloquerait toute l'UI sur le thread principal sinon. `_start_panoply_bake` fait les vérifications workspace actif/`ryzom-data` (imgui-safe, thread principal uniquement) puis initialise `self._bake_progress` (dict : `texture_index`/`texture_total`/`texture_name`/`variant_suffix`/`variant_index`/`variant_total`/`done`/`error`) et lance le thread ; refuse de démarrer un second bake tant qu'un autre tourne (`done` pas encore `True`). `_run_panoply_bake` (sur le thread) boucle `_bake_panoply_real` sur chaque texture, avec un callback `on_variant` qui met à jour `self._bake_progress` en place (écritures de champs simples, sûres sous le GIL, pas de verrou) — ne touche jamais à imgui. `_update_bake_progress_bar` (thread principal, appelé chaque frame depuis `draw_panel`) lit `self._bake_progress` en lecture seule et le reporte à la barre de statut (`sysinfo.report_task`, libellé « Baking Panoply: <texture> (i/n) », fraction = position dans les textures + fraction de variante de la texture courante) ; une fois `done`, `clear_task` et remise de `self._bake_progress` à `None`. Plus de popup modale : l'app reste utilisable pendant le bake.

### Settings-attention (mécanisme générique)

`ForgeryApp` (`app.py`, base partagée à toutes les apps Forgery) expose
`request_settings_attention(section, field_key, duration=3.0)` : au lieu de désactiver un
bouton avec un tooltip ou d'ouvrir une popup modale quand une action est bloquée par un
réglage manquant, saute vers l'onglet Settings, déplie la bonne section et fait clignoter
le champ concerné (bordure orange pulsée). Consommé par trois helpers, câblés dans le tab
Settings d'`object_editor.py` : `_consume_settings_tab_flags()` (force l'onglet
sélectionné), `_consume_settings_section_open(section)` (force le `collapsing_header`
déplié, appelé juste avant), `_begin_attention_flash(field_key)`/`_end_attention_flash()`
(entoure le champ ciblé). Utilisé par : bouton "Edit" texture (`image_editor_path`,
`_draw_texture_edit_button`), bouton "Edit" `panoply.cfg` (`text_editor_path`,
`_draw_global_panoply_section`), bake réel (`ryzom-data`, `_bake_panoply_real`).
- **Section "Ryzom Paths" (`ryzom_forgery/ryzom_paths_section.py`)** : Settings > Ryzom Paths, regroupe sous un header unique 3 réglages génériques de toute la suite Forgery (pas propres à Patina) -- réutilisable tel quel par n'importe quelle app (voir `docs/apps/landscape_editor.md`'s "Onglets" pour Atyscape) :
  - `RepositoryPathsDialog` (`ryzom_forgery/repository_paths_dialog.py`, extrait de `settings_dialogs.py`) : un sélecteur de dossier par dépôt (`pynel.repository_paths.REPOSITORIES` -- ryzom-core/ryzom-data/ryzom-private-data/ryzom-docker), même motif que `workspace_setup_dialog`/`_draw_workspace_sync_settings`. Bouton Clone (icône téléchargement) à côté de chaque dépôt — ouvre un sélecteur de dossier parent, puis clone via `pynel.repository_paths.clone_repo()`. Désactivé si le dépôt est déjà configuré et que le dossier existe (tooltip explicite). Persisté par pynel (`repository_paths.json`), partagé avec tout autre outil basé sur pynel — voir `docs/repository_paths.md` de pynel.
  - `LiveDataSetupDialog`/`LiveDataIndexDialog` (`live_data_setup_dialog.py`/`live_data_index_dialog.py`) : `settings.live_data_path` -- le dossier "data" d'une install Ryzom Live réelle (`creature.packed_sheets` etc), auto-détecté via `ryzom.ini` (`live_data.py`, popup bloquante seulement si la détection échoue -- popup Patina-only, câblée dans `draw_ui()`, pas dans `RyzomPathsSection`). Alimente `creature_full_index.py` (index réel shape → créature/skel/animset, sha1-invalidé, reconstruit par `LiveDataIndexDialog` en fond avec popup + barre de progression) utilisé par le panneau "Skinning preview" ci-dessus (Patina uniquement). Bouton refresh (icône 🔄) à côté du chemin pour forcer une reconstruction sans attendre un changement de sha1.
  - `RyzomToolsSetupDialog` (`ryzom_forgery/ryzom_tools_setup_dialog.py`) : `settings.ryzom_tools_path`, dossier contenant les exécutables natifs du pipeline Ryzom (`zone_welder`, etc.) -- consommé par Atyscape uniquement aujourd'hui, mais éditable dans les deux apps par cohérence avec les 2 réglages ci-dessus.

  Patina et Atyscape sont deux apps indépendantes à publics disjoints (graphistes vs level designers) : un utilisateur de l'une ne doit jamais avoir à ouvrir l'autre pour configurer un réglage dont lui seul a besoin -- d'où l'extraction de ces 3 réglages hors du mixin `settings_dialogs.py` propre à Patina, dans un composant partagé.
- `_copy_panoply_cfg_to_workspace` (object_editor.py) : copie le `panoply.cfg` bundlé (`panoply_config.bundled_cfg_path()`) tel quel vers la racine du workspace actif (`panoply_config.workspace_cfg_path()`) — point de départ éditable ; une fois là, il prime systématiquement sur le bundlé (`panoply_config._resolve_cfg_path()`), pour la preview live comme pour le bake réel. Patina ne demande jamais explicitement à l'utilisateur de choisir/fabriquer un `.cfg` (voir `docs/panoply_config.md`).
- `_on_panoply_cfg_settled` (object_editor.py) : enregistré sur `self.workspace_watch` pour `"panoply.cfg"` (un fichier à la racine du workspace a un seul segment dans son chemin relatif, que `WorkspaceWatcher._dispatch()` traite comme sa propre clé "subdir", même mécanisme que les enregistrements `"tex"`/`"imports"` -- pas besoin d'un sous-dossier dédié). Tourne sur le thread background du watcher : se contente de positionner `self._panoply_cfg_changed = True`. Sans ça, éditer le `panoply.cfg` du workspace pendant que Patina tourne n'aurait **aucun effet visible** : `panoply_config.py` recharge bien son `.cfg` en interne (cache invalidé par mtime), mais ni `_texture_cache` ni `panoply_live.LiveColorizeCache` (dont la clé ne dépend pas des paramètres de couleur, seulement de `base_name`/axes/mtimes des sources) ne savent que quelque chose a changé -- confirmé en lisant `_panoply_freshness_signature`/`LiveColorizeCache.make_key`, aucun des deux ne touche au `.cfg`.
- `_update_texture_freshness` (object_editor.py) consomme ce flag au tick suivant (thread principal, ~1x/seconde) : évince tout `_texture_cache` marqué Panoply (`_panoply_texture_sources`), vide `_panoply_texture_signatures` et appelle `self._live_panoply_cache.clear()` (nouvelle méthode, `panoply_live.py`), puis force le réaffichage complet comme toute autre détection de changement dans cette même fonction.
- `_update_texture_freshness` (object_editor.py) revérifie chaque seconde les combinaisons Panoply en jeu (`_panoply_texture_sources`/`_panoply_texture_signatures`) et les textures simples du workspace, évince du cache et force un réaffichage complet si quelque chose a changé sur disque — c'est la seule mécanique de "reload" de Patina, il n'y a pas de bouton "Reload" manuel (voir `.todo/forgery-object-editor.md`, Phase A Step 5, citée dans le commentaire). Ne concerne que la preview live, pas le bake réel (déclenché à la main via le bouton feu).

### Import de mesh et remplacement de géométrie

- Bouton toolbar Explorer "Import mesh" (`_draw_import_toolbar_button`, object_editor.py) ouvre `ImportDialog`.
- `_on_import_new_shape(mesh, source_path)` (object_editor.py) : construit un nouveau shape `Mesh` à partir d'un mesh importé — seul `CMesh` peut être construit ex nihilo (voir `shape_import.py`).
- `_on_import_replace(mesh, source_path)` (object_editor.py) : remplace la géométrie d'un shape `Mesh` existant. Si le nombre de matériaux importés correspond exactement à l'existant, les indices sont supposés déjà alignés (`_replace_geometry(mesh, index_map=None)`). Sinon, ouvre `_draw_replace_match_popup` (object_editor.py) pour faire correspondre manuellement chaque matériau importé à un matériau existant ou l'ajouter comme nouveau.
- `_replace_geometry(mesh, index_map)` (object_editor.py) : ne touche qu'à `shape_file.value.geom` (vertex buffer, matrix blocks, bbox), laisse les matériaux (et leurs éditions) intacts.
- Watcher d'auto-export (`ImportWatcher`, `docs/import_watcher.md`) branché ici via des callbacks cross-thread :
  - `_is_shape_open_at` (object_editor.py) — lecture pure, appelée depuis le thread de fond.
  - `_on_open_shape_conflict`/`_on_import_status` (object_editor.py) — se contentent de mettre en file `_pending_import_conflict`/`_pending_import_status`, car le vrai travail (imgui/disque) doit se faire sur le thread principal.
  - `_draw_import_conflict_popup` (object_editor.py) — dessinée chaque frame depuis `draw_panel` : si le shape actuellement ouvert dans le viewport est aussi la cible d'un import auto-exporté et qu'il a des changements non sauvegardés en mémoire (`_has_unsaved_changes_at`, object_editor.py, comparaison sérialisation vs. disque), propose 4 choix (Save puis importer / Importer sans sauver / Sauver une copie / Annuler), chacun coloré selon sa "sécurité" vis-à-vis des éditions en cours (object_editor.py).
  - `_reload_shape_value_from_disk` (object_editor.py) : recharge la géométrie/matériaux depuis le fichier réécrit sans réinitialiser l'état d'édition ni re-seeder la rotation du pivot — même approche "perturbation minimale" que `_replace_geometry`.

### Sauvegarde / export

- `_workspace_shape_save_path` (object_editor.py) : la destination de Save est *toujours* `<workspace actif>/shapes/<nom>`, quelle que soit l'origine du shape (y compris depuis un `.bnp`, qui ne permettait pas de sauver avant).
- **Convention couleurs des popups Oui/Non strictement binaires** : lightgreen (`_CONFIRM_YES_COLOR`) pour l'action de confirmation, pink (`_CONFIRM_NO_COLOR`) pour l'annulation, via `_colored_button` — `_draw_load_shape_unsaved_popup` (boutons OK/Cancel), `_draw_replace_match_popup` (Replace/Cancel), `_draw_reopen_shape_popup` (Yes/No), `_draw_save_confirmation_popup` (Overwrite/Cancel). Hors périmètre : `_draw_import_conflict_popup` (4 choix, garde ses couleurs sémantiques orange/pink/vert/jaune) et `_draw_restore_scan_popup` (aucun bouton, se ferme seule).
- `_write_shape`/`_on_save_clicked`/`_draw_save_confirmation_popup` (object_editor.py) : confirmation d'écrasement demandée une seule fois par session (`_save_overwrite_confirmed`). Une sauvegarde redéfinit aussi la baseline de rotation pour Ctrl+Reset (object_editor.py).
- Seuls les types listés dans `_WRITABLE_SHAPE_TYPES = {"Mesh", "MeshMRM", "MeshMRMSkinned", "MeshMultiLod"}` (object_editor.py) affichent le bouton Save/Export — correspond à ce que `pynel.ryzom_shape.save_shape` sait réellement réécrire.
- Export (`_draw_bottom_bar`, settings_dialogs.py) : menu de formats (`EXPORT_FORMATS`, shape_export.py) puis délégation à `self.export_dialog.export(...)` sur l'état en mémoire du shape (éditions incluses), pas une relecture depuis le disque/bnp.
- La barre du bas est découpée en trois sections, chacune avec son libellé gris :
  - **SHAPE** (`SHAPE <nom>`, uniquement pour un type de `_WRITABLE_SHAPE_TYPES`) : Save, Export (rapide vers `<workspace>/exports`, sans prompt, `ExportDialog.quick_export`) et Export as... (dossier + options demandés, `ExportDialog.export`).
  - **FULL SCENE** (affichée seulement si le PNJ assemblé du Bind preview est visible et qu'un PNJ est choisi) : bouton Export grisé sans workspace actif ; export rapide vers `<workspace>/exports` via `ExportDialog.quick_export_assembled_creature` (PNJ assemblé + animation courante du Bind preview + arme éventuelle au point d'attache). Le popup de format ne propose que les formats capables de skin (`dae`/`fbx`/`gltf`/`glb`). Remplace l'ancien bouton « Export PNJ » du panneau Bind.
  - **FULL WORKSPACE** (workspace actif requis) : bouton Export qui ouvre le sélecteur de dossier et écrit le `.bnp` du workspace (`ExportDialog.export_workspace_bnp`). Ce n'est plus un choix du menu de formats.

### Bind preview (créature/PNJ)

Fenêtre flottante "Bind preview" : prévisualise le shape chargé posé sur un PNJ de
référence (8 créatures curées Fyros/Matis/Tryker/Zorai × Homme/Femme,
`ryzom_forgery/creature_ref.py`), soit en remplacement d'un slot du corps (équipement
skinné), soit collé à un point d'attache d'arme (objet rigide).

- **Données** : `creatures_ref.txt` (liste bundlée, surchargeable par workspace) +
  `creatures_ref_cache.json` (pré-généré, distillé depuis `creature`/`item`/
  `sitem.packed_sheets` via `pynel.ryzom_packed_sheets` — coût nul au premier chargement
  pour les 8 créatures bundlées). Un `creatures_ref.txt` de workspace voit son propre
  cache reconstruit en tâche de fond (`_start_bind_cache_rebuild`/
  `_run_bind_cache_rebuild`, object_editor.py) dès qu'il est plus récent que son cache.
- **Auto-détection du slot** : `shape_slot_index.json` (bundlé, nom de shape → slot du
  corps), généré offline depuis le bit `SlotBF` (`SLOTTYPE::TSlotType`) de chaque item.
  Une correction manuelle par workspace (`build/bind_slot_overrides.json`,
  `creature_ref.py`) prime dessus — chargée une fois au démarrage/changement de
  workspace, ré-écrite seulement quand le shape lui-même est sauvé (pas à chaque clic
  dans le combo).
- **Rendu** (`_apply_loaded_shape_to_creature`, object_editor.py) : le shape chargé
  occupe toujours exactement une des 3 places quand un PNJ est affiché — slot skinné
  (override), point d'attache rigide (`creature_ref.WEAPON_ATTACH_POINTS` :
  `box_arme`/`box_arme_gauche`/`Box_bouclier`, les seuls vrais points d'attache
  simple-bone — `CCharacterSheet.BodyToBone` est en fait de la donnée combat, pas de
  l'attache — plus `Bip01 Head`, un vrai nom d'os du squelette pour les chapeaux/coiffes,
  résolu exactement comme les 3 autres), ou "undefined" (position identité de la racine
  du PNJ assemblé). Le combo d'attache affiche un libellé lisible pour chacun
  (`creature_ref.WEAPON_ATTACH_POINT_LABELS` : `box_arme` → "Right Weapon",
  `box_arme_gauche` → "Left Weapon", `Box_bouclier` → "Left Shield", `Bip01 Head` →
  "Hat") au lieu du nom d'os brut, aussi bien pour chaque entrée du combo ouvert que pour
  l'aperçu du combo fermé — la valeur réellement stockée/comparée pour la résolution
  (`self._bind_attach_point`) ne change pas, seul l'affichage change. Le shape
  autonome (`model_root`) est systématiquement caché dès qu'un PNJ est affiché, jamais
  les deux en même temps — invariant réappliqué à la fin de `_rebuild_geometry`
  (viewport_transform.py) lui-même, pas seulement depuis les actions du Bind preview :
  `model_root` est recréé visible par défaut à chaque rebuild (Save, bouton Apply du
  Smoothing, case à cocher Skinned de l'onglet Geometry, remplacement de géométrie via
  Import), donc `_apply_loaded_shape_to_creature` doit être rappelée à chaque fois pour
  le recacher tant qu'un PNJ est affiché.
- **Position/rotation/scale** : `_update_bound_shape_rotation` (tâche par frame) garde
  la copie posée sur le PNJ synchronisée en direct avec les éditions Ctrl+drag/panneau
  Transform du shape principal — **uniquement pour le cas rigide**. Vérifié dans le
  client réel (`transform.cpp:946`, `CTransform::updateWorldMatrixFromFather()`) :
  `Default{Pos,RotQuat,Scale}` d'une instance skinnée n'a aucun effet en jeu, le
  skinning sur le squelette du PNJ détermine seul la position finale des vertices — le
  panneau Transform est donc grisé entièrement pour un shape skinné. `default_pos`/
  `default_scale` (jamais touchés avant, seul `default_rot_quat` l'était) sont
  maintenant chargés/sauvés comme la rotation, pour le cas rigide, confirmé réellement
  utilisé en jeu (`entity_cl.cpp` : appliqués à la création de l'instance, avant que
  `stickObject()` ne la colle sur l'os, rien entre les deux ne les réinitialise).
- **Visualisation** : un 3e jeu d'axes (palette distincte des axes du pivot) dessiné
  exactement sur l'os cible quand un point d'attache est choisi, pour aligner
  visuellement l'origine locale de l'arme (ce qui se colle réellement sur l'os) contre
  la cible. Les axes du pivot eux-mêmes sont reparentés sous l'ancrage fixe (l'os du
  point d'attache, ou le nœud du slot) tant qu'un binding est actif, et suivent chaque
  frame `_object_pivot` seul (jamais `model_root`) — une édition à pivot verrouillé
  (bakée dans les sommets à la sauvegarde, jamais dans `default_pos`/`default_rot_quat`/
  `default_scale`, voir plus haut) ne déplace donc jamais ce gizmo, seule la copie du
  mesh bouge ; une édition à pivot déverrouillé (qui, elle, modifie réellement
  `default_pos`/etc.) continue de le déplacer.
- **Panoply** : choisir un PNJ force la sélection "skin" (race) du shape principal sur
  la race du PNJ (`panoply.RACES[record.race]`), les autres boutons de race grisés tant
  que c'est forcé.

**Niveaux d'animation.** Trois boutons radio (un seul niveau actif, `_bind_anim_level`, grisés sans PNJ choisi) décident de l'animation jouée (`_resolve_bind_animation_name`) :
- **Pose** : le combo Mode ci-dessous (résolution `creature_ref.resolve_animation()`) ;
- **Anim set** : un combo d'anim set (`creature_ref.list_anim_sets()`) puis un combo d'animation de ce set (`creature_ref.anim_set_animations()`, « Idle » présélectionnée si elle existe) ; le fichier `.anim` joué est celui du set choisi ;
- **.anim** : un combo de fichiers `.anim` des search paths scannés (`search_paths_dialog.scanned_animation_names()`) avec un champ de filtre (sous-chaîne, insensible à la casse).
Le niveau Anim set lit la clé `anim_sets` de l'index live : tant qu'il n'a pas été reconstruit, la liste est vide et le panneau affiche un message demandant de cliquer sur le bouton de rafraîchissement à côté du chemin « Ryzom Live data » dans Settings.

**Mode/animation + lecture live.** Un combo "Mode" (niveau Pose ; NORMAL/COMBAT/
SWIM/SIT/MOUNT_NORMAL/REST/DEATH, `creature_ref.ANIM_MODES`) pose le PNJ assemblé sur
l'animation réelle que le jeu jouerait pour ce `MBEHAV::EMode`, résolue via la même
chaîne que `computeAnimSet()` (`creature_ref.resolve_animation()`, cache bundlé
`creatures_anim_cache.json` — voir `nel/tools/pynel/docs/packed_sheets.md` pour le détail
du format `animset_list.packed_sheets`). Un bouton Play/Pause à côté anime réellement la
pose au lieu d'une simple photo à t=0 : chaque pièce du corps skinnée est re-skinnée à
chaque frame (`_update_assembled_creature_skin`, `_SkinState`/`_MrmSkinState` selon que
le shape est un `CMeshMRMSkinned` ou un `CMeshMRM` classiquement skinné — ce dernier
concerne les pièces de visage `*_VISAGE.shape`, qui sinon resteraient figées pendant que
le reste du corps bouge). L'arme au point d'attache suit aussi le mouvement du bras en
direct (repositionnée chaque frame, pas seulement à la construction).

### Copie de textures vers le workspace / édition externe

- `_copy_texture_to_workspace`/`_is_texture_in_workspace`/`_texture_copy_destination` (object_editor.py) : copie opt-in (jamais automatique) d'une texture résolue vers `tex/` (ou `masks/`) du workspace actif.
- `_draw_texture_copy_button` (object_editor.py) : bouton "Copier" tant que la texture n'est pas dans le workspace, devient un bouton "Edit" une fois copiée (`_draw_texture_edit_button`, object_editor.py) qui lance l'éditeur d'image externe configuré (`app_settings.image_editor_path`, réglé depuis Settings → Tools).
- Couleur verte (`_TEXTURE_IN_WORKSPACE_COLOR`) appliquée aux champs texte de référence de texture et bordure de vignette (`_draw_preview_workspace_border`) pour indiquer visuellement qu'un fichier est déjà dans le workspace.

### Workspace actif, watchers, Explorer

- `_on_active_workspace_changed(workspace_dir)` (object_editor.py) : point central qui propage un changement de workspace actif à `search_paths_dialog`, `import_watcher`, `workspace_sync`, `tex_dds_sync`, `workspace_watch`, et reconstruit `explorer.pinned_folders` (une entrée épinglée par sous-dossier de workspace, dont `dds/` depuis le chantier `patina-tex-dds-autoexport`).
- Le watch de `search_paths_dialog` couvre déjà tout le workspace ; `explorer.pinned_folders` (Wexplorer) réutilise ce même watch via `on_workspace_changed = self.explorer.refresh` (object_editor.py) plutôt que d'ouvrir un `Observer` de plus.
- `import_watcher`, `workspace_sync` et `tex_dds_sync` (conversion `tex/` → `dds/`, voir `docs/tex_dds_sync.md`) ne possèdent plus chacun leur propre `Observer` dédié -- ils partagent un unique `self.workspace_watch` (`ryzom_forgery.workspace_watch.WorkspaceWatcher`, voir `docs/workspace_watch.md`), sur lequel chacun enregistre sa callback `handle_settled` pour le(s) sous-dossier(s) qui le concernent (`"imports"`, `"tex"`, et `workspace_sync.SYNCED_SUBDIRS` = `anims`/`shapes`/`skels`/`dds`). Les `Observer` séparés n'apportaient aucun bénéfice réel (voir `docs/workspace_watch.md`), c'était de la duplication organique.
- Réglages Settings → Paths/Tools (`object_editor_mixins/settings_dialogs.py`) : `_draw_workspace_sync_settings` (bouton "Sync now" si pas totalement synchronisé), `_draw_image_editor_settings`, `_draw_text_editor_settings` (même motif — utilisé par le bouton crayon du `panoply.cfg`, voir "Intégration Panoply"), `_draw_ui_font_settings` (nécessite un redémarrage manuel de Patina -- pas de bouton "Restart now" dans l'app, retiré : ne fonctionnait pas lancé via ryztart).

### Session (restauration au démarrage)

- `_save_session_state`/`_restore_session_state` (object_editor.py) : persistent/restaurent le dossier Explorer courant, le `.bnp` ouvert, et le dernier shape chargé (via `settings.py`, best-effort, erreurs juste loggées).
- `_draw_restore_scan_popup` (object_editor.py) : si un shape est restauré avant la fin du scan initial des search paths (démarrage à froid, sans cache), affiche un popup "Scanning assets..." puis vide le cache de textures et réapplique tous les matériaux une fois le scan terminé — évite que les toutes premières résolutions de texture (avant que l'index existe) empoisonnent le cache avec des "introuvable" permanents.

## Utilisation (assemblage des autres modules)

Imports significatifs et où ils sont utilisés dans ce fichier :

| Module | Utilisé pour |
|---|---|
| `ryzom_forgery.app.ForgeryApp` | Classe de base : Explorer, panel, sysinfo, boucle Panda3D/ImGui (héritée par `ObjectEditorApp`). |
| `ryzom_forgery.camera.ObjectManipulator, OrbitCamera` | Manipulation caméra (orbit) et objet (Ctrl+drag) — object_editor.py. |
| `ryzom_forgery.explorer.ExplorerItem` | Reconstruction d'éléments Explorer pour la restauration de session (object_editor.py). |
| `ryzom_forgery.export_dialog.ExportDialog` | Dialogue et logique d'export — instancié object_editor.py, déclenché depuis `_draw_bottom_bar`. |
| `ryzom_forgery.import_dialog.ImportDialog` | Dialogue d'import de mesh — instancié avec callbacks `_on_import_new_shape`/`_on_import_replace` (object_editor.py). |
| `ryzom_forgery.import_watcher.ImportWatcher` | Auto-export `imports/` -> `.shape` ; `handle_settled` enregistrée sur `workspace_watch` pour `"imports"`. |
| `ryzom_forgery.tex_dds_sync.TexDdsSyncWatcher` | Auto-export `tex/` -> `.dds` (avec mipmaps) ; `handle_settled` enregistrée sur `workspace_watch` pour `"tex"`. |
| `ryzom_forgery.workspace_watch.WorkspaceWatcher` | `Observer` unique partagé, dispatch par sous-dossier vers `import_watcher`/`tex_dds_sync`/`workspace_sync`. |
| `ryzom_forgery.material_docs.load_material_docs` | Bulles d'aide contextuelles Multi Bitmap / matériaux (object_editor.py). |
| `ryzom_forgery.navcube.NavigationCube` | Gizmo de navigation/cible (objet vs caméra) — object_editor.py. |
| `ryzom_forgery.panoply`, `panoply_colorize`, `panoply_config`, `panoply_live`, `panoply_texture`, `panoply_bake` | Pipeline Panoply complet, preview live et bake réel (voir section dédiée ci-dessus). |
| `ryzom_forgery.properties.draw_properties` | Onglet "All Properties" (object_editor.py). |
| `ryzom_forgery.search_paths_dialog.SearchPathsDialog` | Résolution de textures/squelettes/animations/panoply à travers les chemins de recherche configurés. |
| `ryzom_forgery.settings` (`app_settings`) | Lecture/écriture des préférences persistantes (dossiers de session, police, éditeur d'image, dossiers de sync). |
| `ryzom_forgery.shape_export.EXPORT_FORMATS` | Liste des formats proposés au bouton Export. |
| `ryzom_forgery.shape_geometry` (`finest_skinned_lod`, `iter_render_passes`, `load_panda_texture`, `resolve_texture_ref`, `rgba_to_color`, `shape_bbox`, `shape_geom`, `solid_color_texture`) | Cœur de la conversion géométrie/texture NeL → Panda3D. |
| `ryzom_forgery.shape_import.texture_search_dirs_for` | Dossiers de recherche de texture additionnels pour un mesh importé. |
| `ryzom_forgery.workspace_setup_dialog.WorkspaceSetupDialog, _truncate_path_to_width` | Gestion du workspace actif ; helper de troncature de chemin réutilisé pour l'affichage des chemins longs (éditeur d'image, dossier de sync). |
| `ryzom_forgery.workspace_sync.WorkspaceSyncWatcher, SYNCED_SUBDIRS` | Miroir `anims`/`shapes`/`skels`/`dds` vers un dossier externe. |
| `ryzom_forgery.workspaces` (`SUBDIRS`, `ensure_structure`, `reveal_in_system_file_manager`) | Structure de dossiers du workspace (dont `dds/`) ; révélation d'un fichier dans le gestionnaire système (vignettes de texture). |
| `pynel.ryzom_animation` | Parsing/évaluation d'animations `.anim` pour la preview de skinning. |
| `pynel.ryzom_shape` | Parsing/écriture des `.shape` (`parse_shape`, `save_shape`), types de données (`Rgba`, `ShapeFile`, `Texture`, `WindTreeParams`, `SkeletonShape`, `MeshMRMSkinned`). |
| `pynel.ryzom_skin.bone_skin_matrices_for_mesh` | Calcul des matrices de skinning par frame pour la preview. |
| `pynel.repository_paths` | Résolution des 4 dépôts Ryzom (ryzom-core/ryzom-data/ryzom-private-data/ryzom-docker), voir "Intégration Panoply" ci-dessus et Settings > Ryzom Paths. |

## Points notables / pièges

- **Pas de suivi "dirty" au sens classique.** Il n'y a aucun flag "shape modifié" maintenu au fil des éditions. La seule détection d'un état "non sauvegardé" est `_has_unsaved_changes_at` (object_editor.py), qui *bake* la transform courante du viewport dans `self.shape_file.value.base` (`_bake_transform_into_shape`, même logique qu'un vrai Save), écrit le résultat dans un fichier `<nom>.shape~` à côté de la cible (laissé sur disque comme backup, jamais un simple buffer mémoire) et compare ces octets à ce qui est réellement sur disque. `_request_load_shape` (appelée par tout chargement de `.shape` — simple clic dans l'Explorer, reprise de session) l'utilise systématiquement avant de remplacer le shape ouvert : si le shape courant vient d'un fichier plat, comparaison directe contre ce fichier ; s'il vient d'un `.bnp`, comparaison contre `_workspace_shape_save_path()` (là où un vrai Save écrirait), et si cette résolution ne donne rien (pas de workspace actif, aucune copie existante), l'état est considéré à risque sans comparaison possible. En cas de détection, `_draw_load_shape_unsaved_popup` bloque le chargement avec un choix OK/Cancel avant de poursuivre. Limite connue et acceptée : le bake systématique fait transiter position/rotation/échelle par les `NodePath` Panda3D (float32), ce qui peut produire un faux positif ("non sauvegardé" alors qu'aucune édition réelle n'a eu lieu) sur un shape dont la transform par défaut n'est pas exactement représentable en float32 — un vrai correctif est repoussé au chantier `forgery-edit-history` (suivi d'édition réel au lieu d'un diff sérialisé). Toujours aucun indicateur visuel permanent ailleurs dans l'UI (pas d'astérisque sur le titre, pas d'avertissement à la fermeture de l'app).
- **Seul le slot 0 des textures est rendu en RGB.** `_multi_bitmap_entries` et `_apply_material_texture` ne considèrent que `material.textures[0]` pour la couleur — un matériau multi-texture (au-delà du slot 0, hors cas spéculaire dédié) n'a aucun support de composition RGB ni d'édition ici (object_editor.py, 2591). Un matériau ainsi rendu incomplet s'affiche donc avec son détail de stage 1+ manquant (ex. `visage_makeup00.tga` jamais appliqué), mais reste visible — l'**alpha**, elle, suit la vraie chaîne de composition (`_material_alpha_from_texture`, voir plus haut), donc ce manque RGB n'entraîne plus une disparition complète du matériau comme avant.
- **Le panneau Multi Bitmap n'affiche/n'édite que jusqu'à `max(len(_MULTI_BITMAP_SLOT_LABELS), ...)` slots** — au-delà de 8 slots labellisés, un slot supplémentaire réel resterait affiché mais avec un libellé numérique brut (`_multi_bitmap_slot_label`, object_editor.py).
- **La sélection Panoply est un pur override de rendu, jamais persistée dans le shape ni dans les settings** — elle est réinitialisée à chaque `_reset_shape_state` (object_editor.py) ; changer de shape perd donc le choix de teinte/couleur.
- **Pas de bouton "Reload" manuel pour les textures** — remplacé entièrement par la détection automatique de fraîcheur (`_update_texture_freshness`, ~1×/s), une décision de design explicitement documentée en commentaire renvoyant à `.todo/forgery-object-editor.md` (Phase A Step 5).
- **Deux caches de recentrage de rotation (`_object_pivot_base_quat`)** : recalculé au chargement du shape (`_display_shape`) *et* à chaque sauvegarde (`_write_shape`) — un Ctrl+drag après Save ne revient donc plus à l'orientation d'origine du fichier via Ctrl+Reset, mais à l'orientation au moment du dernier Save.
- **`_replace_geometry` ne re-seed jamais le pivot** contrairement à `_display_shape` — un choix délibéré documenté en commentaire (object_editor.py) pour préserver la manipulation manuelle de l'utilisateur lors d'un remplacement de géométrie (import "Replace" ou auto-export watché).
- **Comportement `if`/`elif` corrigé pour Blend vs Alpha Test** — signalé en commentaire comme un bug historique (les deux flags sont indépendants côté moteur), désormais deux `if` distincts (object_editor.py). Bon exemple de dette technique déjà résolue mais dont la trace reste dans les commentaires.
- **`_draw_replace_match_popup` ne peut pas être ouverte depuis l'intérieur du popup `ImportDialog` lui-même** — `imgui.open_popup` imbriqué échoue silencieusement dans ImGui ; contournement documenté : l'ouverture est différée d'une frame, faite depuis le niveau racine de `draw_panel` (object_editor.py).
- **Deux flux de rechargement distincts pour un import mesh** : "nouveau shape" (`_on_import_new_shape`, ne fonctionne que pour créer un `Mesh` neuf) et "remplacement" (`_on_import_replace`, uniquement si le shape courant est déjà de type `Mesh` — un `MeshMRM`/`MeshMultiLod` refuse le remplacement de géométrie avec un message d'erreur, object_editor.py).
- **`_texture_cache`/`_panoply_texture_sources`/`_panoply_texture_signatures` sont keyés uniquement par nom de texture**, pas par shape — commentaire explicite (object_editor.py) sur le risque qu'un même nom résolve différemment selon les `_texture_search_dirs` de deux shapes distincts ; c'est pourquoi ces caches sont entièrement vidés à chaque `_reset_shape_state`.
- **Impression console de debug systématique** à chaque reconstruction de géométrie (`print(f"[object_editor] pass {pass_count}: ...")`, object_editor.py) — bruit non conditionnel, présent en usage normal, pas seulement en debug.
- **Le vent et le skinning sont mutuellement exclusifs par construction du moteur** : un commentaire précise que `CMeshMRMSkinnedGeom` n'a pas du tout de champ `vertex_program`, donc aucune animation de vent n'est possible sur les personnages/créatures skinnés dans NeL (object_editor.py) — ce n'est pas une limitation de Patina mais du format lui-même.
- **Un `CMeshMRM` classique (pas `CMeshMRMSkinned`) peut lui-même être skinné.** Découvert et corrigé : `fy_hof_visage.shape`/`fy_hom_visage.shape` (visage/coiffe) sont des `CMeshMRM` avec `geom.skinned=True` et de vraies données de skin (`bones_name`, `skin_weights`) — un format de skin parallèle, distinct de celui de `CMeshMRMSkinned`, que `_is_shape_skinned(shape_value)` (object_editor.py, remplace toute vérification `isinstance(..., MeshMRMSkinned)` seule) détecte désormais. Le rendu skinné correspondant vit dans `shape_geometry.py`'s `_passes_from_mrm_geom()` (utilise `pynel.ryzom_skin.skin_mesh_mrm_geom()`, nouveau). Avant ce correctif, ces shapes se rendaient toujours "rigides" (position brute non-skinnée), ce qui donnait un visage bien orienté mais à la mauvaise hauteur selon le squelette (race) chargé.
- **Bug pynel réel trouvé et corrigé : `_parse_skin_weight` (ryzom_shape.py) lisait le format `CMesh::CSkinWeight` dans le mauvais ordre.** Le vrai format sur disque (`CMesh::CSkinWeight::serial()`, mesh.cpp:2451) entrelace `MatrixId[i]`/`Weights[i]` par slot (`u32,f32,u32,f32,...`) ; le parser lisait à tort 4×u32 puis 4×f32 d'affilée, décalant tout : un `matrix_id` se retrouvait à contenir le bit pattern brut d'un `Weight` flottant (ex. `1065353216` = `1.0` en IEEE-754), un `IndexError` immédiat dès qu'on essayait réellement d'utiliser `skin_weights` pour skinner (voir point précédent) — jamais détecté avant car rien ne consommait ce champ. Confirmé corrigé : matrix_id max repassé de `1065353216` à `3` (dans les bornes des 4 os), poids cohérents (`((1,0,0,0),(1.0,0.0,0.0,0.0))` = 100% lié à un seul os).
- **Un shape skinné ignore totalement sa propre `DefaultPos`/`DefaultRotQuat`/`DefaultScale` en jeu, y compris la rotation.** Vérifié dans `transform.cpp:946`, `CTransform::updateWorldMatrixFromFather()` : `_WorldMatrix = parentWM * _LocalMatrix` n'est calculé que `if(!isSkinned() && _AncestorSkeletonModel)` — quand `isSkinned()` est vrai, cette fonction ne fait *rien du tout*. Le skinning (`applySkin()`, `mesh_mrm_skin.cpp`) calcule les positions finales des vertices uniquement depuis les matrices d'os du squelette (`computeBoneMatrixes3x4()`, `skeleton_model.h`), aucune donnée d'instance impliquée. Une première "correction" qui appliquait `default_rot_quat` à la copie posée sur un PNJ pour un shape skinné avait donc l'air de marcher (le shape testé avait probablement une rotation identité) mais était en fait fausse — corrigée en excluant totalement le cas skinné du suivi position/rotation/scale (`_update_bound_shape_rotation`, object_editor.py) ; seul le cas rigide (attaché à un point d'attache) suit réellement `_LocalMatrix`, exactement comme le moteur.
