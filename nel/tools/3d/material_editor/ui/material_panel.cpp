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
#include "ui/material_rollouts.h"
#include "widgets/derived_palette.h"
#include "widgets/rollout.h"
#include "widgets/severity_colours.h"
#include "widgets/rollout_layout.h"

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QFrame>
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

	// where the model keeps its NeL data: a choice of the model, in the header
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
	layout->addWidget(m_StorageRow);
	connect(m_StorageSelector, QOverload<int>::of(&QComboBox::activated), this, [this](int index) { emit storageRequested(index == 0); });
	m_StorageNote = new QLabel(this);
	m_StorageNote->setObjectName("storageNote");
	m_StorageNote->setWordWrap(true);
	m_StorageNote->setTextInteractionFlags(Qt::TextSelectableByMouse);
	layout->addWidget(m_StorageNote);
	m_StorageRow->hide();
	m_StorageNote->hide();

	// the name of the material, which renames it where the document allows it, and where a sub-material is
	QHBoxLayout *titleRow = new QHBoxLayout();
	titleRow->setSpacing(4);
	m_NameEdit = new QLineEdit(this);
	m_NameEdit->setObjectName("materialName");
	QFont font = m_NameEdit->font();
	font.setBold(true);
	m_NameEdit->setFont(font);
	m_NameEdit->installEventFilter(this);
	m_TitleContext = new QLabel(this);
	m_TitleContext->setObjectName("materialTitleContext");
	m_TitleContext->setTextInteractionFlags(Qt::TextSelectableByMouse);
	titleRow->addWidget(m_NameEdit, 1);
	titleRow->addWidget(m_TitleContext);
	layout->addLayout(titleRow);
	connect(m_NameEdit, &QLineEdit::editingFinished, this, &CMaterialPanel::commitName);
	// where the material is used: on which nodes, in which Multi/Sub-Object, or held by something else
	m_Use = new QLabel(this);
	m_Use->setObjectName("materialUse");
	m_Use->setWordWrap(true);
	m_Use->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_Use->setForegroundRole(QPalette::PlaceholderText);
	m_Use->hide();
	layout->addWidget(m_Use);

	m_Message = new QLabel(this);
	m_Message->setObjectName("materialMessage");
	m_Message->setWordWrap(true);
	m_Message->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_Message->setTextFormat(Qt::RichText);
	m_Message->hide();
	layout->addWidget(m_Message);

	// the file changed on disk: inline, not a dialog
	m_DiskBar = new QFrame(this);
	m_DiskBar->setObjectName("diskBar");
	m_DiskBar->setFrameShape(QFrame::StyledPanel);
	m_DiskBar->setAutoFillBackground(true);
	// (a pale amber on a light theme, a dark one on a dark theme: made again at a change of the palette)
	NLMTLUI::setDerivedPalette(m_DiskBar, [](const QPalette &inherited, QPalette &own) {
		const bool dark = inherited.color(QPalette::Window).lightness() < 128;
		own.setColor(QPalette::Window, dark ? QColor(0x5A, 0x48, 0x20) : QColor(0xFF, 0xF1, 0xC4));
	});
	QHBoxLayout *bar = new QHBoxLayout(m_DiskBar);
	bar->setContentsMargins(6, 4, 6, 4);
	bar->setSpacing(6);
	m_DiskText = new QLabel(m_DiskBar);
	m_DiskText->setWordWrap(true);
	m_Reload = new QPushButton("Reload", m_DiskBar);
	m_Reload->setObjectName("reloadButton");
	m_Reload->setToolTip("Load the file again from disk; the edits made here are dropped");
	m_Overwrite = new QPushButton("Overwrite", m_DiskBar);
	m_Overwrite->setObjectName("overwriteButton");
	m_Overwrite->setToolTip("Save the edits made here over the file on disk");
	bar->addWidget(m_DiskText, 1);
	bar->addWidget(m_Reload);
	bar->addWidget(m_Overwrite);
	m_DiskBar->hide();
	layout->addWidget(m_DiskBar);
	connect(m_Reload, &QPushButton::clicked, this, &CMaterialPanel::reloadRequested);
	connect(m_Overwrite, &QPushButton::clicked, this, &CMaterialPanel::overwriteRequested);

	// a Standard material: the conversion, when the document can make it
	m_Convert = new QPushButton("Convert to NeL Material", this);
	m_Convert->setObjectName("convertButton");
	m_Convert->hide();
	layout->addWidget(m_Convert, 0, Qt::AlignLeft);
	connect(m_Convert, &QPushButton::clicked, this, [this]() {
		if (m_Target)
			m_Target->requestConvertToNel();
	});
	// a Standard material edited in place: what the export makes of it
	m_StandardInfo = new QLabel(this);
	m_StandardInfo->setObjectName("standardInfo");
	m_StandardInfo->setWordWrap(true);
	m_StandardInfo->setContentsMargins(6, 2, 6, 2);
	m_StandardInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
	m_StandardInfo->hide();
	layout->addWidget(m_StandardInfo);

	m_Placeholder = new QLabel("Select a material in the Materials panel or in the view.", this);
	m_Placeholder->setObjectName("materialPlaceholder");
	m_Placeholder->setWordWrap(true);
	m_Placeholder->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	m_Placeholder->setForegroundRole(QPalette::PlaceholderText);
	layout->addWidget(m_Placeholder);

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
	layout->addWidget(m_Stack, 1);
	// never narrower than a rollout with the scroll bar beside it, also while no material is shown: no rollout is cut
	// or scrolls sideways, and the least width of the panel does not change with what it shows
	layout->addStrut(m_Stack->widthForContent(qRound(NLMTLUI::CRolloutLayout::LegacyWidth * layoutScale)));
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
	// the reason and the warnings in amber, the errors in red, information in the text colour (the editor's severities)
	const QString amber = NLMTLUI::severityColour(palette(), NLMTLUI::TSeverity::Warning).name();
	const QString red = NLMTLUI::severityColour(palette(), NLMTLUI::TSeverity::Error).name();
	QStringList lines;
	QStringList html;
	QStringList tips;
	if (m_Target)
	{
		const QString reason = m_Target->readOnlyReason();
		const QStringList problems = m_Target->problems();
		const QVector<int> levels = m_Target->problemLevels();
		// the full messages of the path rules go to the tooltip
		for (const QString &detail : m_Target->problemDetails())
		{
			if (!detail.isEmpty())
				tips << detail;
		}
		if (!reason.isEmpty())
		{
			// a long path inside the project shown relative to it; the tooltip has it whole
			const QString shortened = shortenPaths(reason);
			lines << shortened;
			html << QString("<span style=\"color:%1\">%2</span>").arg(amber, shortened.toHtmlEscaped());
			if (shortened != reason)
				tips.prepend(reason);
		}
		// a material of another class that cannot become a NeL Material here: what to do instead, beside the disabled
		// button (once: a read-only document gives its own reason for both)
		QString why;
		if (m_Target->params().Kind != NLMTL::MaterialNel && !m_Target->canConvertToNel(why) && !why.isEmpty() && why != reason)
		{
			lines << why;
			html << why.toHtmlEscaped();
		}
		for (int i = 0; i < problems.size(); ++i)
		{
			const int level = i < levels.size() ? levels[i] : (int)ProblemError;
			lines << problems[i];
			if (level == ProblemInformation)
				html << problems[i].toHtmlEscaped();
			else
				html << QString("<span style=\"color:%1\">%2</span>").arg(level == ProblemWarning ? amber : red, problems[i].toHtmlEscaped());
		}
	}
	// what the last save of the model said, whichever material is shown
	for (const QString &line : m_SaveNotes)
	{
		lines << "Last save: " + line;
		html << QString("<span style=\"color:%1\"><b>Last save:</b> %2</span>").arg(amber, line.toHtmlEscaped());
	}
	m_MessageText = lines.join("\n");
	m_Message->setText(html.join("<br>"));
	m_Message->setToolTip(tips.join("\n"));
	m_Message->setVisible(!lines.isEmpty());
	if (!m_Target)
	{
		setTitle(QString());
		m_Placeholder->show();
		m_Convert->hide();
		m_StandardInfo->hide();
		m_Use->hide();
		m_Rollouts->setRolloutsVisible(false);
		return;
	}
	m_Placeholder->hide();
	setTitle(m_Target->title());
	const QString uses = m_Target->useText();
	m_Use->setText(uses.isEmpty() ? QString() : uses.left(1).toUpper() + uses.mid(1));
	m_Use->setToolTip(uses.isEmpty() ? QString() : QString("Where the material is used. An edit of it is an edit at every place it is used."));
	m_Use->setVisible(!uses.isEmpty());
	QString renameReason;
	const bool renamable = m_Target->canRename(renameReason);
	setNameEditable(renamable, renamable ? QString("The name of the material: type another one and press Enter to rename it (one undo step)") : renameReason);
	// a material of another class has no NeL parameters to show; a Standard material that is edited in place shows the
	// values the export reads of it, and what the export makes of them
	const bool nel = m_Target->params().Kind == NLMTL::MaterialNel;
	QString exportText;
	const bool standard = !nel && m_Target->isStandardInPlace(&exportText);
	m_Rollouts->setStandardOnly(standard);
	m_Rollouts->setRolloutsVisible(nel || standard);
	m_StandardInfo->setText(QString("A Standard material. The export reads the values below, its Diffuse map, and whether it has an Opacity and a "
	                                "Specular map that are switched on. %1")
	        .arg(exportText));
	m_StandardInfo->setVisible(standard);
	// the conversion of a material of another class: disabled with its reason where it cannot be made, as every command of the
	// window that cannot run
	QString why;
	const bool convertible = !nel && m_Target->canConvertToNel(why);
	m_Convert->setVisible(!nel && m_Target->isStandardMaterial());
	m_Convert->setEnabled(convertible);
	// what the conversion changes is said before it is made
	QString tip = why;
	if (convertible)
	{
		tip = "Make it a NeL Material with the values it shows";
		const QStringList consequences = m_Target->convertConsequences();
		for (int i = 0; i < consequences.size(); ++i)
			tip += "\n- " + consequences[i];
	}
	m_Convert->setToolTip(tip);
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
	return m_Message->isHidden() ? QString() : m_MessageText;
}

void CMaterialPanel::setDiskChanged(bool changed, const QString &fileName, bool hasEdits, bool writableAgain, const QString &consequence,
    bool withoutCopy)
{
	const QString name = fileName.isEmpty() ? QString("The file") : fileName;
	if (writableAgain)
	{
		// the read-only file was made writable (checked out): a reload opens it for editing
		m_DiskText->setText(QString("%1 can be written now: it was read-only on disk when it was loaded. Reload it to edit its materials.").arg(name));
		m_Reload->setToolTip("Load the file again from disk: it opens for editing");
		m_Overwrite->hide();
		m_DiskBar->setVisible(changed);
		return;
	}
	m_Reload->setToolTip("Load the file again from disk; the edits made here are dropped");
	m_Overwrite->show();
	QString text = hasEdits ? QString("%1 changed on disk since it was loaded.").arg(name)
	                        : QString("%1 changed on disk since it was loaded; it has no edits here.").arg(name);
	// a version Overwrite would replace without a copy: said where the user decides, not only on hovering
	if (hasEdits && withoutCopy && !consequence.isEmpty())
		text += "\n" + consequence;
	m_DiskText->setText(text);
	// without edits there is nothing to write over the file: Reload takes it as it is now
	m_Overwrite->setEnabled(hasEdits);
	m_Overwrite->setToolTip(hasEdits ? (consequence.isEmpty() ? QString("Save the edits made here over the file on disk")
	                                                          : QString("Save the edits made here over the file on disk. %1").arg(consequence))
	                                 : QString("There are no edits to write over the file; Reload takes the file as it is now"));
	m_DiskBar->setVisible(changed);
}

void CMaterialPanel::setReloadNeeded(const QString &text)
{
	m_DiskText->setText(text);
	m_Reload->setToolTip("Load the file again from disk; the edits made here since it was last saved are dropped");
	m_Overwrite->hide();
	m_DiskBar->show();
}

bool CMaterialPanel::isDiskBarVisible() const
{
	return !m_DiskBar->isHidden();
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
	                                                      "on the next save.")
	                                            : state.Reason);
	m_StorageNote->setText(state.Note);
	m_StorageNote->setVisible(state.Shown && !state.Note.isEmpty());
}
