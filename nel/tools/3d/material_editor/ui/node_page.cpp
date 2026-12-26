/**
 * \file node_page.cpp
 * \brief The Node page of the right-hand panel: the NeL properties of the selected nodes of the scene.
 * \author Jan Boon (Kaetemi)
 * \author Claude Fable 5.2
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

#include "ui/node_page.h"
#include "ui/info_split.h"
#include "ui/note_list.h"

#include "widgets/color_swatch.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_label.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/severity_colours.h"
#include "widgets/spinner.h"
#include "widgets/wrapping_label.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>

using namespace NLSCENEPROPS;
using NLMTLDOC::CNodePropValues;
using NLMTLDOC::SSceneNode;
using NLMTLUI::attrs;
using NLMTLUI::CColorSwatch;
using NLMTLUI::CRolloutLayout;
using NLMTLUI::CSpinner;
using NLMTLUI::SSpinnerSpec;

namespace {

QString fromStd(const std::string &s)
{
	return QString::fromUtf8(s.c_str(), (int)s.size());
}

std::string toStd(const QString &s)
{
	const QByteArray b = s.toUtf8();
	return std::string(b.constData(), (size_t)b.size());
}

/// The range and the step of the spinner of a number: the range of the table, and where the table gives none, as
/// wide as a number of the file can be
SSpinnerSpec spinnerSpec(const SNodePropDesc &desc)
{
	const bool ranged = desc.Min != 0 || desc.Max != 0;
	const double def = atof(desc.Default);
	if (desc.Type == PropInt)
		return SSpinnerSpec::integer(ranged ? (int)desc.Min : 0, ranged ? (int)desc.Max : 1000000, (int)def);
	double step = 0.1;
	if (ranged && desc.Max - desc.Min <= 1.0)
		step = 0.01;
	else if (std::fabs(def) >= 5.0)
		step = 1.0;
	else if (def != 0.0 && std::fabs(def) < 0.1)
		step = 0.01;
	return SSpinnerSpec::floating(ranged ? desc.Min : -1000000000.0, ranged ? desc.Max : 1000000000.0, def, step, 3);
}

/// The rows of the wind tree levels: five values with three levels each, a row of three spinners per value
bool isWindLevel(TNodeProp prop)
{
	return prop >= WindFrequency0 && prop <= WindBias2;
}

QString paragraph(const QString &text)
{
	return QString("<p>%1</p>").arg(text.toHtmlEscaped());
}

} // namespace

/// One row of the page: a property and its control
struct CNodePage::SRow
{
	enum TKind
	{
		Check,
		Spinner,
		DropDown,
		/// A text with names to choose from (an editable drop-down list)
		TextChoice,
		Text,
		Color,
		Lod
	};
	TNodeProp Prop = NodePropCount;
	TKind Kind = Check;
	QWidget *Widget = nullptr;
	/// What shows a value that is not stored in italics and opens the menu with Reset
	QWidget *Caption = nullptr;
	bool Integer = false;
	quint64 Gesture = 0;
	/// The text a text control was given: a text that is still this one is no edit
	QString ShownText;
	CNodePage::SRowState State;
};

/// The LOD list of a node: the names from near to far, and the buttons that change it
class CNodePage::CLodList : public QWidget
{
public:
	explicit CLodList(QWidget *parent = nullptr)
	    : QWidget(parent)
	{
		QVBoxLayout *layout = new QVBoxLayout(this);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(2);
		List = new QListWidget(this);
		List->setObjectName("lodList");
		List->setSelectionMode(QAbstractItemView::SingleSelection);
		List->setFixedHeight(List->fontMetrics().height() * 5 + 8);
		layout->addWidget(List);
		QHBoxLayout *buttons = new QHBoxLayout();
		buttons->setSpacing(2);
		Add = button("Add Selected", "lodAdd", buttons);
		Remove = button("Remove", "lodRemove", buttons);
		Up = button("Up", "lodUp", buttons);
		Down = button("Down", "lodDown", buttons);
		buttons->addStretch(1);
		layout->addLayout(buttons);
		Same = new QPushButton(this);
		Same->setObjectName("lodSame");
		Same->hide();
		layout->addWidget(Same, 0, Qt::AlignLeft);
	}

	std::vector<std::string> names() const
	{
		std::vector<std::string> names;
		for (int i = 0; i < List->count(); ++i)
			names.push_back(toStd(List->item(i)->text()));
		return names;
	}

	QListWidget *List;
	QPushButton *Add;
	QPushButton *Remove;
	QPushButton *Up;
	QPushButton *Down;
	QPushButton *Same;

private:
	QPushButton *button(const QString &text, const char *name, QHBoxLayout *layout)
	{
		QPushButton *b = new QPushButton(text, this);
		b->setObjectName(name);
		b->setAutoDefault(false);
		layout->addWidget(b);
		return b;
	}
};

CNodePage::CNodePage(NLMTLUI::IRolloutStateStore *store, QWidget *parent, double scale)
    : QWidget(parent)
    , m_Scale(scale > 0.0 ? scale : 1.0)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);

	m_Name = new QLineEdit(this);
	m_Name->setObjectName("nodeName");
	m_Name->setReadOnly(true);
	m_Name->setFrame(false);
	QFont font = m_Name->font();
	font.setBold(true);
	m_Name->setFont(font);
	// Enter takes a new name (as the focus leaving the field with a name typed does), Esc gives the name back
	m_Name->installEventFilter(this);
	connect(m_Name, &QLineEdit::editingFinished, this, &CNodePage::commitName);
	// (as high without its frame as with it: the rollouts under it stay where they are)
	m_Name->setFrame(true);
	m_Name->setFixedHeight(m_Name->sizeHint().height());
	m_Name->setFrame(false);
	layout->addWidget(m_Name);
	m_Placeholder = new QLabel("Select nodes in the Scene panel or in the view to edit their NeL properties.", this);
	m_Placeholder->setObjectName("nodePlaceholder");
	m_Placeholder->setWordWrap(true);
	m_Placeholder->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	m_Placeholder->setForegroundRole(QPalette::PlaceholderText);
	layout->addWidget(m_Placeholder);

	m_Stack = new NLMTLUI::CRolloutStack(this);
	m_Stack->setObjectName("nodeRolloutScroll");
	m_Stack->setName("node");
	m_Stack->setStateStore(store);
	m_Stack->setFillWidth(true);
	m_Stack->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	m_Stack->setMaximumContentWidth(qRound(CRolloutLayout::LegacyWidth * 1.4 * m_Scale) + 8);
	// right under the name, whatever is selected; what there is to say of the nodes is in a section under them
	m_Split = new CInfoSplit("node", "Notes", m_Stack, this);
	layout->addWidget(m_Split, 1);
	// never narrower than a rollout with the scroll bar beside it, also while no node is selected (as the Material page)
	layout->addStrut(m_Stack->widthForContent(qRound(CRolloutLayout::LegacyWidth * m_Scale)) + 2 * m_Split->frameWidth());

	// the section: a line for each thing to say of the nodes, the most serious first
	QVBoxLayout *info = m_Split->infoLayout();
	m_NoteList = new CNoteList("nodeMessage", this);
	info->addWidget(m_NoteList);
	// what the export makes of the node, with a mark where the tooltip says more; as wide as the panel, whatever the node is
	m_ExportRow = new QWidget(this);
	QHBoxLayout *exportRow = new QHBoxLayout(m_ExportRow);
	exportRow->setContentsMargins(0, 0, 0, 0);
	exportRow->setSpacing(4);
	m_ExportMark = new QLabel(m_ExportRow);
	m_ExportMark->setObjectName("nodeExportMark");
	m_ExportMark->setFixedWidth(16);
	m_ExportMark->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	m_ExportMark->hide();
	exportRow->addWidget(m_ExportMark, 0, Qt::AlignTop);
	m_Export = new NLMTLUI::CWrappingLabel(QString(), m_ExportRow);
	m_Export->setObjectName("nodeExport");
	m_Export->setTextFormat(Qt::PlainText);
	m_Export->setTextInteractionFlags(Qt::TextSelectableByMouse);
	exportRow->addWidget(m_Export, 1);
	info->addWidget(m_ExportRow);
	m_Kind = new QLabel(this);
	m_Kind->setObjectName("nodeKind");
	m_Kind->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_Kind->setForegroundRole(QPalette::PlaceholderText);
	info->addWidget(m_Kind);
	// what the nodes store of rows the export does not read on them
	m_UnreadRow = new QWidget(this);
	QHBoxLayout *unread = new QHBoxLayout(m_UnreadRow);
	unread->setContentsMargins(0, 0, 0, 0);
	unread->setSpacing(4);
	m_UnreadLabel = new QLabel(m_UnreadRow);
	m_UnreadLabel->setObjectName("nodeUnread");
	m_UnreadLabel->setWordWrap(true);
	m_UnreadButton = new QPushButton("Show", m_UnreadRow);
	m_UnreadButton->setObjectName("nodeUnreadShow");
	m_UnreadButton->setAutoDefault(false);
	unread->addWidget(m_UnreadLabel, 1);
	unread->addWidget(m_UnreadButton);
	info->addWidget(m_UnreadRow);
	m_UnreadList = new QWidget(this);
	m_UnreadList->setObjectName("nodeUnreadList");
	m_UnreadLayout = new QVBoxLayout(m_UnreadList);
	m_UnreadLayout->setContentsMargins(0, 0, 0, 0);
	m_UnreadLayout->setSpacing(2);
	info->addWidget(m_UnreadList);
	connect(m_UnreadButton, &QPushButton::clicked, this, [this]() {
		m_UnreadOpen = !m_UnreadOpen;
		refreshUnread();
	});
	info->addStretch(1);
	m_Built = true;
	refresh();
}

CNodePage::~CNodePage()
{
}

void CNodePage::setScene(IEditorScene *scene)
{
	if (scene == m_Scene)
	{
		refresh();
		return;
	}
	if (m_Scene)
		disconnect(m_Scene, nullptr, this, nullptr);
	m_Scene = scene;
	if (scene)
	{
		connect(scene, &IEditorScene::selectionChanged, this, &CNodePage::refresh);
		connect(scene, &IEditorScene::treeChanged, this, &CNodePage::refresh);
		connect(scene, &IEditorScene::nodePropsChanged, this, &CNodePage::onNodePropsChanged);
		// a rename: the name, the lists that follow it and the problems of the names, whichever node it was
		connect(scene, &IEditorScene::nodeRenamed, this, [this]() {
			if (m_Nodes.empty())
				return;
			refreshHeader();
			refreshRows();
		});
		connect(scene, &IEditorScene::nodesChanged, this, [this](const QList<quint32> &nodes) {
			// (every node: a save)
			if (nodes.isEmpty())
				refresh();
			for (quint32 id : nodes)
			{
				if (std::find(m_Nodes.begin(), m_Nodes.end(), id) != m_Nodes.end())
				{
					// the kinds of a node follow what the export makes of it
					refresh();
					return;
				}
			}
		});
		// a material the nodes show was edited or assigned: the notes of the rows (and the line that counts them)
		connect(scene, &IEditorScene::nodeNotesChanged, this, [this](const QList<quint32> &nodes) {
			for (quint32 id : nodes)
			{
				if (std::find(m_Nodes.begin(), m_Nodes.end(), id) != m_Nodes.end())
				{
					refreshHeader();
					refreshRows();
					return;
				}
			}
		});
	}
	refresh();
}

QStringList CNodePage::rolloutTitles() const
{
	QStringList titles;
	for (int i = 0; i < m_Stack->count(); ++i)
		titles << m_Stack->rolloutAt(i)->title();
	return titles;
}

CNodePage::SRow *CNodePage::rowOf(TNodeProp prop)
{
	QHash<int, int>::const_iterator it = m_RowOf.constFind((int)prop);
	return it != m_RowOf.constEnd() ? &m_Rows[it.value()] : nullptr;
}

const CNodePage::SRow *CNodePage::rowOf(TNodeProp prop) const
{
	QHash<int, int>::const_iterator it = m_RowOf.constFind((int)prop);
	return it != m_RowOf.constEnd() ? &m_Rows[it.value()] : nullptr;
}

QWidget *CNodePage::control(TNodeProp prop) const
{
	const SRow *row = rowOf(prop);
	return row ? row->Widget : nullptr;
}

QVector<TNodeProp> CNodePage::shownProps() const
{
	QVector<TNodeProp> props;
	for (const SRow &row : m_Rows)
		props.append(row.Prop);
	return props;
}

CNodePage::SRowState CNodePage::rowState(TNodeProp prop) const
{
	const SRow *row = rowOf(prop);
	return row ? row->State : SRowState();
}

std::vector<quint32> CNodePage::nodesOf(TNodeProp prop) const
{
	std::vector<quint32> nodes;
	if (!m_Scene)
		return nodes;
	for (quint32 id : m_Nodes)
	{
		const SSceneNode *n = m_Scene->node(id);
		if (n && NLMTLDOC::nodePropApplies(*n, prop))
			nodes.push_back(id);
	}
	return nodes;
}

bool CNodePage::anyNode(TNodeProp prop, const std::function<bool(const CPropValue &)> &test) const
{
	for (quint32 id : m_Nodes)
	{
		const CNodePropValues *values = m_Scene ? m_Scene->nodeProps(id) : nullptr;
		if (values && test(values->value(prop)))
			return true;
	}
	return false;
}

QString CNodePage::ruleReason(TNodeProp prop) const
{
	const auto on = [this](TNodeProp p) { return anyNode(p, [](const CPropValue &v) { return v.asBool(); }); };
	const auto is = [this](TNodeProp p, sint32 value) { return anyNode(p, [value](const CPropValue &v) { return v.asInt() == value; }); };
	const auto off = [this](TNodeProp p) { return anyNode(p, [](const CPropValue &v) { return !v.asBool(); }); };
	// (the export builds a coarse mesh that is in no LOD list as an MRM all the same: the dialog greys the MRM of every one)
	const QString coarse("Not offered with Coarse mesh, as in 3ds Max: a level of a multi-LOD shape that is a coarse mesh is not built as an MRM. "
	                     "Switch Coarse mesh off first.");
	switch (prop)
	{
	case MrmActive:
		return off(LodCoarseMesh) ? QString() : coarse;
	case MrmSkinReduction:
	case MrmSteps:
	case MrmDivisor:
	case MrmDistFinest:
	case MrmDistMiddle:
	case MrmDistCoarsest:
		if (!off(LodCoarseMesh))
			return coarse;
		return on(MrmActive) ? QString() : QString("Read when Active MRM is on.");
	case AccelFatherVisible:
	case AccelVisibleFromFather:
	case SoundGroup:
	case EnvironmentFx:
	case AccelAudibleLikeVisible:
		return is(AccelType, 2) ? QString() : QString("Read on a cluster: set Accelerator to Cluster first.");
	case AccelDynamicPortal:
	case OcclusionModel:
		return is(AccelType, 1) ? QString() : QString("Read on a portal: set Accelerator to Portal first.");
	case OpenOcclusionModel:
		return is(AccelType, 1) && on(AccelDynamicPortal) ? QString() : QString("Read on a dynamic portal: set Accelerator to Portal and switch Dynamic Portal on first.");
	case AccelClusterize:
		return is(AccelType, 0) ? QString() : QString("Read on a node that is no portal and no cluster.");
	case AccelFatherAudible:
	case AccelAudibleFromFather:
		return is(AccelType, 2) && off(AccelAudibleLikeVisible) ? QString() : QString("Read on a cluster whose Audible like visible is off.");
	case CollisionExterior:
		// (the shape process reads it on its own: such a node gives no shape, and the collision export takes nothing of it)
		return on(Collision) ? QString()
		                     : QString("Makes the surfaces of a collision mesh exterior: switch Collision mesh on first. On its own it gives no "
		                               "collision, and keeps the node out of the shapes as Collision mesh does.");
	case AnimatedLightName:
		return on(LightmapLight) || on(RealtimeLight) || on(AnimatedLight)
		    ? QString()
		    : QString("Read on a light that is a LightMap light, a RealTime light or an animated dynamic light.");
	case RealtimeAmbientAddSun:
		return on(RealtimeLight) ? QString() : QString("Read on a RealTime light.");
	case LmcAmbientAlways:
	case LmcAmbientSun:
	case LmcAmbientNight:
	case LmcDiffuseAlways:
	case LmcDiffuseSun:
	case LmcDiffuseNight:
		return on(LmcEnabled) ? QString() : QString("Read when Use 8 bits lightmaps is on.");
	case VegetableAlphaBlend:
	case VegetableBendCenter:
	case VegetableBendFactor:
		return on(Vegetable) ? QString() : QString("Read when Vegetable is on.");
	case VegetableAlphaBlendOnLighted:
		return on(Vegetable) && is(VegetableAlphaBlend, 0) ? QString() : QString("Read on a vegetable whose Alpha blend is on.");
	case VegetableAlphaBlendOffLighted:
	case VegetableAlphaBlendOffDoubleSided:
		return on(Vegetable) && is(VegetableAlphaBlend, 1) ? QString() : QString("Read on a vegetable whose Alpha blend is off.");
	case VegetableForceBestSidedLighting:
		return on(Vegetable) && ((is(VegetableAlphaBlend, 0) && is(VegetableAlphaBlendOnLighted, 0)) || (is(VegetableAlphaBlend, 1) && is(VegetableAlphaBlendOffLighted, 0)))
		    ? QString()
		    : QString("Read on a vegetable with precomputed lighting.");
	default:
		break;
	}
	if (prop >= WindFrequencyScale && prop <= WindSpecular)
		return is(VertexProgram, 1) ? QString() : QString("Read when the vertex program is Wind Tree.");
	return QString();
}

// ---------------------------------------------------------------------------------------------
// Building

void CNodePage::buildRollouts(uint32 kinds)
{
	m_Stack->clear();
	m_Rows.clear();
	m_RowOf.clear();
	m_LevelLabels.clear();
	m_BuiltKinds = kinds;
	for (uint r = 0; r < (uint)RolloutCount; ++r)
	{
		// the rows of the rollout the export reads on a node of these kinds: those without a group in the order of
		// the table, each group at the place of its first row
		std::vector<TNodeProp> props;
		for (uint p = 0; p < (uint)NodePropCount; ++p)
		{
			const SNodePropDesc &desc = nodePropDesc((TNodeProp)p);
			if (desc.Rollout != (TRollout)r || !(desc.Kinds & kinds))
				continue;
			size_t at = props.size();
			if (desc.Group[0])
			{
				for (size_t k = 0; k < props.size(); ++k)
					if (QLatin1String(nodePropDesc(props[k]).Group) == QLatin1String(desc.Group))
						at = k + 1;
			}
			props.insert(props.begin() + (std::ptrdiff_t)at, (TNodeProp)p);
		}
		if (props.empty())
			continue;
		QWidget *panel = new QWidget();
		CRolloutLayout *layout = new CRolloutLayout(panel, m_Scale);
		layout->setFillWidth(true);
		QString group;
		bool open = false;
		for (TNodeProp prop : props)
		{
			const QString now = QString::fromUtf8(nodePropDesc(prop).Group);
			if (now != group)
			{
				if (open)
					layout->endGroup();
				open = !now.isEmpty();
				if (open)
					layout->beginGroup(now);
				group = now;
			}
			addRow(layout, prop);
		}
		if (open)
			layout->endGroup();
		// as the design opens them: where a node is placed in the export, and its levels of detail
		NLMTLUI::CRollout *rollout = m_Stack->addRollout(QString::fromUtf8(rolloutName((TRollout)r)), panel, r == (uint)RolloutLod || r == (uint)RolloutInstance);
		rollout->setObjectName(QString("nodeRollout:%1").arg(r));
	}
}

void CNodePage::addRow(CRolloutLayout *layout, TNodeProp prop)
{
	const SNodePropDesc &desc = nodePropDesc(prop);
	const QString id = QString::fromLatin1(desc.Key);
	const QString caption = QString::fromUtf8(desc.Caption);
	std::vector<std::string> items;
	nodePropItems(prop, items);
	SRow row;
	row.Prop = prop;
	const auto gestureEnd = [this, prop](bool committed) {
		SRow *r = rowOf(prop);
		if (!r || r->Gesture == 0)
			return;
		const quint64 gesture = r->Gesture;
		r->Gesture = 0;
		send(prop, CPropValue(), SInteraction::make(committed ? SInteraction::End : SInteraction::Cancel, gesture));
		refreshRows();
	};
	const auto gestureBegin = [this, prop]() {
		if (SRow *r = rowOf(prop))
		{
			r->Gesture = SInteraction::newId();
			send(prop, CPropValue(), SInteraction::make(SInteraction::Begin, r->Gesture));
		}
	};
	switch (desc.Type)
	{
	case PropBool: {
		QCheckBox *box = layout->addCheckBox(id, caption);
		row.Kind = SRow::Check;
		row.Widget = box;
		row.Caption = box;
		connect(box, &QCheckBox::clicked, this, [this, prop, box]() { send(prop, CPropValue::fromBool(box->checkState() != Qt::Unchecked), SInteraction::single()); });
		break;
	}
	case PropInt:
	case PropFloat: {
		CSpinner *spinner = nullptr;
		if (isWindLevel(prop))
		{
			// the three levels of a value in one row, under the name of the value
			const uint level = ((uint)prop - (uint)WindFrequency0) % 3;
			QString name = caption;
			name.truncate(name.indexOf(", level"));
			if (level == 0)
			{
				// the name of the value stands for its three levels: its menu takes them out of the file together
				QWidget *label = layout->addLabel(id + ":name", name + " (levels 0, 1, 2)", attrs().left());
				m_LevelLabels.insert((int)prop, label);
				label->setContextMenuPolicy(Qt::CustomContextMenu);
				connect(label, &QWidget::customContextMenuRequested, this, [this, prop, label](const QPoint &pos) { showLevelsMenu(prop, label, pos); });
			}
			spinner = layout->addSpinner(id, QString(), spinnerSpec(desc), attrs().across(3));
		}
		else
		{
			spinner = layout->addSpinner(id, caption, spinnerSpec(desc));
			row.Caption = layout->caption(id);
		}
		row.Kind = SRow::Spinner;
		row.Widget = spinner;
		row.Integer = desc.Type == PropInt;
		const bool integer = row.Integer;
		const auto valueOf = [integer](double v) { return integer ? CPropValue::fromInt((sint32)std::lround(v)) : CPropValue::fromFloat((float)v); };
		connect(spinner, &CSpinner::interactionStarted, this, gestureBegin);
		connect(spinner, &CSpinner::valueChanging, this, [this, prop, valueOf](double v) {
			if (SRow *r = rowOf(prop))
				send(prop, valueOf(v), r->Gesture ? SInteraction::make(SInteraction::Update, r->Gesture) : SInteraction::single());
		});
		connect(spinner, &CSpinner::interactionFinished, this, gestureEnd);
		connect(spinner, &CSpinner::valueEdited, this, [this, prop, valueOf](double v) { send(prop, valueOf(v), SInteraction::single()); });
		break;
	}
	case PropEnum: {
		QStringList names;
		for (const std::string &item : items)
			names << fromStd(item);
		QComboBox *combo = layout->addDropDown(id, caption, names);
		row.Kind = SRow::DropDown;
		row.Widget = combo;
		row.Caption = layout->caption(id);
		connect(combo, QOverload<int>::of(&QComboBox::activated), this, [this, prop](int index) { send(prop, CPropValue::fromInt(index), SInteraction::single()); });
		break;
	}
	case PropString: {
		// names to choose from: the items of the table, or for a group name the names the scene uses already
		if (!items.empty() || prop == InstanceGroup || prop == SoundGroup)
		{
			QStringList names;
			for (const std::string &item : items)
				names << fromStd(item);
			QComboBox *combo = layout->addDropDown(id, caption, names);
			combo->setEditable(true);
			combo->setInsertPolicy(QComboBox::NoInsert);
			row.Kind = SRow::TextChoice;
			row.Widget = combo;
			row.Caption = layout->caption(id);
			const auto commit = [this, prop, combo](const QString &text) {
				SRow *r = rowOf(prop);
				if (!r || m_Refreshing || text == r->ShownText)
					return;
				r->ShownText = text;
				send(prop, CPropValue::fromString(toStd(text)), SInteraction::single());
			};
			connect(combo, QOverload<int>::of(&QComboBox::activated), this, [combo, commit](int index) { commit(combo->itemText(index)); });
			connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [combo, commit]() { commit(combo->currentText()); });
		}
		else
		{
			NLMTLUI::CElidedLabel *label = layout->addLabel(id + ":caption", caption, attrs().left());
			QLineEdit *edit = new QLineEdit();
			layout->addWidget(id, edit);
			row.Kind = SRow::Text;
			row.Widget = edit;
			row.Caption = label;
			connect(edit, &QLineEdit::editingFinished, this, [this, prop, edit]() {
				SRow *r = rowOf(prop);
				if (!r || m_Refreshing || edit->text() == r->ShownText)
					return;
				r->ShownText = edit->text();
				send(prop, CPropValue::fromString(toStd(edit->text())), SInteraction::single());
			});
		}
		break;
	}
	case PropColor: {
		CColorSwatch *swatch = layout->addColorSwatch(id, caption, QColor(0, 0, 0));
		swatch->setLabel(NLMTLDOC::nodePropLabel(prop));
		row.Kind = SRow::Color;
		row.Widget = swatch;
		row.Caption = layout->caption(id);
		const auto valueOf = [](const QColor &c) { return CPropValue::fromColor(NLMISC::CRGBA((uint8)c.red(), (uint8)c.green(), (uint8)c.blue(), 255)); };
		connect(swatch, &CColorSwatch::interactionStarted, this, gestureBegin);
		connect(swatch, &CColorSwatch::valueChanging, this, [this, prop, valueOf](const QColor &c) {
			if (SRow *r = rowOf(prop))
				send(prop, valueOf(c), r->Gesture ? SInteraction::make(SInteraction::Update, r->Gesture) : SInteraction::single());
		});
		connect(swatch, &CColorSwatch::interactionFinished, this, gestureEnd);
		connect(swatch, &CColorSwatch::valueEdited, this, [this, prop, valueOf](const QColor &c) { send(prop, valueOf(c), SInteraction::single()); });
		break;
	}
	case PropStringList: {
		NLMTLUI::CElidedLabel *label = layout->addLabel(id + ":caption", caption, attrs().left());
		CLodList *list = new CLodList();
		layout->addWidget(id, list);
		row.Kind = SRow::Lod;
		row.Widget = list;
		row.Caption = label;
		// Remove, Up and Down change the list every selected node holds
		const auto change = [this, prop, list](const std::function<void(std::vector<std::string> &, int)> &edit) {
			std::vector<std::string> names = list->names();
			const int at = list->List->currentRow();
			if (at < 0 || at >= (int)names.size())
				return;
			edit(names, at);
			send(prop, CPropValue::fromStringList(names), SInteraction::single());
		};
		connect(list->Remove, &QPushButton::clicked, this, [change]() { change([](std::vector<std::string> &names, int at) { names.erase(names.begin() + at); }); });
		connect(list->Up, &QPushButton::clicked, this, [change, list]() {
			const int at = list->List->currentRow();
			change([](std::vector<std::string> &names, int at) {
				if (at > 0)
					std::swap(names[at], names[at - 1]);
			});
			list->List->setCurrentRow(std::max(0, at - 1));
		});
		connect(list->Down, &QPushButton::clicked, this, [change, list]() {
			const int at = list->List->currentRow();
			change([](std::vector<std::string> &names, int at) {
				if (at + 1 < (int)names.size())
					std::swap(names[at], names[at + 1]);
			});
			list->List->setCurrentRow(std::min(list->List->count() - 1, at + 1));
		});
		// Add Selected: the other selected nodes become the LODs of the first one
		connect(list->Add, &QPushButton::clicked, this, [this, prop]() {
			const std::vector<quint32> nodes = nodesOf(prop);
			if (!m_Scene || nodes.size() < 2)
				return;
			const CNodePropValues *values = m_Scene->nodeProps(nodes[0]);
			std::vector<std::string> names = values ? values->value(prop).asStringList() : std::vector<std::string>();
			for (size_t i = 1; i < nodes.size(); ++i)
			{
				const std::string name = toStd(m_Scene->node(nodes[i])->Name);
				bool listed = false;
				for (const std::string &has : names)
					listed = listed || QString::compare(fromStd(has), fromStd(name), Qt::CaseInsensitive) == 0;
				if (!listed)
					names.push_back(name);
			}
			QString error;
			if (!m_Scene->setNodeProp(std::vector<quint32>(1, nodes[0]), prop, CPropValue::fromStringList(names), SInteraction::single(), error))
				refused(prop, error);
			else if (SRow *r = rowOf(prop))
				refreshRow(*r);
		});
		connect(list->Same, &QPushButton::clicked, this, [this, prop]() {
			const std::vector<quint32> nodes = nodesOf(prop);
			const CNodePropValues *values = m_Scene && !nodes.empty() ? m_Scene->nodeProps(nodes[0]) : nullptr;
			if (values)
				send(prop, values->value(prop), SInteraction::single());
		});
		connect(list->List, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *item) {
			if (!m_Scene || !item)
				return;
			for (quint32 id : m_Scene->nodeIds())
			{
				if (m_Scene->node(id)->Name.compare(item->text(), Qt::CaseInsensitive) == 0)
				{
					emit selectNodeRequested(id);
					return;
				}
			}
		});
		break;
	}
	}
	if (!row.Widget)
		return;
	row.Widget->setObjectName(id);
	// Reset, in the menu of the caption (of the box itself for a switch)
	if (row.Caption && row.Caption != row.Widget)
	{
		row.Caption->setContextMenuPolicy(Qt::CustomContextMenu);
		QWidget *caption = row.Caption;
		connect(caption, &QWidget::customContextMenuRequested, this, [this, prop, caption](const QPoint &pos) { showMenu(prop, caption, pos); });
	}
	if (row.Kind == SRow::Check)
	{
		row.Widget->setContextMenuPolicy(Qt::CustomContextMenu);
		QWidget *widget = row.Widget;
		connect(widget, &QWidget::customContextMenuRequested, this, [this, prop, widget](const QPoint &pos) { showMenu(prop, widget, pos); });
	}
	m_RowOf.insert((int)prop, m_Rows.size());
	m_Rows.append(row);
}

void CNodePage::showLevelsMenu(TNodeProp first, QWidget *widget, const QPoint &pos)
{
	QMenu menu(widget);
	menu.setToolTipsVisible(true);
	QAction *reset = menu.addAction("Reset to Default");
	// offered where it changes something: a level some selected node stores
	bool changes = false;
	QString why;
	for (uint level = 0; level < 3; ++level)
	{
		QString reason;
		if (resetChanges((TNodeProp)((uint)first + level), reason))
			changes = true;
		else if (why.isEmpty())
			why = reason;
	}
	reset->setEnabled(changes);
	reset->setToolTip(changes ? QString("Takes the three levels out of the file: the export uses the defaults again.") : why);
	if (menu.exec(widget->mapToGlobal(pos)) == reset)
		requestLevelsReset(first);
}

bool CNodePage::requestLevelsReset(TNodeProp first)
{
	if (!m_Scene || !isWindLevel(first))
		return false;
	// the nodes that store one of the levels, and the levels stored
	std::vector<quint32> nodes;
	std::vector<TNodeProp> props;
	for (uint level = 0; level < 3; ++level)
	{
		const TNodeProp prop = (TNodeProp)((uint)first + level);
		const std::vector<quint32> storing = storingNodes(prop);
		if (storing.empty())
			continue;
		props.push_back(prop);
		for (quint32 id : storing)
			if (std::find(nodes.begin(), nodes.end(), id) == nodes.end())
				nodes.push_back(id);
	}
	if (props.empty())
		return false;
	QString error;
	const bool taken = m_Scene->resetNodeProps(nodes, props, error);
	if (!taken)
		refused(first, error);
	for (TNodeProp prop : props)
		if (SRow *row = rowOf(prop))
			refreshRow(*row);
	return taken;
}

void CNodePage::showMenu(TNodeProp prop, QWidget *widget, const QPoint &pos)
{
	const SRow *row = rowOf(prop);
	if (!row)
		return;
	QMenu menu(widget);
	menu.setToolTipsVisible(true);
	QAction *reset = menu.addAction("Reset to Default");
	reset->setObjectName("nodeReset");
	QString why;
	bool keepsStored = false;
	const bool changes = resetChanges(prop, why, &keepsStored);
	reset->setEnabled(changes);
	const QString defaultText = NLMTLDOC::nodePropValueText(prop, nodePropDefault(prop));
	if (!changes)
		reset->setToolTip(why);
	else if (keepsStored)
		reset->setToolTip(QString("Sets the default, %1, again: the file keeps this property in one entry with others and cannot take it out alone.").arg(defaultText));
	else
		reset->setToolTip(QString("Takes the value out of the file: the export uses the default, %1, again.").arg(defaultText));
	if (menu.exec(widget->mapToGlobal(pos)) == reset)
		requestReset(prop);
}

bool CNodePage::resetChanges(TNodeProp prop, QString &reason, bool *keepsStored) const
{
	const std::vector<quint32> nodes = storingNodes(prop);
	if (!m_Scene)
	{
		reason = "No model is open.";
		return false;
	}
	if (nodes.empty())
	{
		reason = "Nothing is stored: the export uses the default already.";
		return false;
	}
	return m_Scene->nodePropEditChanges(nodes, prop, nullptr, reason, keepsStored);
}

// ---------------------------------------------------------------------------------------------
// Edits

void CNodePage::send(TNodeProp prop, const CPropValue &value, const SInteraction &interaction)
{
	if (!m_Scene || m_Refreshing)
		return;
	const std::vector<quint32> nodes = nodesOf(prop);
	if (nodes.empty())
		return;
	QString error;
	if (!m_Scene->setNodeProp(nodes, prop, value, interaction, error))
	{
		refused(prop, error);
		return;
	}
	// what the nodes hold now, also after an edit that changed nothing (the text as the file stores it, a number as
	// it reads back, several values that stay several)
	if (SRow *row = rowOf(prop))
		refreshRow(*row);
}

void CNodePage::refused(TNodeProp prop, const QString &error)
{
	if (!error.isEmpty())
		emit hint(error);
	// the control goes back to what the nodes hold
	if (SRow *row = rowOf(prop))
	{
		refreshRow(*row);
		if (row->Widget && !error.isEmpty() && row->Widget->isVisible())
			QToolTip::showText(row->Widget->mapToGlobal(QPoint(0, row->Widget->height())), error, row->Widget);
	}
}

void CNodePage::requestValue(TNodeProp prop, const CPropValue &value)
{
	send(prop, value, SInteraction::single());
}

QString CNodePage::renameQuestionText(const QString &from, const QString &to, const QStringList &consequences)
{
	return QString("Rename '%1' to '%2'? The export changes with the name:\n\n- %3").arg(from, to, consequences.join("\n\n- "));
}

bool CNodePage::requestRename(const QString &name)
{
	if (!m_Scene || m_Nodes.size() != 1)
		return false;
	IEditorScene *const scene = m_Scene;
	const quint32 node = m_Nodes[0];
	const SSceneNode *shown = scene->node(node);
	const QString from = shown ? shown->Name : QString();
	QString error;
	QStringList consequences;
	int general = 0;
	// what the rename would change for the export beyond the name of the node: asked before it is made, when something of it
	// is computed from this file. What is said of every such node (another file may show it as an XRef object, which the
	// tooltip of the field says) does not ask by itself, and is the end of the list when the page asks
	bool taken = scene->checkRenameNode(node, name, error, nullptr, &consequences, &general);
	if (taken && consequences.size() > general)
	{
		bool wanted = false;
		if (m_RenameQuestion)
		{
			wanted = m_RenameQuestion(from, name, consequences);
		}
		else
		{
			// (the names are text of the file: shown as they are)
			QMessageBox box(QMessageBox::Warning, "NeL Material Editor", renameQuestionText(from, name, consequences), QMessageBox::NoButton, window());
			box.setTextFormat(Qt::PlainText);
			QPushButton *rename = box.addButton("Rename", QMessageBox::AcceptRole);
			box.addButton(QMessageBox::Cancel);
			box.exec();
			wanted = box.clickedButton() == rename;
		}
		// (the question ran the event loop: the page may show another node by now)
		if (m_Scene != scene || m_Nodes.size() != 1 || m_Nodes[0] != node)
			return false;
		if (!wanted)
		{
			// the field shows the name the node has
			m_Name->setModified(false);
			refreshHeader();
			return false;
		}
	}
	if (taken)
	{
		// the header refreshed by the step shows the name the node has now
		m_Renaming = true;
		taken = scene->renameNode(node, name, error);
		m_Renaming = false;
	}
	refreshHeader();
	if (!taken)
	{
		// said in the status bar and at the field, which shows the name the node has
		if (!error.isEmpty())
		{
			emit hint(error);
			if (m_Name->isVisible())
				QToolTip::showText(m_Name->mapToGlobal(QPoint(0, m_Name->height())), error, m_Name);
		}
		return false;
	}
	return true;
}

void CNodePage::commitName()
{
	if (m_Name->isReadOnly() || !m_Name->isModified() || !m_Scene || m_Nodes.size() != 1)
		return;
	const QString text = m_Name->text();
	m_Name->setModified(false);
	const SSceneNode *node = m_Scene->node(m_Nodes[0]);
	if (!node || text == node->Name)
		return;
	requestRename(text);
}

void CNodePage::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	// another theme: the colours of the header's lines, and those the rows put in their tooltips and their lists
	if (event->type() == QEvent::PaletteChange && m_Built)
	{
		refreshHeader();
		refreshRows();
	}
}

bool CNodePage::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_Name && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape && m_Name->isModified())
	{
		// Esc gives the name back
		m_Name->setModified(false);
		refreshHeader();
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

std::vector<quint32> CNodePage::storingNodes(TNodeProp prop) const
{
	std::vector<quint32> nodes;
	for (quint32 id : nodesOf(prop))
	{
		const CNodePropValues *values = m_Scene ? m_Scene->nodeProps(id) : nullptr;
		if (values && values->state(prop).Stored)
			nodes.push_back(id);
	}
	return nodes;
}

QString CNodePage::rowNote(TNodeProp prop, bool consequence) const
{
	if (!m_Scene)
		return QString();
	const std::vector<quint32> nodes = nodesOf(prop);
	QString first;
	bool same = true;
	QStringList noted;
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		const QString text = consequence ? m_Scene->nodePropConsequence(nodes[i], prop) : m_Scene->nodePropNote(nodes[i], prop);
		if (i == 0)
			first = text;
		same = same && text == first;
		if (!text.isEmpty())
			noted << QString("'%1'").arg(m_Scene->node(nodes[i])->Name);
	}
	if (same)
		return first;
	// the nodes it concerns, by their number and the first of their names (the tooltip of a row has room for a line)
	const int named = 3;
	QString names = QStringList(noted.mid(0, named)).join(", ");
	if (noted.size() > named)
		names += QString(" and %1 more").arg(noted.size() - named);
	const bool all = noted.size() == (int)nodes.size();
	const QString on = all ? QString("on each of the %1 selected nodes, but not the same on all").arg(nodes.size())
	                       : QString("on %1 of the %2 selected nodes").arg(noted.size()).arg(nodes.size());
	const QString select = noted.size() == 1 ? QString("Select it alone") : QString("Select one of them alone");
	return consequence ? QString("What the export makes of this value has a note %1: %2. %3 to read it.").arg(on, names, select)
	                   : QString("The export of this file does not follow a change of this property, or not wholly, %1: %2. %3 for what the export "
	                             "leaves out.")
	                         .arg(on, names, select);
}

void CNodePage::requestReset(TNodeProp prop)
{
	// the nodes the row is about (its tooltip counts them): a node of another kind that stores the row is in the list of
	// the stored properties without effect, with Remove
	const std::vector<quint32> nodes = storingNodes(prop);
	if (!m_Scene || nodes.empty())
		return;
	QString error;
	if (!m_Scene->resetNodeProp(nodes, prop, error))
	{
		refused(prop, error);
		return;
	}
	if (SRow *row = rowOf(prop))
		refreshRow(*row);
}

void CNodePage::onNodePropsChanged(const QList<quint32> &nodes)
{
	for (quint32 id : nodes)
	{
		if (std::find(m_Nodes.begin(), m_Nodes.end(), id) != m_Nodes.end())
		{
			refreshHeader();
			refreshRows();
			refreshUnread();
			return;
		}
	}
	// the names the scene uses for its groups are offered by the rows of the selected nodes
	if (rowOf(InstanceGroup) || rowOf(SoundGroup))
		refreshRows();
}

// ---------------------------------------------------------------------------------------------
// Showing

void CNodePage::refresh()
{
	const std::vector<quint32> before = m_Nodes;
	m_Nodes.clear();
	uint32 kinds = 0;
	bool props = false;
	if (m_Scene)
	{
		for (quint32 id : m_Scene->selectedNodes())
		{
			const SSceneNode *n = m_Scene->node(id);
			if (!n)
				continue;
			m_Nodes.push_back(id);
			kinds |= n->PropKinds;
			props = props || m_Scene->nodeProps(id) != nullptr;
		}
	}
	// a scene whose nodes carry no properties shows the header alone
	if (!props)
		kinds = 0;
	if (kinds != m_BuiltKinds)
		buildRollouts(kinds);
	m_Placeholder->setVisible(m_Nodes.empty());
	m_Name->setVisible(!m_Nodes.empty());
	m_Kind->setVisible(!m_Nodes.empty());
	m_ExportRow->setVisible(!m_Nodes.empty());
	// (without a row to show its place stays: the section is at the bottom)
	m_Stack->setVisible(!m_Nodes.empty());
	// what the export makes of a node is always said
	m_Split->setInfoShown(!m_Nodes.empty());
	// a name typed for other nodes is not one of these
	if (m_Nodes != before)
		m_Name->setModified(false);
	refreshHeader();
	refreshRows();
	refreshUnread();
}

void CNodePage::refreshHeader()
{
	if (!m_Scene || m_Nodes.empty())
	{
		m_Name->clear();
		m_Name->setModified(false);
		m_Name->setReadOnly(true);
		m_Name->setFrame(false);
		m_Name->setToolTip(QString());
		m_Kind->clear();
		m_Export->clear();
		m_MessageText.clear();
		m_NoteList->setNotes(QVector<SNote>());
		setNoticeLevel(ProblemInformation);
		return;
	}
	const SSceneNode *first = m_Scene->node(m_Nodes[0]);
	QStringList names, classes, exports, exportLabels;
	bool exportProblem = false;
	for (quint32 id : m_Nodes)
	{
		const SSceneNode *n = m_Scene->node(id);
		names << n->Name;
		// (an import gives the classes of its nodes as words: "mesh")
		const QString className = n->ClassName.left(1).toUpper() + n->ClassName.mid(1);
		if (!classes.contains(className))
			classes << className;
		if (!exports.contains(n->ExportText))
			exports << n->ExportText;
		const QString label = n->ExportLabel.isEmpty() ? n->ExportText : n->ExportLabel;
		if (!exportLabels.contains(label))
			exportLabels << label;
		exportProblem = exportProblem || (n->Export & NLMTLDOC::ExportNoShape) != 0 || (n->HelperProblems & NLMTLDOC::SceneHelperParticles) != 0;
	}
	// the name of one node is a field when the node takes a new name; a name being typed stays until it is taken or dropped
	QString renameReason;
	const bool renamable = m_Nodes.size() == 1 && m_Scene->canRenameNode(m_Nodes[0], renameReason);
	if (m_Renaming || !(m_Name->hasFocus() && m_Name->isModified() && renamable))
	{
		if (m_Nodes.size() == 1)
			m_Name->setText(first->Name);
		else
			m_Name->setText(QString("%1 nodes: %2%3").arg(m_Nodes.size()).arg(QStringList(names.mid(0, 3)).join(", "), names.size() > 3 ? QString(", ...") : QString()));
		m_Name->setModified(false);
		m_Name->setCursorPosition(0);
	}
	m_Name->setReadOnly(!renamable);
	m_Name->setFrame(renamable);
	// a name that cannot be typed reads as a title, on the page's own background (as the name of a material)
	QPalette field = m_Name->palette();
	field.setColor(QPalette::Base, renamable ? palette().color(QPalette::Base) : palette().color(QPalette::Window));
	m_Name->setPalette(field);
	if (m_Nodes.size() > 1)
		m_Name->setToolTip(names.join("\n"));
	else
		m_Name->setToolTip(renamable ? QString("The name of the node: type another one and press Enter to rename it (one undo step; the LOD lists, radial normal "
		                                       "groups and bone scales that name the node follow it, and a rename that changes more for the export of this "
		                                       "file than the name asks first), Esc gives the name back. A file that shows the node as an XRef object "
		                                       "finds it by its name: the editor does not see such files, and their export no longer finds a node that "
		                                       "was renamed.")
		                             : renameReason);
	m_Kind->setText(classes.size() == 1 ? classes[0] : QString("%1 kinds").arg(classes.size()));
	m_Kind->setToolTip(classes.size() > 1 ? classes.join("\n") : QString());
	const QString exportLine = NLMTLUI::shortWords(exportLabels.size() == 1 ? QString("Export: %1").arg(exportLabels[0]) : QString("Export: differs between the %1 nodes").arg(m_Nodes.size()));
	m_Export->setText(exportLine);
	const bool more = exports.size() > 1 || exportLine != "Export: " + exports[0];
	m_Export->setToolTip(more ? exports.join("\n") : QString());
	m_ExportMark->setPixmap(CNoteList::mark(exportProblem ? ProblemWarning : ProblemInformation, palette()));
	m_ExportMark->setToolTip(m_Export->toolTip());
	m_ExportMark->setVisible(exportProblem || more);

	// what is wrong with the properties, why the nodes take no edit, what to know about nodes of this kind
	QStringList plain;
	QVector<SNote> notes;
	const auto say = [&plain, &notes](const SNote &note) {
		if (plain.contains(note.full()))
			return;
		plain << note.full();
		notes << note;
	};
	// why the view draws nothing for a node it draws a helper for (a PACS primitive the export does not write), with the remedy
	for (quint32 id : m_Nodes)
	{
		const QString &problem = m_Scene->node(id)->HelperProblem;
		if (!problem.isEmpty())
			say(SNote(ProblemWarning, "Not drawn in the view", problem));
	}
	// what to know of the name of one node (an Instance shape that names the shape of the name it had)
	if (m_Nodes.size() == 1)
	{
		for (const QString &note : m_Scene->nodeNameNotes(m_Nodes[0]))
			say(SNote(ProblemWarning, note));
	}
	for (quint32 id : m_Nodes)
	{
		for (const NLMTLDOC::SNodePropProblem &problem : m_Scene->nodePropProblems(id))
		{
			say(SNote(problem.Severity == NLMTLDOC::SeverityError ? ProblemError : ProblemWarning,
			    m_Nodes.size() > 1 ? QString("'%1': %2").arg(m_Scene->node(id)->Name, problem.Text) : problem.Text));
		}
	}
	QString why;
	if (m_Scene->nodeProps(m_Nodes[0]) == nullptr)
	{
		// what the kind of file is to the properties of its nodes
		if (m_Scene->canEditNodeProp(m_Nodes[0], InstanceName, why) || why.isEmpty())
			why = "This model has no NeL properties on its nodes to edit.";
		say(SNote(ProblemInformation, "No NeL properties to edit", why));
	}
	else if (!m_Scene->canEditNodeProp(m_Nodes[0], InstanceName, why) && !why.isEmpty() && !m_Scene->isFileReadOnly())
	{
		// (a file that is read-only on disk is said once, above the view)
		say(readOnlyNote(why));
	}
	// the rows the export of this file does not follow, or not wholly, and those whose value the export makes something of that
	// the row does not show
	int noted = 0, consequences = 0;
	for (const SRow &row : m_Rows)
	{
		noted += rowNote(row.Prop, false).isEmpty() ? 0 : 1;
		consequences += rowNote(row.Prop, true).isEmpty() ? 0 : 1;
	}
	// (it matters once one of the nodes has an edit: until then the export writes what the file holds)
	bool edited = false;
	for (quint32 id : m_Nodes)
		edited = edited || m_Scene->nodePropsEdited(id);
	if (noted)
		say(SNote(edited ? ProblemWarning : ProblemInformation, noted == 1 ? QString("The export does not follow 1 property wholly") : QString("The export does not follow %1 properties wholly").arg(noted),
		    noted == 1 ? QString("One property shown here has its caption in the color of a warning: the export of this file does not follow a change "
		                         "of it, or not wholly. Its tooltip says what the export leaves out.")
		               : QString("%1 of the properties shown here have their caption in the color of a warning: the export of this file does not "
		                         "follow a change of them, or not wholly. The tooltip of each says what the export leaves out.")
		                     .arg(noted)));
	if (consequences)
		say(SNote(ProblemInformation, consequences == 1 ? QString("1 property has a note (caption underlined)") : QString("%1 properties have a note (caption underlined)").arg(consequences),
		    consequences == 1 ? QString("One property shown here has its caption underlined: the export follows a change of it, and its "
		                                "tooltip says what the export makes of its value.")
		                      : QString("%1 of the properties shown here have their caption underlined: the export follows a change of "
		                                "them, and the tooltip of each says what the export makes of its value.")
		                            .arg(consequences)));
	for (quint32 id : m_Nodes)
	{
		if (m_Scene->node(id)->Kind != NLMTLDOC::SceneNodePatch)
			continue;
		say(SNote(ProblemInformation, "A landscape patch: edit it in the Zone Painter"));
		break;
	}
	m_MessageText = plain.join("\n");
	m_NoteList->setNotes(notes);
	TProblemLevel worst = exportProblem ? ProblemWarning : ProblemInformation;
	for (const SNote &note : notes)
		worst = qMax(worst, note.Level);
	setNoticeLevel(worst);
}

void CNodePage::setNoticeLevel(TProblemLevel level)
{
	if (level == m_NoticeLevel)
		return;
	m_NoticeLevel = level;
	emit noticeLevelChanged(level);
}

void CNodePage::refreshRows()
{
	if (!m_Scene || m_Nodes.empty())
		return;
	for (SRow &row : m_Rows)
		refreshRow(row);
	// a rollout that is about a part of the selected nodes says so in its title bar
	for (int i = 0; i < m_Stack->count(); ++i)
	{
		NLMTLUI::CRollout *rollout = m_Stack->rolloutAt(i);
		const uint r = rollout->objectName().section(':', 1).toUInt();
		int reads = 0;
		for (quint32 node : m_Nodes)
		{
			bool any = false;
			for (const SRow &row : m_Rows)
				any = any || (nodePropDesc(row.Prop).Rollout == (TRollout)r && NLMTLDOC::nodePropApplies(*m_Scene->node(node), row.Prop));
			reads += any ? 1 : 0;
		}
		const bool part = reads < (int)m_Nodes.size();
		rollout->setRemark(part ? QString("%1 of %2 nodes").arg(reads).arg(m_Nodes.size()) : QString(), QString("Read on %1 of the %2 selected nodes.").arg(reads).arg(m_Nodes.size()));
	}
}

void CNodePage::refreshRow(SRow &row)
{
	const TNodeProp prop = row.Prop;
	const SNodePropDesc &desc = nodePropDesc(prop);
	const std::vector<quint32> nodes = nodesOf(prop);
	SRowState state;
	state.Shown = true;
	state.Nodes = (int)nodes.size();
	// the values of the nodes, each once, with how many nodes hold it
	std::vector<std::pair<CPropValue, int>> values;
	for (quint32 id : nodes)
	{
		const CNodePropValues *of = m_Scene->nodeProps(id);
		if (!of)
			continue;
		state.Stored += of->state(prop).Stored ? 1 : 0;
		const CPropValue value = of->value(prop);
		bool known = false;
		for (std::pair<CPropValue, int> &v : values)
		{
			if (v.first == value)
			{
				++v.second;
				known = true;
				break;
			}
		}
		if (!known)
			values.push_back(std::make_pair(value, 1));
	}
	state.Mixed = values.size() > 1;
	const CPropValue def = nodePropDefault(prop);
	const CPropValue shown = values.empty() ? def : values[0].first;

	QString reason;
	bool enabled = !nodes.empty() && m_Scene->canEditNodeProp(nodes[0], prop, reason);
	if (enabled)
	{
		// a rule of the dialog greys a row that does nothing for these values; a row that holds something else than its
		// default stays in reach, so that it can be put right
		const QString rule = ruleReason(prop);
		if (!rule.isEmpty() && !state.Mixed && shown == def)
		{
			enabled = false;
			reason = rule;
		}
	}
	state.Enabled = enabled;
	state.Reason = enabled ? QString() : reason;

	QStringList tip;
	tip << paragraph(QString("%1 (%2)").arg(NLMTLDOC::nodePropLabel(prop), QString::fromLatin1(desc.Key)));
	if (state.Mixed)
	{
		QStringList several;
		for (size_t i = 0; i < values.size() && i < 5; ++i)
			several << QString("%1 (%2 %3)").arg(NLMTLDOC::nodePropValueText(prop, values[i].first)).arg(values[i].second).arg(values[i].second == 1 ? "node" : "nodes");
		if (values.size() > 5)
			several << QString("and %1 more").arg(values.size() - 5);
		tip << paragraph(QString("Several values: %1.").arg(several.join(", ")));
	}
	const QString defaultText = NLMTLDOC::nodePropValueText(prop, def);
	if (state.Stored == 0)
		tip << paragraph("Not stored in the file: the export uses this default.");
	else if (state.Stored < state.Nodes)
		tip << paragraph(QString("Stored on %1 of the %2 nodes; the others export with the default, %3.").arg(state.Stored).arg(state.Nodes).arg(defaultText));
	if (state.Stored > 0 && row.Caption)
		tip << paragraph(QString("Reset to Default, in the menu of a right click on %1, gives back the default the export uses, %2.")
		        .arg(row.Kind == SRow::Check ? QString("the box") : QString("the caption"), defaultText));
	const QColor redColor = NLMTLUI::severityColour(palette(), NLMTLUI::TSeverity::Error);
	const QColor amberColor = NLMTLUI::severityColour(palette(), NLMTLUI::TSeverity::Warning);
	QStringList problems;
	// the problems of the row by the name they are about (a name of the LOD list)
	std::vector<NLMTLDOC::SNodePropProblem> named;
	for (quint32 id : nodes)
	{
		for (const NLMTLDOC::SNodePropProblem &problem : m_Scene->nodePropProblems(id))
		{
			if (problem.Prop != prop || problems.contains(problem.Text))
				continue;
			problems << problem.Text;
			named.push_back(problem);
			tip << QString("<p style=\"color:%1\">%2</p>")
			           .arg((problem.Severity == NLMTLDOC::SeverityError ? redColor : amberColor).name(), problem.Text.toHtmlEscaped());
		}
	}
	// what the export does not follow of a change of the row, and what it makes of its value, on each of the nodes
	const QString note = rowNote(prop, false);
	if (!note.isEmpty())
		tip << QString("<p style=\"color:%1\">%2</p>").arg(amberColor.name(), note.toHtmlEscaped());
	state.Note = note;
	state.Consequence = rowNote(prop, true);
	if (!state.Consequence.isEmpty())
		tip << paragraph(state.Consequence);
	if (!enabled && !reason.isEmpty())
		tip << paragraph(reason);
	state.ToolTip = tip.join(QString());
	row.State = state;

	m_Refreshing = true;
	const QString several = QStringLiteral("(several values)");
	switch (row.Kind)
	{
	case SRow::Check: {
		QCheckBox *box = static_cast<QCheckBox *>(row.Widget);
		box->setTristate(state.Mixed);
		box->setCheckState(state.Mixed ? Qt::PartiallyChecked : (shown.asBool() ? Qt::Checked : Qt::Unchecked));
		break;
	}
	case SRow::Spinner: {
		CSpinner *spinner = static_cast<CSpinner *>(row.Widget);
		if (!spinner->isInteracting())
		{
			// several values: the spinner starts from the first, and the first typed is an edit of all of them
			spinner->setValue(row.Integer ? (double)shown.asInt() : (double)shown.asFloat());
			spinner->setMixed(state.Mixed);
			spinner->lineEdit()->setPlaceholderText(state.Mixed ? several : QString());
		}
		break;
	}
	case SRow::DropDown: {
		QComboBox *combo = static_cast<QComboBox *>(row.Widget);
		const bool listed = !state.Mixed && shown.asInt() >= 0 && shown.asInt() < combo->count();
		// a number the list has no caption for is shown as it is stored
		combo->setPlaceholderText(state.Mixed ? QStringLiteral("(several)") : (listed ? QString() : QString::number(shown.asInt())));
		combo->setCurrentIndex(listed ? shown.asInt() : -1);
		break;
	}
	case SRow::TextChoice: {
		QComboBox *combo = static_cast<QComboBox *>(row.Widget);
		if (prop == InstanceGroup || prop == SoundGroup)
		{
			// the names the nodes of the scene use
			QStringList names;
			for (quint32 id : m_Scene->nodeIds())
			{
				const CNodePropValues *of = m_Scene->nodeProps(id);
				const QString name = of ? fromStd(of->value(prop).asString()) : QString();
				if (!name.isEmpty() && !names.contains(name))
					names << name;
			}
			names.sort(Qt::CaseInsensitive);
			QStringList has;
			for (int i = 0; i < combo->count(); ++i)
				has << combo->itemText(i);
			if (has != names)
			{
				combo->clear();
				combo->addItems(names);
			}
		}
		row.ShownText = state.Mixed ? QString() : fromStd(shown.asString());
		combo->setEditText(row.ShownText);
		combo->lineEdit()->setPlaceholderText(state.Mixed ? several : QString());
		break;
	}
	case SRow::Text: {
		QLineEdit *edit = static_cast<QLineEdit *>(row.Widget);
		row.ShownText = state.Mixed ? QString() : fromStd(shown.asString());
		edit->setText(row.ShownText);
		edit->setPlaceholderText(state.Mixed ? several : QString());
		break;
	}
	case SRow::Color: {
		CColorSwatch *swatch = static_cast<CColorSwatch *>(row.Widget);
		if (!swatch->isBeingEdited())
		{
			swatch->setColor(QColor(shown.asColor().R, shown.asColor().G, shown.asColor().B));
			swatch->setMixed(state.Mixed);
		}
		break;
	}
	case SRow::Lod: {
		CLodList *list = static_cast<CLodList *>(row.Widget);
		const int at = list->List->currentRow();
		list->List->clear();
		for (const std::string &name : shown.asStringList())
		{
			QListWidgetItem *item = new QListWidgetItem(fromStd(name), list->List);
			// a name no node has (amber), several have or that leads back to the node (red): said on the name
			QStringList about;
			bool error = false;
			for (const NLMTLDOC::SNodePropProblem &problem : named)
			{
				if (problem.Name != fromStd(name))
					continue;
				about << problem.Text;
				error = error || problem.Severity == NLMTLDOC::SeverityError;
			}
			if (about.isEmpty())
				continue;
			item->setForeground(error ? redColor : amberColor);
			item->setToolTip(about.join("\n"));
		}
		list->List->setCurrentRow(std::min(at, list->List->count() - 1));
		const bool full = shown.asStringList().size() >= LodNamesMax;
		const QString first = nodes.empty() ? QString() : m_Scene->node(nodes[0])->Name;
		list->List->setEnabled(enabled && !state.Mixed);
		list->Remove->setEnabled(enabled && !state.Mixed && list->List->count() > 0);
		list->Up->setEnabled(enabled && !state.Mixed && list->List->count() > 1);
		list->Down->setEnabled(enabled && !state.Mixed && list->List->count() > 1);
		list->Add->setEnabled(enabled && nodes.size() > 1 && !full);
		list->Add->setToolTip(full ? QString("A LOD list holds %1 names at most.").arg(LodNamesMax)
		                           : (nodes.size() > 1 ? QString("Adds the other selected nodes to the LOD list of '%1', the first selected node.").arg(first)
		                                               : QString("Select this node first and its LOD meshes after it (Ctrl+click in the Scene panel), then Add Selected.")));
		list->Same->setVisible(state.Mixed);
		list->Same->setEnabled(enabled);
		list->Same->setText(QString("Make the Same as '%1'").arg(first));
		list->Same->setToolTip(QString("The selected nodes hold different LOD lists; the list shown is that of '%1'. This gives its list to all of them.").arg(first));
		break;
	}
	}
	m_Refreshing = false;
	if (row.Kind != SRow::Lod)
		row.Widget->setEnabled(enabled);
	row.Widget->setToolTip(state.ToolTip);
	if (row.Caption)
	{
		row.Caption->setToolTip(state.ToolTip);
		// a value that is not stored is the default of the export; a value the export makes something of that the row does not
		// show has its caption underlined (the tooltip says what, the header of the page that there are such rows)
		QFont font = row.Caption->font();
		if (font.italic() != (state.Stored == 0) || font.underline() != !state.Consequence.isEmpty())
		{
			font.setItalic(state.Stored == 0);
			font.setUnderline(!state.Consequence.isEmpty());
			row.Caption->setFont(font);
		}
		// a row the export of this file does not follow, or not wholly: its caption in the color of a warning (the
		// tooltip says what the export leaves out, the header of the page that there are such rows)
		if (row.Caption->property("nlNoted").toBool() != !state.Note.isEmpty())
		{
			row.Caption->setProperty("nlNoted", !state.Note.isEmpty());
			// (the amber of the theme in force: made again at a change of the palette)
			NLMTLUI::TDerivePalette marked;
			if (!state.Note.isEmpty())
			{
				marked = [](const QPalette &inherited, QPalette &own) {
					const QColor amber = NLMTLUI::severityColour(inherited, NLMTLUI::TSeverity::Warning);
					own.setColor(QPalette::WindowText, amber);
					own.setColor(QPalette::ButtonText, amber);
				};
			}
			NLMTLUI::setDerivedPalette(row.Caption, marked);
		}
	}
}

void CNodePage::refreshUnread()
{
	// the values the nodes store of rows the export does not read on them, by row
	std::map<TNodeProp, std::vector<quint32>> unread;
	int count = 0;
	if (m_Scene)
	{
		for (quint32 id : m_Nodes)
		{
			const SSceneNode *n = m_Scene->node(id);
			const CNodePropValues *values = m_Scene->nodeProps(id);
			if (!n || !values)
				continue;
			for (TNodeProp prop : values->storedProps())
			{
				if (NLMTLDOC::nodePropApplies(*n, prop))
					continue;
				unread[prop].push_back(id);
				++count;
			}
		}
	}
	while (QLayoutItem *item = m_UnreadLayout->takeAt(0))
	{
		delete item->widget();
		delete item;
	}
	m_UnreadRow->setVisible(count > 0);
	m_UnreadList->setVisible(count > 0 && m_UnreadOpen);
	if (count == 0)
		return;
	const QString on = m_Nodes.size() == 1 ? NLMTLDOC::nodePropKindWords(*m_Scene->node(m_Nodes[0])) : QString("the nodes that store them");
	m_UnreadLabel->setText(count == 1 ? QString("1 stored property has no effect on %1.").arg(m_Nodes.size() == 1 ? on : QString("the node that stores it"))
	                                  : QString("%1 stored properties have no effect on %2.").arg(count).arg(on));
	m_UnreadLabel->setToolTip("The export does not read these properties on a node of this kind. They stay in the file until they are removed.");
	m_UnreadButton->setText(m_UnreadOpen ? "Hide" : "Show");
	if (!m_UnreadOpen)
		return;
	for (const std::pair<const TNodeProp, std::vector<quint32>> &entry : unread)
	{
		const TNodeProp prop = entry.first;
		const std::vector<quint32> nodes = entry.second;
		QWidget *line = new QWidget(m_UnreadList);
		QHBoxLayout *layout = new QHBoxLayout(line);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(4);
		QString value;
		for (quint32 id : nodes)
		{
			const QString one = NLMTLDOC::nodePropValueText(prop, m_Scene->nodeProps(id)->value(prop));
			value = value.isEmpty() || value == one ? one : QString("(several values)");
		}
		NLMTLUI::CElidedLabel *label = new NLMTLUI::CElidedLabel(
		    QString("%1, %2: %3%4").arg(QString::fromUtf8(rolloutName(nodePropDesc(prop).Rollout)), NLMTLDOC::nodePropLabel(prop), value, nodes.size() > 1 ? QString(" (%1 nodes)").arg(nodes.size()) : QString()),
		    line);
		QPushButton *remove = new QPushButton("Remove", line);
		remove->setObjectName(QString("nodeUnreadRemove:%1").arg(QString::fromLatin1(nodePropDesc(prop).Key)));
		remove->setAutoDefault(false);
		// offered where it changes something, else disabled with the reason (a property the file keeps in one entry with
		// others, at its default: it stays in this list)
		QString why;
		bool keepsStored = false;
		remove->setEnabled(m_Scene->nodePropEditChanges(nodes, prop, nullptr, why, &keepsStored));
		remove->setToolTip(!remove->isEnabled()
		        ? why
		        : (keepsStored ? QString("Sets the default again: the file keeps this property in one entry with others and cannot take it out alone.")
		                       : QString("Takes the value out of the file.")));
		layout->addWidget(label, 1);
		layout->addWidget(remove);
		m_UnreadLayout->addWidget(line);
		connect(remove, &QPushButton::clicked, this, [this, prop, nodes]() {
			QString error;
			if (m_Scene && !m_Scene->resetNodeProp(nodes, prop, error) && !error.isEmpty())
				emit hint(error);
		});
	}
}
