/**
 * \file rollout.h
 * \brief The collapsible rollouts of the material panel and the scrolling stack that holds them.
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

#ifndef MTLED_ROLLOUT_H
#define MTLED_ROLLOUT_H

#include <QAbstractButton>
#include <QList>
#include <QScrollArea>
#include <QString>
#include <QWidget>

class QSettings;
class QVBoxLayout;

namespace NLMTLUI {

/// Where a rollout stack keeps which of its rollouts are open. The shell implements it with its settings; the
/// answer is per stack and per rollout, by the title the rollout is made with (CRolloutStack::addRollout), so the state
/// follows that title when the panel is built again for another material.
class IRolloutStateStore
{
public:
	virtual ~IRolloutStateStore() = default;
	/// \param defaultOpen the state of a rollout the store has not seen yet
	virtual bool isOpen(const QString &stack, const QString &title, bool defaultOpen) const = 0;
	virtual void setOpen(const QString &stack, const QString &title, bool open) = 0;
};

/// A store in a QSettings group, one key per stack and title (the settings object is not owned)
class CSettingsRolloutStateStore : public IRolloutStateStore
{
public:
	explicit CSettingsRolloutStateStore(QSettings *settings, const QString &group = QStringLiteral("rollouts"));

	bool isOpen(const QString &stack, const QString &title, bool defaultOpen) const override;
	void setOpen(const QString &stack, const QString &title, bool open) override;

private:
	QString key(const QString &stack, const QString &title) const;

	QSettings *m_Settings;
	QString m_Group;
};

class CRolloutBody;
class CRolloutTitle;

/// A panel with a title bar that opens and closes it, in the look of the old command panels: the title bar spans the
/// width, shows a minus (open) or a plus (closed) sign at its left and the title in the middle; a click on it toggles.
/// Under it the content sits in an area with a thin frame. Dragging the empty background of the content (anything
/// that is not a control) asks the stack to scroll, with the hand cursor.
class CRollout : public QWidget
{
	Q_OBJECT

public:
	explicit CRollout(const QString &title, QWidget *parent = nullptr);

	QString title() const { return m_Title; }
	/// Another title on the bar; a stack keeps the state of the rollout under the title it was made with.
	void setTitle(const QString &title);
	/// A few words at the right end of the title bar, dimmed, about what the rollout shows now ("1 of 2 nodes"); toolTip says it
	/// in full. They take no room of the content, and the title stays.
	void setRemark(const QString &remark, const QString &toolTip = QString());
	QString remark() const { return m_Remark; }

	/// The widget the rollout shows when it is open. The rollout takes it over; one that was set before is deleted.
	void setContent(QWidget *content);
	QWidget *content() const { return m_Content; }

	/// The content takes the width of the rollout (on), or keeps its own width at the left (off, the default)
	void setFillWidth(bool fill);
	bool fillWidth() const { return m_FillWidth; }

	bool isOpen() const { return m_Open; }
	/// Opens or closes the rollout; toggled() is emitted when the state changes
	void setOpen(bool open);

	/// The title bar and the content area, for tests and for a shell that wants to place them
	QAbstractButton *titleButton() const;
	QWidget *body() const;

signals:
	void toggled(bool open);
	/// The content background was dragged by this many pixels (positive is down)
	void scrollRequested(int delta);

private:
	friend class CRolloutBody;

	QString m_Title;
	QString m_Remark;
	bool m_Open = true;
	bool m_FillWidth = false;
	QWidget *m_Content = nullptr;
	CRolloutTitle *m_TitleBar = nullptr;
	CRolloutBody *m_Body = nullptr;
	QVBoxLayout *m_BodyLayout = nullptr;
};

/// A vertical scroll area with rollouts one under the other. The open or closed state of each is remembered per title
/// through the state store. The rollouts keep the width of their content: a page that shows the stack keeps it at least
/// widthForContent wide for the width of its rollouts, so that it never scrolls sideways.
class CRolloutStack : public QScrollArea
{
	Q_OBJECT

public:
	explicit CRolloutStack(QWidget *parent = nullptr);

	/// A name for the stack that is part of the key in the state store, so that stacks do not share states
	void setName(const QString &name) { m_Name = name; }
	QString name() const { return m_Name; }
	/// The store is not owned and must outlive the stack
	void setStateStore(IRolloutStateStore *store) { m_Store = store; }
	/// The content of the rollouts added from now on takes their width (CRollout::setFillWidth)
	void setFillWidth(bool fill) { m_FillWidth = fill; }
	/// The rollouts are at most this wide, at the left of a wider stack (0: as wide as the stack)
	void setMaximumContentWidth(int pixels);

	/// Adds a rollout at the end. The state comes from the store when there is one, under this title, else from openByDefault.
	/// \return the rollout, which the stack owns, with the content it now owns
	CRollout *addRollout(const QString &title, QWidget *content, bool openByDefault = false);
	/// Deletes every rollout and its content
	void clear();

	int count() const { return m_Rollouts.size(); }
	CRollout *rolloutAt(int index) const { return m_Rollouts.value(index, nullptr); }
	CRollout *rollout(const QString &title) const;
	/// Opens or closes one of its rollouts for as long as it is shown, without a click and without the store: the state
	/// kept for the next start stays as it is
	void setOpenUnsaved(CRollout *rollout, bool open);

	/// The least width of a stack that has a rollout with content of a width: the rollout (its frame and title measured as
	/// the rollouts are), the room around it and the scroll bar beside it. A page that shows the stack keeps this width from
	/// the start, so that its least width is the same before the rollouts are there, with them, and whatever they show.
	int widthForContent(int contentWidth) const;
	/// The width the content of a rollout that takes the width of its rollout (setFillWidth) has now, open or closed: the room
	/// of the stack beside its scroll bar, up to the maximum, less what is around the content.
	int contentWidth() const;
	/// What is around that content in the width of the stack, the scroll bar aside: the frame of the rollout, its margins.
	int widthAroundContent() const;

	QSize sizeHint() const override;

private slots:
	void onScrollRequested(int delta);

private:
	QString m_Name;
	IRolloutStateStore *m_Store = nullptr;
	/// setOpenUnsaved runs: the store is left as it is
	bool m_Unsaved = false;
	bool m_FillWidth = false;
	QWidget *m_Container = nullptr;
	QVBoxLayout *m_Layout = nullptr;
	QList<CRollout *> m_Rollouts;
};

} // namespace NLMTLUI

#endif // MTLED_ROLLOUT_H
