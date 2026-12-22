/**
 * \file notice_bar.h
 * \brief The bar above the view for what concerns the whole file and waits for the user: a file changed on disk, a save that failed.
 * \author Jan Boon (Kaetemi)
 * \author Claude Opus 5.6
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

#ifndef NL_MATERIAL_EDITOR_NOTICE_BAR_H
#define NL_MATERIAL_EDITOR_NOTICE_BAR_H

#include "ui/edit_interfaces.h"

#include <QFrame>
#include <QList>
#include <QString>
#include <QVector>
#include <QWidget>

class QLabel;
class QPushButton;

/// One notice of the bar: what is the matter in a few words, the whole of it behind them, and what can be done.
struct SFileNotice
{
	struct SAction
	{
		/// The object name of the button, by which a test and the control endpoint know it.
		QString Id;
		QString Text;
		QString ToolTip;
		bool Enabled = true;
	};

	/// The object name of its row; "<Id>Text" is that of its text. A notice given again takes the place of the one of its id.
	QString Id;
	TProblemLevel Level = ProblemWarning;
	QString Text;
	QString ToolTip;
	QVector<SAction> Actions;
};

/// The row of a notice: the mark of its level, its text, and its buttons at the right, under the text where the row is narrow. On
/// the colour of its level, of the theme in force.
class CFileNoticeRow : public QFrame
{
	Q_OBJECT

public:
	explicit CFileNoticeRow(QWidget *parent = nullptr);

	void setNotice(const SFileNotice &notice);
	const SFileNotice &notice() const { return m_Notice; }
	QLabel *text() const { return m_Text; }
	/// The button of an action; null for another id.
	QPushButton *button(const QString &action) const;

	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	void triggered(const QString &notice, const QString &action);

protected:
	void resizeEvent(QResizeEvent *event) override;
	/// A theme change: the mark in the colours of the new palette.
	void changeEvent(QEvent *event) override;
	/// A click on the text or the mark: the tooltip at once.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	QSize buttonsSize() const;
	/// Whether the buttons are under the text at a width, and the width of the text then.
	bool isStacked(int width, int &textWidth) const;
	void place();

	SFileNotice m_Notice;
	QLabel *m_Mark;
	QLabel *m_Text;
	QList<QPushButton *> m_Buttons;
};

/// The notices, a row each: the errors first, then the warnings, then the rest, each in the order they came. Without one the bar
/// takes no room.
class CFileNoticeBar : public QWidget
{
	Q_OBJECT

public:
	explicit CFileNoticeBar(QWidget *parent = nullptr);

	/// Shows a notice, in the place of the one of its id.
	void setNotice(const SFileNotice &notice);
	void clearNotice(const QString &id);
	/// The row of a notice; null when there is none.
	CFileNoticeRow *row(const QString &id) const;
	bool hasNotice(const QString &id) const { return row(id) != nullptr; }
	/// The notices in the order they are shown.
	QVector<SFileNotice> notices() const;

	bool hasHeightForWidth() const override { return true; }
	int heightForWidth(int width) const override;
	QSize sizeHint() const override;
	QSize minimumSizeHint() const override;

signals:
	/// A button of a notice was pressed.
	void triggered(const QString &notice, const QString &action);
	/// The notices, and with them the height the bar needs, are others.
	void changed();

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void place();

	QList<CFileNoticeRow *> m_Rows;
};

/// The column of the view: the notices at the top at its width, the view (or the start page in its place) under them. The view gives
/// up the height the notices need and takes it back, at once and not at the next pass of a layout, so that no frame is drawn at
/// the size of before; the column itself keeps its size.
class CViewColumn : public QWidget
{
	Q_OBJECT

public:
	CViewColumn(CFileNoticeBar *notices, QWidget *view, QWidget *parent = nullptr);

	QSize sizeHint() const override;

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	void place();

	CFileNoticeBar *m_Notices;
	QWidget *m_View;
};

#endif // NL_MATERIAL_EDITOR_NOTICE_BAR_H
