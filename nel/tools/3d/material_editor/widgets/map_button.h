/**
 * \file map_button.h
 * \brief The wide texture map button: shows the map and its file, selects on click, takes a dropped file.
 * \author Jan Boon (Kaetemi)
 * \author Claude Sonnet 5.5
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

#ifndef MTLED_MAP_BUTTON_H
#define MTLED_MAP_BUTTON_H

#include <QAbstractButton>
#include <QStringList>

class QAction;
class QDropEvent;
class QMenu;
class QMimeData;

namespace NLMTLUI {

/// The button of a texture slot: a wide button that shows "Map #1 (wall_stone.png)" (the name of the texmap and its
/// file) or "None". A click asks for the texture selection (selectRequested; the application opens the dialog). The
/// context menu offers Clear, Copy, Paste and Show in Folder; a file dragged onto the button is offered like a pasted
/// one. A texture that could not be found shows the error state: red text and frame, and the reason as the tooltip.
///
/// The button decides nothing about the document: it displays what it is given and reports what the user asked for.
class CMapButton : public QAbstractButton
{
	Q_OBJECT

public:
	explicit CMapButton(QWidget *parent = nullptr);

	/// The name of the map ("Map #1") and the detail in brackets: the file name, or the class of a map that is not a
	/// bitmap. The file is the path of the texture for the tooltip, the menu and Copy; it may be empty.
	void setMap(const QString &name, const QString &detail, const QString &file = QString());
	/// "None"
	void setNone();
	bool isNone() const { return m_None; }
	QString mapName() const { return m_Name; }
	QString file() const { return m_File; }
	/// The text on the button as it is drawn before it is cut to the width
	QString displayText() const;

	/// The shape of the error state: the texture of this map could not be resolved. The message names what was asked,
	/// the rule that failed and the remedy. An empty message clears the state.
	void setError(const QString &message);
	QString errorMessage() const { return m_Error; }
	bool hasError() const { return !m_Error.isEmpty(); }

	/// The tooltip of a button with no file and no error (the script's "Select the texture 1")
	void setHint(const QString &hint);
	/// A line under the tooltip about what the view shows of the texture (its panoply colors); empty for none.
	void setNote(const QString &note);
	QString note() const { return m_Note; }

	/// The extensions a dropped or pasted file may have (lower case, without the dot)
	QStringList acceptedExtensions() const { return m_Extensions; }
	/// The extensions a button takes unless told otherwise: tga, png, dds, jpg, jpeg
	static QStringList defaultExtensions();
	void setAcceptedExtensions(const QStringList &extensions) { m_Extensions = extensions; }

	/// Takes a drag or a drop, as a copy, when it holds one local file with one of the extensions and the widget is enabled,
	/// and gives the file; ignores any other, with an empty answer. For every widget that shows a texture file.
	static QString takeDrag(QDropEvent *event, bool enabled, const QStringList &extensions);
	/// The file whose path is the text on the clipboard; empty when it has none of the extensions.
	static QString clipboardFile(const QStringList &extensions);
	/// The entries of the menu of a texture file: Clear, disabled with the reason as its tooltip for a file that cannot be
	/// taken out (none: disabled without one), Copy, which puts the path of the file on the clipboard (empty: disabled), and
	/// Paste, enabled for a path clipboardFile takes. Clear and Paste are the caller's to connect.
	struct SFileActions
	{
		QAction *Clear;
		QAction *Copy;
		QAction *Paste;
	};
	static SFileActions addFileActions(QMenu *menu, bool any, bool clearable, const QString &clearReason, const QString &file, const QStringList &extensions);

	/// The kind of the map, for the "Bitmap" and "Multi Bitmap" entries of the menu: shown when the map is one of the two;
	/// they are enabled when the application says the kind can change, else disabled with the reason as their tooltip.
	enum TKind
	{
		KindOther,
		KindBitmap,
		KindMultiBitmap
	};
	void setKind(TKind kind, bool changeable, const QString &reason = QString());
	TKind kind() const { return m_Kind; }
	/// Whether Clear of the menu can take the map out of the slot (the default for a button with a map); disabled with the
	/// reason as its tooltip where not.
	void setClearable(bool clearable, const QString &reason = QString());

	/// A small triangle at the left edge of the button that opens and closes a panel under the button's row (the
	/// placement of the texture). A click on the triangle toggles it and does not select a texture.
	void setExpandable(bool expandable);
	bool isExpandable() const { return m_Expandable; }
	void setExpanded(bool expanded);
	bool isExpanded() const { return m_Expanded; }
	/// The area of the triangle, in widget coordinates; empty when the button is not expandable
	QRect expanderRect() const;

	/// The context menu as it would open now; the caller owns it. The actions are Clear, Copy, Paste, Show in Folder, and
	/// Bitmap and Multi Bitmap for a map of one of these kinds.
	QMenu *createMenu();

	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	/// The user clicked the button: select a texture for this map
	void selectRequested();
	void clearRequested();
	/// Copy was chosen; the file was put on the clipboard as text
	void copyRequested();
	/// A file was dropped on the button, or pasted with the menu
	void fileDropped(const QString &absolutePath);
	void showInFolderRequested(const QString &file);
	/// "Bitmap" (false) or "Multi Bitmap" (true) was chosen in the menu, the other kind than the map has
	void kindRequested(bool multiBitmap);
	/// The triangle was clicked (the state is already the new one)
	void expandedChanged(bool expanded);

protected:
	void paintEvent(QPaintEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void contextMenuEvent(QContextMenuEvent *event) override;
	void dragEnterEvent(QDragEnterEvent *event) override;
	void dragMoveEvent(QDragMoveEvent *event) override;
	void dropEvent(QDropEvent *event) override;

private:
	void updateToolTip();

	QString m_Name;
	QString m_Detail;
	QString m_File;
	QString m_Error;
	QString m_Hint;
	QString m_Note;
	bool m_None = true;
	QStringList m_Extensions;
	TKind m_Kind = KindOther;
	bool m_KindChangeable = false;
	QString m_KindReason;
	bool m_Clearable = true;
	QString m_ClearReason;
	bool m_Expandable = false;
	bool m_Expanded = false;
	bool m_ExpanderPressed = false;
};

} // namespace NLMTLUI

#endif // MTLED_MAP_BUTTON_H
