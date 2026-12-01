// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2026  Jan BOON (Kaetemi) <jan.boon@kaetemi.be>
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as
// published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

#include "stdpch.h"
#include "display_settings_widget.h"

#include "button_text.h"
#include "system.h"

#include "client_config_common/settings.h"

#include <QButtonGroup>
#include <QIntValidator>

CDisplaySettingsWidget::CDisplaySettingsWidget(QWidget *parent)
    : CWidgetBase(parent)
    , m_Driver(CLIENT_CONFIG::Driver3DOther)
    , m_FullScreen(true)
{
	setupUi(this);
	ButtonText::wrapAll(this);

	// the size of a window, and its position, which is negative on a screen at the left of the main one
	widthLineEdit->setValidator(new QIntValidator(0, 99999, widthLineEdit));
	heightLineEdit->setValidator(new QIntValidator(0, 99999, heightLineEdit));
	xpositionLineEdit->setValidator(new QIntValidator(-99999, 99999, xpositionLineEdit));
	ypositionLineEdit->setValidator(new QIntValidator(-99999, 99999, ypositionLineEdit));

	// the drivers that are installed
	m_DriverGroup = new QButtonGroup(this);
	m_DriverGroup->addButton(autoRadioButton, CLIENT_CONFIG::Driver3DAuto);
	m_DriverGroup->addButton(openglRadioButton, CLIENT_CONFIG::Driver3DOpenGL);
	m_DriverGroup->addButton(opengl3RadioButton, CLIENT_CONFIG::Driver3DOpenGL3);
	m_DriverGroup->addButton(direct3dRadioButton, CLIENT_CONFIG::Driver3DDirect3D);
	m_DriverGroup->addButton(opengles3RadioButton, CLIENT_CONFIG::Driver3DOpenGLES3);
	const CLIENT_CONFIG::CHardware &hardware = CSystem::GetInstance().Hardware;
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
	{
		ButtonText::setVisible(m_DriverGroup->button(i), hardware.isDriver3DInstalled((CLIENT_CONFIG::TDriver3D)i));
		connect(m_DriverGroup->button(i), SIGNAL(clicked(bool)), this, SLOT(onDriverClicked()));
	}

	m_ModeGroup = new QButtonGroup(this);
	m_ModeGroup->addButton(fullscreenRadioButton, 1);
	m_ModeGroup->addButton(windowedRadioButton, 0);
	connect(fullscreenRadioButton, SIGNAL(clicked(bool)), this, SLOT(onWindowedClicked()));
	connect(windowedRadioButton, SIGNAL(clicked(bool)), this, SLOT(onWindowedClicked()));

	connect(widthLineEdit, SIGNAL(textChanged(const QString &)), this, SLOT(onSomethingChanged()));
	connect(heightLineEdit, SIGNAL(textChanged(const QString &)), this, SLOT(onSomethingChanged()));
	connect(xpositionLineEdit, SIGNAL(textChanged(const QString &)), this, SLOT(onSomethingChanged()));
	connect(ypositionLineEdit, SIGNAL(textChanged(const QString &)), this, SLOT(onSomethingChanged()));
	connect(videomodeComboBox, SIGNAL(currentIndexChanged(int)), this, SLOT(onVideoModeChanged(int)));
}

CDisplaySettingsWidget::~CDisplaySettingsWidget()
{
}

void CDisplaySettingsWidget::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	// a driver of the file that is not installed leaves every button unchecked
	m_DriverGroup->setExclusive(false);
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
		m_DriverGroup->button(i)->setChecked(i == settings.Driver3D);
	m_DriverGroup->setExclusive(true);
	m_Driver = settings.Driver3D;

	fullscreenRadioButton->setChecked(settings.FullScreen);
	windowedRadioButton->setChecked(!settings.FullScreen);
	m_FullScreen = settings.FullScreen;

	m_VideoMode = settings.VideoMode;
	updateVideoModes();

	widthLineEdit->setText(QString::number(settings.Width));
	heightLineEdit->setText(QString::number(settings.Height));
	xpositionLineEdit->setText(QString::number(settings.PositionX));
	ypositionLineEdit->setText(QString::number(settings.PositionY));

	updateState();
}

void CDisplaySettingsWidget::save(CLIENT_CONFIG::CSettings &settings) const
{
	settings.Driver3D = currentDriver();
	settings.FullScreen = fullscreenRadioButton->isChecked();
	settings.VideoMode = m_VideoMode;
	settings.Width = widthLineEdit->text().toInt();
	settings.Height = heightLineEdit->text().toInt();
	settings.PositionX = xpositionLineEdit->text().toInt();
	settings.PositionY = ypositionLineEdit->text().toInt();
}

void CDisplaySettingsWidget::retranslateTexts()
{
	for (int i = 0; i < CLIENT_CONFIG::Driver3DCount; ++i)
		ButtonText::setText(m_DriverGroup->button(i), QString::fromUtf8(CLIENT_CONFIG::getDriver3DText((CLIENT_CONFIG::TDriver3D)i).c_str()));

	// the texts of the modes
	m_VideoModes.clear();
	updateVideoModes();
}

void CDisplaySettingsWidget::onDriverClicked()
{
	// a click on the driver that is selected changes nothing
	if (currentDriver() == m_Driver)
		return;
	m_Driver = currentDriver();

	// the mode of the settings, in the list of the driver that is selected now
	m_VideoModes.clear();
	updateVideoModes();
	emit changed();
}

void CDisplaySettingsWidget::onVideoModeChanged(int index)
{
	// (the list is filled with its signals blocked: this is the user)
	if (index < 0 || index >= (int)m_VideoModes.size())
		return;
	m_VideoMode = m_VideoModes[index];
	onSomethingChanged();
}

void CDisplaySettingsWidget::onWindowedClicked()
{
	if (fullscreenRadioButton->isChecked() == m_FullScreen)
		return;
	m_FullScreen = fullscreenRadioButton->isChecked();

	updateState();
	emit changed();
}

CLIENT_CONFIG::TDriver3D CDisplaySettingsWidget::currentDriver() const
{
	// -1 without a checked button, which is Driver3DOther
	return (CLIENT_CONFIG::TDriver3D)m_DriverGroup->checkedId();
}

void CDisplaySettingsWidget::updateVideoModes()
{
	CSystem &system = CSystem::GetInstance();
	CLIENT_CONFIG::CVideoModeList list;
	CLIENT_CONFIG::buildVideoModeList(system.Probes.getVideoModeResult(currentDriver(), system.Hardware), m_VideoMode, list);

	// a list that is the one shown is left alone: the user may have it open
	if (list.Modes == m_VideoModes && videomodeComboBox->count() == (int)list.Modes.size() && videomodeComboBox->currentIndex() == list.Selected)
		return;
	m_VideoModes = list.Modes;
	CLIENT_CONFIG::logVideoModeList(currentDriver(), list);

	// the list is filled by the widget, not by the user
	bool blocked = videomodeComboBox->blockSignals(true);
	videomodeComboBox->clear();
	for (size_t i = 0; i < list.Modes.size(); ++i)
		videomodeComboBox->addItem(QString::fromUtf8(CLIENT_CONFIG::getVideoModeText(list.Modes[i]).c_str()));
	videomodeComboBox->setCurrentIndex(list.Selected);
	videomodeComboBox->blockSignals(blocked);
}

void CDisplaySettingsWidget::updateState()
{
	bool fullScreen = fullscreenRadioButton->isChecked();
	bool windowed = windowedRadioButton->isChecked();

	videoModeLabel->setEnabled(fullScreen);
	videomodeComboBox->setEnabled(fullScreen);

	widthLabel->setEnabled(windowed);
	widthLineEdit->setEnabled(windowed);
	heightLabel->setEnabled(windowed);
	heightLineEdit->setEnabled(windowed);
	xLabel->setEnabled(windowed);
	xpositionLineEdit->setEnabled(windowed);
	yLabel->setEnabled(windowed);
	ypositionLineEdit->setEnabled(windowed);
}
