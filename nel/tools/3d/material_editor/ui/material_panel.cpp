/**
 * \file material_panel.cpp
 * \brief The Material panel: the rollouts of the selected material, with Revert and Save.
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

#include "ui/material_panel.h"
#include "ui/edit_interfaces.h"
#include "ui/info_split.h"
#include "ui/material_rollouts.h"
#include "ui/note_list.h"
#include "widgets/derived_palette.h"
#include "widgets/elided_label.h"
#include "widgets/rollout.h"
#include "widgets/rollout_layout.h"
#include "widgets/wrapping_label.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolTip>
#include <QVBoxLayout>

namespace {

/// The forms a folder takes in a message: forward slashes and native separators.
QStringList folderForms(const QString &folder)
{
	QStringList forms;
	if (folder.isEmpty())
		return forms;
	const QString slash = QDir::fromNativeSeparators(folder);
	forms << (slash.endsWith('/') ? slash : slash + "/");
	const QString native = QDir::toNativeSeparators(forms.first());
	if (native != forms.first())
		forms << native;
	return forms;
}

} // namespace

CMaterialPanel::CMaterialPanel(NLMTLUI::IRolloutStateStore *store, QWidget *parent, double scale)
    : QWidget(parent)
{
	QVBoxLayout *layout = new QVBoxLayout(this);
	layout->setContentsMargins(4, 4, 4, 4);
	layout->setSpacing(4);

	// the name of the material, which renames it where the document allows it, and where a sub-material is
	QHBoxLayout *titleRow = new QHBoxLayout();
	titleRow->setSpacing(4);
	m_NameEdit = new QLineEdit(this);
	m_NameEdit->setObjectName("materialName");
	QFont font = m_NameEdit->font();
	font.setBold(true);
	m_NameEdit->setFont(font);
	m_NameEdit->installEventFilter(this);
	// (names of any length: neither this nor the line under it widens the panel)
	m_TitleContext = new NLMTLUI::CElidedLabel(QString(), this);
	m_TitleContext->setObjectName("materialTitleContext");
	m_TitleContext->setElideMode(Qt::ElideMiddle);
	// (as high with its frame as without it: the rollouts under it stay where they are)
	m_NameEdit->setFixedHeight(m_NameEdit->sizeHint().height());
	titleRow->addWidget(m_NameEdit, 1);
	titleRow->addWidget(m_TitleContext);
	layout->addLayout(titleRow);
	connect(m_NameEdit, &QLineEdit::editingFinished, this, &CMaterialPanel::commitName);
	m_Placeholder = new QLabel("Select a material in the Materials panel or in the view.", this);
	m_Placeholder->setObjectName("materialPlaceholder");
	m_Placeholder->setWordWrap(true);
	m_Placeholder->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	m_Placeholder->setForegroundRole(QPalette::PlaceholderText);
	layout->addWidget(m_Placeholder);

	// the rollouts right under the name, whatever the material is; what there is to say of it is in a section under them
	m_Stack = new NLMTLUI::CRolloutStack(this);
	m_Stack->setObjectName("rolloutScroll");
	m_Stack->setName("material");
	m_Stack->setStateStore(store);
	// the rollouts take the width of the panel when it is wider than the legacy one
	m_Stack->setFillWidth(true);
	m_Stack->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	// Qt's device independent pixels are the pixels of the legacy rollouts: the display scale is the
	// device pixel ratio, which Qt applies (a scale from the logical dots per inch would apply it twice
	// where Qt divides them by a scale factor)
	const double layoutScale = scale > 0.0 ? scale : 1.0;
	m_Rollouts = new CMaterialRollouts(m_Stack, layoutScale, this);
	// wider than the legacy rollout up to the point where the longest texts of the script fit; a wider
	// panel keeps the rollouts at the left, dense as they were
	m_Stack->setMaximumContentWidth(qRound(NLMTLUI::CRolloutLayout::LegacyWidth * MaximumWidthFactor * layoutScale) + 8);
	m_Split = new CInfoSplit("material", "Notes", m_Stack, this);
	layout->addWidget(m_Split, 1);
	// never narrower than a rollout with the scroll bar beside it, also while no material is shown: no rollout is cut
	// or scrolls sideways, and the least width of the panel does not change with what it shows
	layout->addStrut(m_Stack->widthForContent(qRound(NLMTLUI::CRolloutLayout::LegacyWidth * layoutScale)) + 2 * m_Split->frameWidth());

	// the section: a line for each thing to say of the material, the most serious first
	QVBoxLayout *info = m_Split->infoLayout();
	m_NoteList = new CNoteList("materialMessage", this);
	info->addWidget(m_NoteList);
	// a Standard material edited in place: what the export makes of it
	m_StandardInfo = new CNoteList("standardInfo", this);
	info->addWidget(m_StandardInfo);
	// a Standard material: the conversion, when the document can make it
	m_Convert = new QPushButton("Convert to NeL Material", this);
	m_Convert->setObjectName("convertButton");
	m_Convert->hide();
	info->addWidget(m_Convert, 0, Qt::AlignLeft);
	connect(m_Convert, &QPushButton::clicked, this, [this]() {
		if (m_Target)
			m_Target->requestConvertToNel();
	});
	// where the material is used: on which nodes, in which Multi/Sub-Object, or held by something else
	m_Use = new NLMTLUI::CWrappingLabel(QString(), this);
	m_Use->setObjectName("materialUse");
	m_Use->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_Use->setForegroundRole(QPalette::PlaceholderText);
	m_Use->hide();
	info->addWidget(m_Use);

	// where the model keeps its NeL data: a choice of the model
	m_StorageRow = new QWidget(this);
	m_StorageRow->setObjectName("storageRow");
	QHBoxLayout *storage = new QHBoxLayout(m_StorageRow);
	storage->setContentsMargins(0, 0, 0, 0);
	storage->setSpacing(4);
	QLabel *storageLabel = new QLabel("NeL data:", m_StorageRow);
	m_StorageSelector = new QComboBox(m_StorageRow);
	m_StorageSelector->setObjectName("storageSelector");
	m_StorageSelector->addItem("in file");
	m_StorageSelector->addItem("sidecar");
	m_StorageSelector->setSizeAdjustPolicy(QComboBox::AdjustToContents);
	storageLabel->setBuddy(m_StorageSelector);
	storage->addWidget(storageLabel);
	storage->addWidget(m_StorageSelector);
	storage->addStretch(1);
	info->addWidget(m_StorageRow);
	connect(m_StorageSelector, QOverload<int>::of(&QComboBox::activated), this, [this](int index) { emit storageRequested(index == 0); });
	m_StorageNote = new CNoteList("storageNote", this);
	info->addWidget(m_StorageNote);
	m_StorageRow->hide();

	info->addStretch(1);
	updateState();
}

void CMaterialPanel::setPathBase(const QString &root, const QString &graphics)
{
	m_Root = root;
	m_Graphics = graphics;
	updateState();
}

QString CMaterialPanel::shortenPaths(const QString &text) const
{
	// a path inside the graphics folder relative to it, one elsewhere in the project relative to the root
	QString shortened = text;
	// a named list: the range of a loop over 'QStringList() << ...' would be the temporary that ends before it
	const QStringList folders = QStringList() << m_Graphics << m_Root;
	for (const QString &folder : folders)
	{
		for (const QString &form : folderForms(folder))
			shortened.replace(form, QString(), Qt::CaseInsensitive);
	}
	return shortened;
}

CMaterialPanel::~CMaterialPanel()
{
}

void CMaterialPanel::setTarget(IMaterialEditTarget *target)
{
	if (m_Target)
		disconnect(m_Target, nullptr, this, nullptr);
	// a name typed for another material is not this one's
	if (target != m_Target)
		m_NameEdit->setModified(false);
	m_Target = target;
	if (target)
	{
		connect(target, &IMaterialEditTarget::stateChanged, this, &CMaterialPanel::updateState);
		connect(target, &IMaterialEditTarget::paramsChanged, this, &CMaterialPanel::updateState);
		connect(target, &IMaterialEditTarget::editRefused, this, [this](const QString &reason) {
			// a name the document refused: the field says why beside it
			if (m_Renaming && m_NameEdit->isVisible() && !reason.isEmpty())
				QToolTip::showText(m_NameEdit->mapToGlobal(m_NameEdit->rect().bottomLeft()), reason, m_NameEdit);
		});
		connect(target, &QObject::destroyed, this, [this]() { setTarget(nullptr); });
	}
	m_Rollouts->setTarget(target);
	updateState();
}

void CMaterialPanel::setSaveNotes(const QStringList &lines)
{
	m_SaveNotes = lines;
	updateState();
}

void CMaterialPanel::updateState()
{
	QStringList lines;
	QVector<SNote> notes;
	QString viewWords;
	const QString view = m_Target ? m_Target->viewText(&viewWords) : QString();
	m_AnyNote = false;
	if (m_Target)
	{
		const QString reason = m_Target->readOnlyReason();
		const QStringList problems = m_Target->problems();
		const QVector<int> levels = m_Target->problemLevels();
		const QStringList labels = m_Target->problemLabels();
		// (the full messages of the path rules)
		const QStringList details = m_Target->problemDetails();
		// (a file that is read-only on disk is said once, above the view)
		if (!reason.isEmpty() && !m_Target->isFileReadOnly())
		{
			lines << shortenPaths(reason);
			notes << readOnlyNote(reason);
			m_AnyNote = true;
		}
		// a material of another class that cannot become a NeL Material here: what to do instead, beside the disabled
		// button (once: a read-only document gives its own reason for both)
		QString why;
		if (m_Target->params().Kind != NLMTL::MaterialNel && !m_Target->canConvertToNel(why) && !why.isEmpty() && why != reason)
		{
			lines << why;
			notes << SNote(ProblemInformation, "It cannot be made a NeL Material here", why);
			m_AnyNote = true;
		}
		for (int i = 0; i < problems.size(); ++i)
		{
			const TProblemLevel level = i < levels.size() ? (TProblemLevel)levels[i] : ProblemError;
			lines << problems[i];
			m_AnyNote = m_AnyNote || problems[i] != view;
			notes << SNote(level, i < labels.size() ? labels[i] : QString(), problems[i], i < details.size() ? details[i] : QString());
		}
	}
	// the most serious of what is wrong with the material (what a save said was said when it was made)
	TProblemLevel worst = ProblemInformation;
	for (const SNote &note : notes)
		worst = qMax(worst, note.Level);
	// what the last save of the model said, whichever material is shown
	for (const QString &line : m_SaveNotes)
	{
		lines << "Last save: " + line;
		notes << SNote(ProblemWarning, "Last save: " + line);
		m_AnyNote = true;
	}
	m_MessageText = lines.join("\n");
	m_NoteList->setNotes(notes);
	setNoticeLevel(worst);
	if (!m_Target)
	{
		setTitle(QString());
		m_Placeholder->show();
		m_Convert->hide();
		m_StandardInfo->setNotes(QVector<SNote>());
		m_Use->hide();
		m_Rollouts->setRolloutsVisible(false);
		updateInfoShown();
		return;
	}
	m_Placeholder->hide();
	setTitle(m_Target->title());
	const QString useText = m_Target->useText();
	const QString uses = useText.left(1).toUpper() + useText.mid(1);
	const QString shown = NLMTLUI::shortWords(uses);
	m_Use->setText(shown);
	m_Use->setToolTip(uses.isEmpty() ? QString() : (shown == uses ? QString() : uses + "\n") + "Where the material is used. An edit of it is an edit at every place it is used.");
	m_Use->setVisible(!uses.isEmpty());
	QString renameReason;
	const bool renamable = m_Target->canRename(renameReason);
	// (where it is used and how the view shows it are said here too: the section with them is not shown for a material there is
	// nothing else to say of)
	const QString rename = renamable ? QString("The name of the material: type another one and press Enter to rename it (one undo step)") : renameReason;
	QStringList tip = { uses, viewWords, rename };
	tip.removeAll(QString());
	setNameEditable(renamable, tip.join('\n'));
	// a material of another class has no NeL parameters to show; a Standard material that is edited in place shows the
	// values the export reads of it, and what the export makes of them
	const bool nel = m_Target->params().Kind == NLMTL::MaterialNel;
	QString exportText, exportLabel;
	const bool standard = !nel && m_Target->isStandardInPlace(&exportText, &exportLabel);
	m_Rollouts->setStandardOnly(standard);
	m_Rollouts->setRolloutsVisible(nel || standard);
	QVector<SNote> info;
	if (standard)
		info << SNote(ProblemInformation, exportLabel.isEmpty() ? QString("A Standard material") : "Export: " + exportLabel,
		    QString("A Standard material. The export reads the values shown here, its Diffuse map, and whether it has an Opacity and a Specular map that "
		            "are switched on. %1")
		        .arg(exportText)
		        .trimmed());
	m_StandardInfo->setNotes(info);
	// the conversion of a material of another class: disabled with its reason where it cannot be made, as every command of the
	// window that cannot run
	QString why;
	const bool convertible = !nel && m_Target->canConvertToNel(why);
	m_Convert->setVisible(!nel && m_Target->isStandardMaterial());
	m_Convert->setEnabled(convertible);
	// what the conversion changes is said before it is made
	QString convertTip = why;
	if (convertible)
	{
		convertTip = "Make it a NeL Material with the values it shows";
		const QStringList consequences = m_Target->convertConsequences();
		for (int i = 0; i < consequences.size(); ++i)
			convertTip += "\n- " + consequences[i];
	}
	m_Convert->setToolTip(convertTip);
	updateInfoShown();
}

void CMaterialPanel::updateInfoShown()
{
	// where the material is used, and how the view shows a LightMap material, open the section for no material alone: they are said of
	// nearly every one, and the section would come and go between two materials with nothing wrong
	m_Split->setInfoShown(m_AnyNote || !m_StandardInfo->notes().isEmpty() || !m_Convert->isHidden() || !m_StorageRow->isHidden());
}

void CMaterialPanel::setNoticeLevel(TProblemLevel level)
{
	if (level == m_NoticeLevel)
		return;
	m_NoticeLevel = level;
	emit noticeLevelChanged(level);
}

void CMaterialPanel::setTitle(const QString &title)
{
	m_TitleText = title.isEmpty() ? QString("No material selected") : title;
	const QString name = m_Target ? m_Target->name() : QString();
	// a name being typed stays until it is taken or dropped
	if (!(m_NameEdit->hasFocus() && m_NameEdit->isModified()))
	{
		m_NameEdit->setText(m_Target ? name : QString());
		m_NameEdit->setModified(false);
		m_NameEdit->setCursorPosition(0);
	}
	m_NameEdit->setPlaceholderText(m_Target ? QString("(no name)") : QString("No material selected"));
	if (!m_Target)
		setNameEditable(false, QString());
	// where a sub-material is: what the title says after the name (after "(no name)" for one without)
	const QString lead = name.isEmpty() ? QString("(no name)") : name;
	const QString context = m_Target && title.startsWith(lead) ? title.mid(lead.size()).trimmed() : QString();
	m_TitleContext->setText(context);
	m_TitleContext->setVisible(!context.isEmpty());
}

QString CMaterialPanel::title() const
{
	return m_TitleText;
}

void CMaterialPanel::setNameEditable(bool editable, const QString &toolTip)
{
	m_NameEdit->setReadOnly(!editable);
	m_NameEdit->setFrame(editable);
	// a name that cannot be edited reads as a title, on the panel's own background
	QPalette names = m_NameEdit->palette();
	names.setColor(QPalette::Base, editable ? palette().color(QPalette::Base) : palette().color(QPalette::Window));
	m_NameEdit->setPalette(names);
	m_NameEdit->setToolTip(toolTip);
}

void CMaterialPanel::commitName()
{
	if (!m_Target || m_NameEdit->isReadOnly())
		return;
	const QString text = m_NameEdit->text();
	m_NameEdit->setModified(false);
	if (text == m_Target->name())
		return;
	// the command of the endpoint's material.rename; the field shows what the document kept
	m_Renaming = true;
	m_Target->requestRename(text);
	m_Renaming = false;
	updateState();
}

void CMaterialPanel::changeEvent(QEvent *event)
{
	QWidget::changeEvent(event);
	// another theme: the name field takes the colours of the new palette
	if (event->type() == QEvent::PaletteChange)
		updateState();
}

bool CMaterialPanel::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == m_NameEdit && event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape && m_NameEdit->isModified())
	{
		// Esc puts the name back
		m_NameEdit->setModified(false);
		updateState();
		return true;
	}
	return QWidget::eventFilter(watched, event);
}

QString CMaterialPanel::messageText() const
{
	return m_MessageText;
}

void CMaterialPanel::setStorage(const IEditorDocument::SStorageState &state)
{
	m_StorageRow->setVisible(state.Shown);
	{
		const QSignalBlocker blocker(m_StorageSelector);
		m_StorageSelector->setCurrentIndex(state.InFile ? 0 : 1);
	}
	m_StorageSelector->setEnabled(state.Shown && state.Enabled);
	m_StorageSelector->setToolTip(state.Enabled ? QString("Where saving writes the NeL data of the model's materials: into the "
	                                                      "glTF file itself, or into its sidecar '<model>.nel.gltf' beside it. Switching moves the data "
	                                                      "on the next save. The materials assigned to its nodes are always written into the model file.")
	                                            : state.Reason);
	m_StorageNote->setNotes(state.Shown ? state.Notes : QVector<SNote>());
	updateInfoShown();
}
