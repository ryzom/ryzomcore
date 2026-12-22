/**
 * \file materials_panel.cpp
 * \brief The Materials panel: every material of the open model as sample slots, in sections (on nodes,
 * not on a node), each Multi/Sub-Object with its sub-materials in a group of its own.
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

#include "ui/materials_panel.h"
#include "editor_settings.h"
#include "icons.h"
#include "ui/material_list_model.h"
#include "ui/note_list.h"
#include "ui/sample_cache.h"
#include "widgets/derived_palette.h"

#include <QAction>
#include <QDrag>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace {

/// Room around the sample for its frame.
const int s_Frame = 3;

/// The group of a Multi/Sub-Object: a rounded frame with a bar on its left, in the colour of the mark
/// of a Multi/Sub-Object slot, around its name and its slots.
class CMaterialGroupFrame : public QFrame
{
public:
	explicit CMaterialGroupFrame(QWidget *parent)
	    : QFrame(parent)
	{
		setObjectName("multiSubGroup");
		setContentsMargins(9, 3, 3, 3);
	}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		Q_UNUSED(event);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
		QColor fill = palette().color(QPalette::Window).darker(104);
		painter.setPen(QPen(palette().color(QPalette::Mid), 1));
		painter.setBrush(fill);
		painter.drawRoundedRect(box, 4, 4);
		QPainterPath bar;
		bar.addRoundedRect(QRectF(box.left() + 1.5, box.top() + 3, 3, box.height() - 6), 1.5, 1.5);
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(0xD9, 0x82, 0x2B));
		painter.drawPath(bar);
	}
};

/// A click on the title of a group folds or opens it, as its arrow does.
class CTitleClick : public QObject
{
public:
	CTitleClick(QToolButton *button, QObject *parent)
	    : QObject(parent)
	    , m_Button(button)
	{
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (event->type() == QEvent::MouseButtonRelease && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton && m_Button)
		{
			m_Button->toggle();
			return true;
		}
		return QObject::eventFilter(watched, event);
	}

private:
	QPointer<QToolButton> m_Button;
};

} // namespace

// ---------------------------------------------------------------------------------------------
// CSampleSlotDelegate

CSampleSlotDelegate::CSampleSlotDelegate(QObject *parent)
    : QStyledItemDelegate(parent)
{
}

QRect CSampleSlotDelegate::slotRect(const QRect &cell) const
{
	const int side = m_SampleSize + 2 * s_Frame;
	return QRect(cell.x() + (cell.width() - side) / 2, cell.y() + 3, side, side);
}

QSize CSampleSlotDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	Q_UNUSED(index);
	const int text = option.fontMetrics.height();
	return QSize(m_SampleSize + 2 * s_Frame + 10, m_SampleSize + 2 * s_Frame + text + 10);
}

void CSampleSlotDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	painter->save();
	const QPalette &palette = option.palette;
	const bool selected = (option.state & QStyle::State_Selected) != 0;
	const QRect slot = slotRect(option.rect);

	// the slot: a dark well with the sample, framed like the old sample slots
	painter->fillRect(slot, QColor(24, 24, 24));
	const QRect inner = slot.adjusted(s_Frame, s_Frame, -s_Frame, -s_Frame);
	const QImage sample = index.data(CMaterialListModel::SampleRole).value<QImage>();
	const bool off = index.data(CMaterialListModel::SlotOffRole).toBool();
	if (!sample.isNull())
	{
		if (off)
			painter->setOpacity(0.35);
		painter->drawImage(inner, sample);
		painter->setOpacity(1.0);
	}
	if (selected)
	{
		// the active slot of the old editor: white, with a dark line around so that it shows on any background
		painter->setBrush(Qt::NoBrush);
		painter->setPen(QColor(0, 0, 0));
		painter->drawRect(slot.adjusted(-1, -1, 0, 0));
		painter->setPen(QPen(QColor(255, 255, 255), 2));
		painter->drawRect(QRectF(slot).adjusted(1, 1, -1, -1));
	}
	else
	{
		painter->setPen(palette.color(QPalette::Mid));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(slot.adjusted(0, 0, -1, -1));
		painter->setPen(QColor(10, 10, 10));
		painter->drawRect(slot.adjusted(1, 1, -2, -2));
	}

	// the marks in the corners
	painter->setRenderHint(QPainter::Antialiasing);
	const qreal mark = qMax(7.0, m_SampleSize * 0.18);
	if (index.data(CMaterialListModel::MultiSubRole).toBool())
	{
		// three small stacked squares: the slot holds several materials
		const qreal step = mark * 0.28;
		for (int i = 2; i >= 0; --i)
		{
			const QRectF square(inner.right() - mark + 1 - i * step, inner.top() + i * step + 1, mark * 0.55, mark * 0.55);
			painter->setPen(QPen(QColor(0, 0, 0), 1));
			painter->setBrush(i == 0 ? QColor(255, 255, 255) : QColor(190, 190, 190));
			painter->drawRect(square);
		}
	}
	const bool readOnly = index.data(CMaterialListModel::ReadOnlyRole).toBool();
	const bool failed = index.data(CMaterialListModel::SampleStateRole).toInt() == CSampleCache::StateFailed;
	if (failed || (!readOnly && !index.data(CMaterialListModel::ProblemRole).toString().isEmpty()))
	{
		// a problem of the material (a texture not found, ...) or a sample that cannot be drawn: a red mark with
		// an exclamation mark in the lower left corner, the reason in the tooltip
		const QRectF badge(inner.left() + 1, inner.bottom() - mark + 1, mark, mark);
		painter->setPen(QPen(QColor(0, 0, 0, 160), 1));
		painter->setBrush(QColor(205, 55, 40));
		painter->drawEllipse(badge);
		QFont font = option.font;
		font.setBold(true);
		font.setPixelSize(qMax(6, (int)(mark * 0.8)));
		painter->setFont(font);
		painter->setPen(QColor(255, 255, 255));
		painter->drawText(badge, Qt::AlignCenter, QString("!"));
		painter->setFont(option.font);
	}
	if (readOnly)
	{
		// a triangle in the corner, as the old slots marked a material
		QPainterPath corner;
		corner.moveTo(inner.right() + 1, inner.bottom() + 1 - mark);
		corner.lineTo(inner.right() + 1, inner.bottom() + 1);
		corner.lineTo(inner.right() + 1 - mark, inner.bottom() + 1);
		corner.closeSubpath();
		painter->setPen(Qt::NoPen);
		painter->setBrush(QColor(235, 150, 30));
		painter->drawPath(corner);
	}
	const int subId = index.data(CMaterialListModel::SubIdRole).toInt();
	if (subId > 0)
	{
		// the ID of the slot of its Multi/Sub-Object, as the Multi/Sub-Object panel numbers it
		QFont font = option.font;
		font.setPointSizeF(qMax(6.5, font.pointSizeF() * 0.85));
		font.setBold(true);
		painter->setFont(font);
		const QString text = QString::number(subId);
		const QFontMetrics metrics(font);
		const QRectF badge(inner.left() + 1, inner.top() + 1, qMax(metrics.horizontalAdvance(text) + 6, metrics.height()), metrics.height());
		painter->setPen(Qt::NoPen);
		painter->setBrush(QColor(0xD9, 0x82, 0x2B, 230));
		painter->drawRoundedRect(badge, 3, 3);
		painter->setPen(QColor(255, 255, 255));
		painter->drawText(badge, Qt::AlignCenter, text);
		painter->setFont(option.font);
	}
	painter->setRenderHint(QPainter::Antialiasing, false);

	// the name under the slot, on the highlight when selected
	const int lineHeight = option.fontMetrics.height();
	const QRect textRect(option.rect.x() + 1, slot.bottom() + 3, option.rect.width() - 2, lineHeight + 1);
	const QString name = index.data(Qt::DisplayRole).toString();
	const QString shown = option.fontMetrics.elidedText(name, Qt::ElideMiddle, textRect.width() - 4);
	if (selected)
	{
		const int width = qMin(textRect.width(), option.fontMetrics.horizontalAdvance(shown) + 6);
		const QRect back(textRect.x() + (textRect.width() - width) / 2, textRect.y(), width, textRect.height());
		painter->fillRect(back, palette.color(QPalette::Highlight));
		painter->setPen(palette.color(QPalette::HighlightedText));
	}
	else
	{
		painter->setPen(palette.color(off ? QPalette::PlaceholderText : QPalette::Text));
	}
	painter->drawText(textRect, Qt::AlignHCenter | Qt::AlignVCenter, shown);
	if ((option.state & QStyle::State_HasFocus) && !selected)
	{
		painter->setPen(QPen(palette.color(QPalette::Highlight), 1, Qt::DotLine));
		painter->setBrush(Qt::NoBrush);
		painter->drawRect(slot.adjusted(-2, -2, 1, 1));
	}
	painter->restore();
}

// ---------------------------------------------------------------------------------------------
// CSampleGridView

CSampleGridView::CSampleGridView(QWidget *parent)
    : QListView(parent)
{
	setObjectName("materialsView");
	setViewMode(QListView::IconMode);
	setMovement(QListView::Static);
	setResizeMode(QListView::Adjust);
	setFlow(QListView::LeftToRight);
	setWrapping(true);
	setUniformItemSizes(true);
	setWordWrap(true);
	setTextElideMode(Qt::ElideMiddle);
	setSelectionMode(QAbstractItemView::SingleSelection);
	setFrameShape(QFrame::NoFrame);
	setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setDragEnabled(true);
	setDragDropMode(QAbstractItemView::DragOnly);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	// the slots sit on the panel's colour, a shade darker, as in the old editor (of the theme in force: made again at a change)
	NLMTLUI::setDerivedPalette(this, [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::Base, inherited.color(QPalette::Window).darker(108)); });
}

CMaterialListModel *CSampleGridView::slotModel() const
{
	return qobject_cast<CMaterialListModel *>(model());
}

int CSampleGridView::heightFor(int width) const
{
	const int count = model() ? model()->rowCount() : 0;
	const QSize cell = gridSize();
	if (count == 0 || cell.width() <= 0)
		return cell.height() > 0 ? cell.height() / 2 : 8;
	const int columns = qMax(1, (width - 2 * frameWidth() - 2) / cell.width());
	const int rows = (count + columns - 1) / columns;
	return rows * cell.height() + 2 * frameWidth() + 4;
}

void CSampleGridView::fitHeight()
{
	const int wanted = heightFor(width());
	if (wanted != height() || minimumHeight() != wanted)
		setFixedHeight(wanted);
}

void CSampleGridView::resizeEvent(QResizeEvent *event)
{
	QListView::resizeEvent(event);
	if (event->size().width() != event->oldSize().width())
		fitHeight();
}

void CSampleGridView::startDrag(Qt::DropActions supportedActions)
{
	Q_UNUSED(supportedActions);
	const QModelIndex index = currentIndex();
	CMaterialListModel *slots_ = slotModel();
	if (!index.isValid() || !slots_ || !slots_->list())
		return;
	QDrag *drag = new QDrag(this);
	drag->setMimeData(CMaterialsPanel::dragData(slots_->list(), slots_->materialIdAt(index.row())));
	const QImage sample = index.data(CMaterialListModel::SampleRole).value<QImage>();
	if (!sample.isNull())
	{
		QPixmap pixmap = QPixmap::fromImage(sample.scaled(40, 40, Qt::KeepAspectRatio, Qt::SmoothTransformation));
		drag->setPixmap(pixmap);
		drag->setHotSpot(QPoint(pixmap.width() / 2, pixmap.height() / 2));
	}
	emit dragStarted();
	drag->exec(Qt::CopyAction, Qt::CopyAction);
	emit dragEnded();
}

// ---------------------------------------------------------------------------------------------
// CMaterialsPanel

const char *CMaterialsPanel::DragMimeType = "application/x-nel-material-editor-material";

QMimeData *CMaterialsPanel::dragData(IMaterialList *list, TMaterialId id)
{
	QMimeData *data = new QMimeData();
	data->setData(DragMimeType, QString("%1:%2").arg((quintptr)list).arg(id).toLatin1());
	return data;
}

bool CMaterialsPanel::materialOfDrag(const QMimeData *data, IMaterialList *list, TMaterialId &id)
{
	if (!data || !list || !data->hasFormat(DragMimeType))
		return false;
	const QString text = QString::fromLatin1(data->data(DragMimeType));
	bool listOk = false, idOk = false;
	const quintptr from = (quintptr)text.section(':', 0, 0).toULongLong(&listOk);
	const TMaterialId material = text.section(':', 1, 1).toULongLong(&idOk);
	SMaterialEntry entry;
	// a material of this model only (another model's ids mean other materials)
	if (!listOk || !idOk || from != (quintptr)list || !list->entry(material, entry))
		return false;
	id = material;
	return true;
}

CMaterialsPanel::CMaterialsPanel(CEditorSettings *settings, QWidget *parent)
    : QWidget(parent)
    , m_Settings(settings)
{
	setObjectName("materialsPanelContent");
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);

	// the small toolbar: assigning the selected material to the selected nodes
	QHBoxLayout *tools = new QHBoxLayout();
	tools->setContentsMargins(4, 2, 4, 2);
	tools->setSpacing(2);
	m_AssignButton = new QToolButton(this);
	m_AssignButton->setObjectName("assignButton");
	m_AssignButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	m_AssignButton->setAutoRaise(true);
	m_RemoveButton = new QToolButton(this);
	m_RemoveButton->setObjectName("removeMaterialButton");
	m_RemoveButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
	m_RemoveButton->setAutoRaise(true);
	m_Count = new QLabel(this);
	m_Count->setObjectName("materialsCount");
	m_Count->setForegroundRole(QPalette::PlaceholderText);
	tools->addWidget(m_AssignButton);
	tools->addWidget(m_RemoveButton);
	tools->addStretch(1);
	tools->addWidget(m_Count);
	layout->addLayout(tools);

	m_Delegate = new CSampleSlotDelegate(this);
	m_Scroll = new QScrollArea(this);
	m_Scroll->setObjectName("materialsScroll");
	m_Scroll->setWidgetResizable(true);
	m_Scroll->setFrameShape(QFrame::NoFrame);
	m_Scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_Content = new QWidget();
	m_Content->setObjectName("materialsContent");
	NLMTLUI::setDerivedPalette(m_Content, [](const QPalette &inherited, QPalette &own) { own.setColor(QPalette::Window, inherited.color(QPalette::Window).darker(108)); });
	m_Content->setAutoFillBackground(true);
	m_ContentLayout = new QVBoxLayout(m_Content);
	m_ContentLayout->setContentsMargins(2, 2, 2, 2);
	m_ContentLayout->setSpacing(2);
	m_Empty = new QLabel("No scene is open.", m_Content);
	m_Empty->setObjectName("materialsEmpty");
	m_Empty->setWordWrap(true);
	m_Empty->setMargin(6);
	m_Empty->setForegroundRole(QPalette::PlaceholderText);
	m_ContentLayout->addWidget(m_Empty);
	m_EmptyNote = new CNoteList("materialsEmptyNote", m_Content);
	m_EmptyNote->layout()->setContentsMargins(6, 6, 6, 6);
	m_ContentLayout->addWidget(m_EmptyNote);
	const char *titles[SectionCount] = { "On Nodes", "Not on a Node" };
	const char *tips[SectionCount] = { "The materials the nodes of the scene use, each Multi/Sub-Object with its sub-materials in a group of its own",
		"The materials the file holds that no node uses: in a .max file those of the sample slots of the 3ds Max Material Editor, the scene material library or "
		"an object such as a modifier; in a glTF the materials no primitive uses" };
	for (int s = 0; s < SectionCount; ++s)
	{
		SSection &section = m_Sections[s];
		section.Header = new QToolButton(m_Content);
		section.Header->setObjectName(s == SectionOnNodes ? "onNodesSection" : "notOnNodeSection");
		section.Header->setText(titles[s]);
		section.Header->setToolTip(tips[s]);
		section.Header->setCheckable(true);
		section.Header->setAutoRaise(true);
		section.Header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		section.Header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		QFont bold = section.Header->font();
		bold.setBold(true);
		section.Header->setFont(bold);
		section.Body = new QWidget(m_Content);
		section.Layout = new QVBoxLayout(section.Body);
		section.Layout->setContentsMargins(2, 0, 2, 4);
		section.Layout->setSpacing(4);
		m_ContentLayout->addWidget(section.Header);
		m_ContentLayout->addWidget(section.Body);
		// the samples of the file's sample slots fold away by default, as they were left
		const bool open = m_Settings ? m_Settings->materialSectionOpen(s == SectionOnNodes ? "onNodes" : "notOnNode", s == SectionOnNodes)
		                             : s == SectionOnNodes;
		section.Header->setChecked(open);
		section.Body->setVisible(open);
		const TSection id = (TSection)s;
		connect(section.Header, &QToolButton::toggled, this, [this, id](bool on) { setSectionOpen(id, on); });
	}
	m_ContentLayout->addStretch(1);
	m_Scroll->setWidget(m_Content);
	layout->addWidget(m_Scroll, 1);
	rebuild();
}

void CMaterialsPanel::setSamples(CSampleCache *samples)
{
	m_Samples = samples;
	rebuild();
}

void CMaterialsPanel::setActions(QAction *assign, QAction *remove)
{
	m_AssignButton->setDefaultAction(assign);
	m_RemoveButton->setDefaultAction(remove);
}

void CMaterialsPanel::setList(IMaterialList *list)
{
	if (m_List)
		disconnect(m_List, nullptr, this, nullptr);
	// the groups opened or folded by hand belong to the file
	if (list != m_List)
		m_GroupOpen.clear();
	m_List = list;
	m_Selected = 0;
	if (list)
	{
		// added, removed, renamed materials, another structure, assignments that moved them between the sections
		connect(list, &IMaterialList::listChanged, this, &CMaterialsPanel::rebuild);
		connect(list, &QObject::destroyed, this, [this]() {
			m_List = nullptr;
			rebuild();
		});
	}
	rebuild();
	emit selectionCleared();
}

void CMaterialsPanel::setSampleSize(int size)
{
	m_SampleSize = size;
	rebuild();
}

void CMaterialsPanel::setPixelRatio(qreal ratio)
{
	if (ratio <= 0.0 || qFuzzyCompare(ratio, m_PixelRatio))
		return;
	m_PixelRatio = ratio;
	for (CSampleGridView *grid : grids())
		grid->slotModel()->setPixelRatio(ratio);
}

CSampleGridView *CMaterialsPanel::makeGrid(QWidget *parent)
{
	CSampleGridView *grid = new CSampleGridView(parent);
	grid->setItemDelegate(m_Delegate);
	CMaterialListModel *model = new CMaterialListModel(m_Samples, grid);
	model->setSampleSize(m_SampleSize);
	model->setPixelRatio(m_PixelRatio);
	grid->setModel(model);
	m_Delegate->setSampleSize(m_SampleSize);
	const int text = grid->fontMetrics().height();
	grid->setIconSize(QSize(m_SampleSize, m_SampleSize));
	grid->setGridSize(QSize(m_SampleSize + 18, m_SampleSize + text + 16));
	// the grid is the context: what its selection model says while the grid goes (a rebuild) reaches nothing
	connect(grid->selectionModel(), &QItemSelectionModel::currentChanged, grid, [this, grid](const QModelIndex &current) { onGridCurrent(grid, current); });
	// a click on the slot already current selects it again (another place of it was selected meanwhile)
	connect(grid, &QListView::clicked, grid, [this, grid](const QModelIndex &index) { onGridCurrent(grid, index); });
	// the grid a drag starts from stays while the drag runs (the view of the grid is on the stack under it); a
	// rebuild asked meanwhile runs from the event loop once the drag is over
	connect(grid, &CSampleGridView::dragStarted, this, [this]() { ++m_Dragging; });
	connect(grid, &CSampleGridView::dragEnded, this, [this]() {
		if (--m_Dragging > 0 || !m_RebuildPending)
			return;
		m_RebuildPending = false;
		QTimer::singleShot(0, this, &CMaterialsPanel::rebuild);
	});
	return grid;
}

void CMaterialsPanel::clearSections()
{
	for (SSection &section : m_Sections)
	{
		if (section.Plain)
		{
			delete section.Plain;
			section.Plain = nullptr;
		}
		for (SGroup &group : section.Groups)
			delete group.Frame;
		section.Groups.clear();
		section.Materials.clear();
		section.Listed.clear();
	}
}

void CMaterialsPanel::fillSection(TSection which, const QVector<TMaterialId> &plain, const QVector<TMaterialId> &multis)
{
	SSection &section = m_Sections[which];
	if (!plain.isEmpty())
	{
		section.Plain = makeGrid(section.Body);
		QVector<CMaterialListModel::SSlot> slots_;
		for (TMaterialId id : plain)
		{
			CMaterialListModel::SSlot slot;
			slot.Id = id;
			slots_.append(slot);
			section.Materials.append(id);
			section.Listed.insert(id);
		}
		section.Plain->slotModel()->setSlots(m_List, slots_);
		section.Layout->addWidget(section.Plain);
		// shown now, not from the event loop: the selection made at the end of a rebuild scrolls to its place
		section.Plain->show();
	}
	for (TMaterialId multi : multis)
	{
		SMaterialEntry entry;
		m_List->entry(multi, entry);
		SGroup group;
		group.Multi = multi;
		group.Frame = new CMaterialGroupFrame(section.Body);
		QVBoxLayout *frameLayout = new QVBoxLayout(group.Frame);
		frameLayout->setContentsMargins(0, 0, 0, 0);
		frameLayout->setSpacing(0);
		const QVector<SSubMaterialSlot> subs = m_List->subMaterials(multi);
		int filled = 0;
		for (const SSubMaterialSlot &slot : subs)
			filled += slot.Material != 0 ? 1 : 0;
		QLabel *title = new QLabel(group.Frame);
		title->setObjectName("multiSubGroupTitle");
		title->setText(QString("<b>%1</b> &nbsp;Multi/Sub-Object, %2 %3")
		        .arg((entry.Name.isEmpty() ? QString("(no name)") : entry.Name).toHtmlEscaped(), QString::number(subs.size()),
		            subs.size() == 1 ? QString("slot") : QString("slots")));
		title->setToolTip(QString("'%1' and its sub-materials, each with the ID of its slot on the sample "
		                          "as the Multi/Sub-Object panel numbers it.%2")
		        .arg(entry.Name, filled < subs.size() ? QString(" %1 slots are empty.").arg(subs.size() - filled) : QString()));
		title->setContentsMargins(2, 2, 2, 0);
		title->setCursor(Qt::PointingHandCursor);
		// the arrow (and the title) folds the slots away; a large group, or every group of a large file, starts folded
		group.Fold = new QToolButton(group.Frame);
		group.Fold->setObjectName("multiSubGroupFold");
		group.Fold->setAutoRaise(true);
		group.Fold->setCheckable(true);
		group.Fold->setToolTip(QString("Show or fold the slots of '%1'").arg(entry.Name));
		title->installEventFilter(new CTitleClick(group.Fold, title));
		QHBoxLayout *titleRow = new QHBoxLayout();
		titleRow->setContentsMargins(0, 0, 0, 0);
		titleRow->setSpacing(0);
		titleRow->addWidget(group.Fold);
		titleRow->addWidget(title, 1);
		frameLayout->addLayout(titleRow);
		group.Layout = frameLayout;
		CMaterialListModel::SSlot own;
		own.Id = multi;
		group.Slots.append(own);
		section.Materials.append(multi);
		section.Listed.insert(multi);
		for (const SSubMaterialSlot &slot : subs)
		{
			if (slot.Material == 0)
				continue;
			CMaterialListModel::SSlot sub;
			sub.Id = slot.Material;
			sub.SubId = slot.StoredId;
			sub.Off = slot.HasEnable && !slot.Enabled;
			group.Slots.append(sub);
			if (!section.Listed.contains(slot.Material))
			{
				section.Materials.append(slot.Material);
				section.Listed.insert(slot.Material);
			}
		}
		const QHash<TMaterialId, bool>::const_iterator kept = m_GroupOpen.constFind(multi);
		const bool open = kept != m_GroupOpen.constEnd() ? kept.value() : (group.Slots.size() <= FoldSlotsAbove && m_GroupSlots <= FoldGroupsAbove);
		group.Fold->setChecked(open);
		group.Fold->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
		connect(group.Fold, &QToolButton::toggled, group.Fold, [this, multi](bool on) { setGroupOpen(multi, on); });
		section.Layout->addWidget(group.Frame);
		group.Frame->show();
		// the grid of a folded group is made when it is first opened; its samples are drawn meanwhile all the same
		if (open)
			ensureGrid(group);
		else
			prefetch(group.Slots);
		section.Groups.append(group);
	}
}

CSampleGridView *CMaterialsPanel::ensureGrid(SGroup &group)
{
	if (group.Grid)
		return group.Grid;
	group.Grid = makeGrid(group.Frame);
	group.Grid->slotModel()->setSlots(m_List, group.Slots);
	group.Layout->addWidget(group.Grid);
	group.Grid->show();
	// the material selected in the panel is selected here too
	const int row = m_Selected != 0 ? group.Grid->slotModel()->rowOfMaterial(m_Selected) : -1;
	if (row >= 0)
	{
		const bool updating = m_Updating;
		m_Updating = true;
		group.Grid->selectionModel()->setCurrentIndex(group.Grid->slotModel()->index(row), QItemSelectionModel::ClearAndSelect);
		m_Updating = updating;
	}
	return group.Grid;
}

void CMaterialsPanel::prefetch(const QVector<CMaterialListModel::SSlot> &slots_)
{
	if (!m_Samples || !m_List)
		return;
	const int pixels = qMax(1, qRound(m_SampleSize * m_PixelRatio));
	for (const CMaterialListModel::SSlot &slot : slots_)
	{
		SMaterialEntry entry;
		if (!m_Prefetched.contains(slot.Id) && m_List->entry(slot.Id, entry))
		{
			m_Samples->prefetch(entry.Id, entry.Revision, pixels);
			m_Prefetched.insert(slot.Id);
		}
	}
}

bool CMaterialsPanel::isGroupOpen(quint64 multi) const
{
	for (const SSection &section : m_Sections)
	{
		for (const SGroup &group : section.Groups)
		{
			if (group.Multi == multi)
				return group.Fold->isChecked();
		}
	}
	return false;
}

void CMaterialsPanel::setGroupOpen(quint64 multi, bool open)
{
	m_GroupOpen[multi] = open;
	for (SSection &section : m_Sections)
	{
		for (SGroup &group : section.Groups)
		{
			if (group.Multi != multi)
				continue;
			if (group.Fold->isChecked() != open)
			{
				const QSignalBlocker blocker(group.Fold);
				group.Fold->setChecked(open);
			}
			group.Fold->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
			if (open)
				ensureGrid(group);
			if (group.Grid)
				group.Grid->setVisible(open);
		}
	}
}

void CMaterialsPanel::rebuild()
{
	if (m_Dragging > 0)
	{
		m_RebuildPending = true;
		return;
	}
	const TMaterialId selected = m_Selected;
	const int scroll = m_Scroll->verticalScrollBar()->value();
	m_Updating = true;
	clearSections();
	m_Prefetched.clear();
	m_Layout = computeLayout();
	// a scene whose nodes take no material (landscape zones only) lists nothing, and says why
	const SNote reason = m_List ? m_List->emptyNote() : SNote();
	const bool explained = !reason.line().isEmpty();
	if (explained)
		m_Layout = SLayout();
	const bool empty = m_Layout.PlainOn.isEmpty() && m_Layout.MultisOn.isEmpty() && m_Layout.PlainOthers.isEmpty() && m_Layout.MultisOthers.isEmpty();
	m_Empty->setText(m_List ? QString("The scene has no material.") : QString("No scene is open."));
	m_Empty->setVisible(empty && !explained);
	m_EmptyNote->setNotes(explained ? QVector<SNote>(1, reason) : QVector<SNote>());
	if (!empty)
	{
		// the slots of all the groups: a file with many folds every group at first
		m_GroupSlots = 0;
		for (const QVector<TMaterialId> *multis : { &m_Layout.MultisOn, &m_Layout.MultisOthers })
		{
			for (TMaterialId multi : *multis)
			{
				++m_GroupSlots;
				for (const SSubMaterialSlot &slot : m_List->subMaterials(multi))
					m_GroupSlots += slot.Material != 0 ? 1 : 0;
			}
		}
		fillSection(SectionOnNodes, m_Layout.PlainOn, m_Layout.MultisOn);
		fillSection(SectionNotOnNode, m_Layout.PlainOthers, m_Layout.MultisOthers);
	}
	updateHeaders();
	m_Updating = false;
	if (selected != 0 && hasMaterial(selected))
		selectMaterial(selected);
	else if (selected != 0)
	{
		m_Selected = 0;
		emit selectionCleared();
	}
	m_Scroll->verticalScrollBar()->setValue(scroll);
}

CMaterialsPanel::SLayout CMaterialsPanel::computeLayout() const
{
	SLayout layout;
	if (!m_List)
		return layout;
	const QVector<TMaterialId> all = m_List->allMaterials();
	// the materials on nodes; each Multi/Sub-Object in a group with its slots (a nested one too); then what no node uses
	// and no group listed
	QVector<TMaterialId> onNodes;
	QVector<TMaterialId> others;
	for (TMaterialId id : all)
		(m_List->isOnNode(id) ? onNodes : others).append(id);
	std::set<TMaterialId> grouped;
	std::set<TMaterialId> reached;
	// (the kind of a material, not its whole entry: the layout is made again after every assignment)
	const auto split = [this, &grouped, &reached](const QVector<TMaterialId> &ids, QVector<TMaterialId> &plain, QVector<TMaterialId> &multis) {
		for (TMaterialId id : ids)
		{
			if (m_List->isMultiSub(id))
			{
				if (grouped.insert(id).second)
					multis.append(id);
			}
			else
			{
				plain.append(id);
			}
		}
		// the Multi/Sub-Objects in the slots of the groups get a group of their own after them
		for (int i = 0; i < multis.size(); ++i)
		{
			for (const SSubMaterialSlot &slot : m_List->subMaterials(multis[i]))
			{
				if (slot.Material == 0)
					continue;
				reached.insert(slot.Material);
				if (m_List->isMultiSub(slot.Material) && grouped.insert(slot.Material).second)
					multis.append(slot.Material);
			}
		}
	};
	split(onNodes, layout.PlainOn, layout.MultisOn);
	QVector<TMaterialId> candidates;
	for (TMaterialId id : others)
	{
		if (!grouped.count(id))
			candidates.append(id);
	}
	QVector<TMaterialId> plainOthers;
	split(candidates, plainOthers, layout.MultisOthers);
	// a sub-material no node uses itself is listed in its group only
	for (TMaterialId id : plainOthers)
	{
		if (!reached.count(id))
			layout.PlainOthers.append(id);
	}
	return layout;
}

bool CMaterialsPanel::refreshUses()
{
	// the same sections and groups: nothing to make again (the uses are asked by the tooltips as they are)
	if (computeLayout() == m_Layout)
		return false;
	rebuild();
	return true;
}

void CMaterialsPanel::updateHeaders()
{
	int total = 0;
	for (int s = 0; s < SectionCount; ++s)
	{
		SSection &section = m_Sections[s];
		const int count = section.Materials.size();
		total += count;
		const bool show = m_List && (count > 0 || s == SectionOnNodes);
		section.Header->setVisible(show && count > 0);
		section.Body->setVisible(show && count > 0 && section.Header->isChecked());
		section.Header->setArrowType(section.Header->isChecked() ? Qt::DownArrow : Qt::RightArrow);
		const QString title = s == SectionOnNodes ? QString("On Nodes") : QString("Not on a Node");
		section.Header->setText(QString("%1 (%2)").arg(title).arg(count));
	}
	m_Count->setText(m_List ? QString("%1 %2").arg(total).arg(total == 1 ? QString("material") : QString("materials")) : QString());
}

bool CMaterialsPanel::isSectionOpen(TSection section) const
{
	return m_Sections[section].Header->isChecked();
}

void CMaterialsPanel::setSectionOpen(TSection which, bool open)
{
	SSection &section = m_Sections[which];
	if (section.Header->isChecked() != open)
		section.Header->setChecked(open);
	section.Body->setVisible(open && !section.Materials.isEmpty());
	section.Header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
	if (m_Settings)
		m_Settings->setMaterialSectionOpen(which == SectionOnNodes ? "onNodes" : "notOnNode", open);
}

QVector<TMaterialId> CMaterialsPanel::sectionMaterials(TSection section) const
{
	return m_Sections[section].Materials;
}

QList<CSampleGridView *> CMaterialsPanel::grids() const
{
	QList<CSampleGridView *> list;
	for (const SSection &section : m_Sections)
	{
		if (section.Plain)
			list << section.Plain;
		for (const SGroup &group : section.Groups)
		{
			if (group.Grid)
				list << group.Grid;
		}
	}
	return list;
}

QList<QPair<CSampleGridView *, int>> CMaterialsPanel::placesOf(quint64 id) const
{
	QList<QPair<CSampleGridView *, int>> places;
	for (CSampleGridView *grid : grids())
	{
		const QVector<CMaterialListModel::SSlot> &slots_ = grid->slotModel()->slotList();
		for (int row = 0; row < slots_.size(); ++row)
		{
			if (slots_[row].Id == id)
				places << qMakePair(grid, row);
		}
	}
	return places;
}

QFrame *CMaterialsPanel::groupOf(quint64 multi) const
{
	for (const SSection &section : m_Sections)
	{
		for (const SGroup &group : section.Groups)
		{
			if (group.Multi == multi)
				return group.Frame;
		}
	}
	return nullptr;
}

bool CMaterialsPanel::hasMaterial(quint64 id) const
{
	// the grids made and the groups whose grid is not made yet
	if (id == 0)
		return false;
	for (const SSection &section : m_Sections)
	{
		if (section.Listed.contains(id))
			return true;
	}
	return false;
}

bool CMaterialsPanel::selectMaterial(quint64 id)
{
	if (!hasMaterial(id))
		return false;
	// shown nowhere: the first group of an open section that holds it is opened (its grid made)
	bool opened = false;
	bool shownSomewhere = false;
	for (const QPair<CSampleGridView *, int> &place : placesOf(id))
		shownSomewhere = shownSomewhere || place.first->isVisibleTo(m_Content);
	for (int s = 0; !shownSomewhere && !opened && s < SectionCount; ++s)
	{
		SSection &section = m_Sections[s];
		if (!section.Body->isVisibleTo(m_Content))
			continue;
		for (SGroup &group : section.Groups)
		{
			const bool holds = std::any_of(group.Slots.begin(), group.Slots.end(), [id](const CMaterialListModel::SSlot &slot) { return slot.Id == id; });
			if (holds && !group.Fold->isChecked())
			{
				setGroupOpen(group.Multi, true);
				opened = true;
				break;
			}
		}
	}
	const QList<QPair<CSampleGridView *, int>> places = placesOf(id);
	const bool updating = m_Updating;
	const bool changed = id != m_Selected;
	m_Updating = true;
	m_Selected = id;
	// every place of the material: they are one material
	for (CSampleGridView *grid : grids())
	{
		QItemSelectionModel *selection = grid->selectionModel();
		const int row = grid->slotModel()->rowOfMaterial(id);
		if (row < 0)
		{
			selection->clear();
			continue;
		}
		const QModelIndex index = grid->slotModel()->index(row);
		selection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
	}
	m_Updating = updating;
	// the first place shown
	QPair<CSampleGridView *, int> shown(nullptr, -1);
	for (const QPair<CSampleGridView *, int> &place : places)
	{
		if (place.first->isVisibleTo(m_Content))
		{
			shown = place;
			break;
		}
	}
	if (shown.first)
	{
		const QPointer<CSampleGridView> grid(shown.first);
		const int row = shown.second;
		const auto reveal = [this, grid, row]() {
			if (!grid)
				return;
			const QRect cell = grid->visualRect(grid->slotModel()->index(row));
			const QPoint at = grid->mapTo(m_Content, cell.center());
			m_Scroll->ensureVisible(at.x(), at.y(), cell.width(), cell.height());
		};
		// a group just opened has its place once the layout ran
		if (opened)
			QTimer::singleShot(0, grid.data(), reveal);
		else
			reveal();
	}
	// as a click on the slot (the owner of the panel ignores what it asked for itself)
	if (changed && !updating)
		emit materialSelected(id);
	return true;
}

void CMaterialsPanel::revealSelected()
{
	if (m_Selected == 0)
		return;
	for (const QPair<CSampleGridView *, int> &place : placesOf(m_Selected))
	{
		if (!place.first->isVisibleTo(m_Content))
			continue;
		const QRect cell = place.first->visualRect(place.first->slotModel()->index(place.second));
		const QPoint at = place.first->mapTo(m_Content, cell.center());
		m_Scroll->ensureVisible(at.x(), at.y(), cell.width(), cell.height());
		return;
	}
}

bool CMaterialsPanel::selectedMaterial(quint64 &id) const
{
	if (m_Selected == 0)
		return false;
	id = m_Selected;
	return true;
}

void CMaterialsPanel::clearSelection()
{
	m_Updating = true;
	for (CSampleGridView *grid : grids())
		grid->selectionModel()->clear();
	m_Selected = 0;
	m_Updating = false;
}

void CMaterialsPanel::onGridCurrent(CSampleGridView *grid, const QModelIndex &index)
{
	if (m_Updating || !index.isValid())
		return;
	const TMaterialId id = grid->slotModel()->materialIdAt(index.row());
	if (id == 0)
		return;
	// every place of it, and materialSelected when it is another material
	selectMaterial(id);
}
