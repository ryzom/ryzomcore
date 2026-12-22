/**
 * \file icons.h
 * \brief The icons of the editor, painted from code in the glossy style of the service dashboard.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.5
 */

/*
 * Copyright (C) 2026 by authors
 *
 * This file is part of RYZOM CORE PIPELINE.
 * RYZOM CORE PIPELINE is free software: you can redistribute it
 * and/or modify it under the terms of the GNU Affero General Public
 * License as published by the Free Software Foundation, either
 * version 3 of the License, or (at your option) any later version.
 *
 * RYZOM CORE PIPELINE is distributed in the hope that it will be
 * useful, but WITHOUT ANY WARRANTY; without even the implied warranty
 * of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public
 * License along with RYZOM CORE PIPELINE. If not, see
 * <http://www.gnu.org/licenses/>.
 */

#ifndef NL_MATERIAL_EDITOR_ICONS_H
#define NL_MATERIAL_EDITOR_ICONS_H

#include <QColor>
#include <QIcon>
#include <QPixmap>

/// Icons are painted at run time, so they scale and need no bitmap sets: a glossy fill, an inner
/// highlight ring and a dark outer edge, after the 16 pixel Fugue originals.
namespace Icons {

/// The application icon at one size (the .ico of the executable is packed from these).
QPixmap appPixmap(int size);
QIcon app();

QIcon undo();
QIcon redo();
QIcon save();
QIcon saveAll();
QIcon revert();
QIcon frame();
QIcon background();
QIcon lighting();
QIcon folder();

/// A model file, and the same with the mark of unsaved edits or of a failed load.
QIcon model();
QIcon modelDirty();
QIcon modelFailed();
/// A model being opened.
QIcon modelLoading();
/// Play the animations.
QIcon play();

/// File > Open (a folder with a file coming out), File > Close Scene.
QIcon open();
QIcon closeScene();
/// A node of the scene by its kind (NLMTLDOC::TSceneNodeKind): mesh, patch, shape, light, camera,
/// helper, bone, particles, target, XRef, NeL object, plain node, other.
QIcon sceneKind(int kind);
/// The same with the red mark of a problem (a node that gives no shape).
QIcon sceneKindProblem(int kind);
/// An icon with a light of a colour at its lower right corner, a gap around it: the mark of an error or a warning of what it stands
/// for.
QIcon marked(const QIcon &icon, const QColor &colour);
/// A primitive of a node of an import.
QIcon primitive();
/// A node shown in the view, and one hidden there.
QIcon shown();
QIcon notShown();
/// The kinds of nodes the Scene panel shows.
QIcon kindFilter();
/// Assign the material to the selected nodes, and take it away.
QIcon assign();
QIcon removeMaterial();
/// Frame the selected nodes.
QIcon frameSelection();
/// The grid of the view.
QIcon grid();
/// The Surfaces switch of the view: shaded, shaded with the wireframe, the wireframe.
QIcon surfaceShaded();
QIcon surfaceShadedWire();
QIcon surfaceWire();
/// The Textures switch of the view: the textures, the checker, no textures.
QIcon texturesShown();
QIcon texturesChecker();
QIcon texturesOff();

/// The tabs of the panels of the window: the tree of the nodes (Scene), an object with the axes of its pivot (Node), the
/// material sample (Material), a grid of samples (Materials), a speech bubble with an exclamation mark (Messages) and a
/// terminal (Console). The Lights tab has lighting().
QIcon tabScene();
QIcon tabNode();
QIcon tabMaterial();
QIcon tabMaterials();
QIcon tabMessages();
QIcon tabConsole();

/// Information: a blue ball with a white "i", which stands where a text is behind it (its tooltip).
QIcon information();

/// A round state light.
QPixmap light(const QColor &color, int size);

} // namespace Icons

#endif // NL_MATERIAL_EDITOR_ICONS_H
