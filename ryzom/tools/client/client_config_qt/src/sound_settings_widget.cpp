// Ryzom - MMORPG Framework <http://dev.ryzom.com/projects/ryzom/>
// Copyright (C) 2010  Winch Gate Property Limited
//
// This source file has been modified by the following contributors:
// Copyright (C) 2012  Laszlo KIS-ADAM (dfighter) <dfighter1985@gmail.com>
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
#include "sound_settings_widget.h"

#include "button_text.h"
#include "system.h"

#include <QButtonGroup>

CSoundSettingsWidget::CSoundSettingsWidget(QWidget *parent)
    : CWidgetBase(parent)
    , m_Driver(CLIENT_CONFIG::SoundDriverOther)
{
	setupUi(this);
	ButtonText::wrapAll(this);

	// the drivers that are installed
	m_DriverGroup = new QButtonGroup(this);
	m_DriverGroup->addButton(autoRadioButton, CLIENT_CONFIG::SoundDriverAuto);
	m_DriverGroup->addButton(openalRadioButton, CLIENT_CONFIG::SoundDriverOpenAL);
	m_DriverGroup->addButton(xaudio2RadioButton, CLIENT_CONFIG::SoundDriverXAudio2);
	m_DriverGroup->addButton(directsoundRadioButton, CLIENT_CONFIG::SoundDriverDirectSound);
	m_DriverGroup->addButton(fmodRadioButton, CLIENT_CONFIG::SoundDriverFMod);
	const CLIENT_CONFIG::CHardware &hardware = CSystem::GetInstance().Hardware;
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
	{
		ButtonText::setVisible(m_DriverGroup->button(i), hardware.isSoundDriverInstalled((CLIENT_CONFIG::TSoundDriver)i));
		connect(m_DriverGroup->button(i), SIGNAL(clicked(bool)), this, SLOT(onDriverClicked()));
	}

	connect(tracksSlider, SIGNAL(valueChanged(int)), this, SLOT(onTracksSliderChange()));
	connect(soundCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSoundChanged()));
	connect(eaxCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
	connect(softwareCheckBox, SIGNAL(clicked(bool)), this, SLOT(onSomethingChanged()));
}

CSoundSettingsWidget::~CSoundSettingsWidget()
{
}

void CSoundSettingsWidget::loadSettings(const CLIENT_CONFIG::CSettings &settings)
{
	// a driver of the file that is not installed leaves every button unchecked
	m_DriverGroup->setExclusive(false);
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
		m_DriverGroup->button(i)->setChecked(i == settings.SoundDriver);
	m_DriverGroup->setExclusive(true);
	m_Driver = settings.SoundDriver;

	soundCheckBox->setChecked(settings.SoundOn);
	eaxCheckBox->setChecked(settings.UseEax);
	softwareCheckBox->setChecked(settings.ForceSoftwareBuffer);

	// the range of the tracks is the one of the options of the game
	m_Range = settings.TrackRange;
	tracksSlider->setRange(0, m_Range.MaxPosition);
	tracksSlider->setSingleStep(1);
	tracksSlider->setPageStep(1);
	tracksSlider->setValue(settings.TrackPosition);

	updateTracksLabel();
	updateState();
}

void CSoundSettingsWidget::save(CLIENT_CONFIG::CSettings &settings) const
{
	// -1 without a checked button, which is SoundDriverOther
	settings.SoundDriver = (CLIENT_CONFIG::TSoundDriver)m_DriverGroup->checkedId();
	settings.SoundOn = soundCheckBox->isChecked();
	settings.UseEax = eaxCheckBox->isChecked();
	settings.ForceSoftwareBuffer = softwareCheckBox->isChecked();
	settings.TrackPosition = tracksSlider->value();
}

void CSoundSettingsWidget::retranslateTexts()
{
	// the name of each driver, with a note for one whose library does not load on this computer, which is known
	// once the program that tries it is back
	const CLIENT_CONFIG::CDriverProbes &probes = CSystem::GetInstance().Probes;
	for (int i = 0; i < CLIENT_CONFIG::SoundDriverCount; ++i)
	{
		CLIENT_CONFIG::TSoundDriver driver = (CLIENT_CONFIG::TSoundDriver)i;
		ButtonText::setText(m_DriverGroup->button(i), QString::fromUtf8(CLIENT_CONFIG::getSoundDriverLabel(driver, probes.getSoundResult(driver)).c_str()));
	}

	updateTracksLabel();
}

void CSoundSettingsWidget::onDriverClicked()
{
	// a click on the driver that is selected changes nothing
	CLIENT_CONFIG::TSoundDriver driver = (CLIENT_CONFIG::TSoundDriver)m_DriverGroup->checkedId();
	if (driver == m_Driver)
		return;
	m_Driver = driver;
	onSomethingChanged();
}

void CSoundSettingsWidget::onTracksSliderChange()
{
	updateTracksLabel();
	onSomethingChanged();
}

void CSoundSettingsWidget::onSoundChanged()
{
	updateState();
	onSomethingChanged();
}

void CSoundSettingsWidget::updateTracksLabel()
{
	tracksLabel->setText(QString::fromUtf8(m_Range.getTracksText(tracksSlider->value()).c_str()));
}

void CSoundSettingsWidget::updateState()
{
	bool soundOn = soundCheckBox->isChecked();

	driverGroupBox->setEnabled(soundOn);
	eaxCheckBox->setEnabled(soundOn);
	softwareCheckBox->setEnabled(soundOn);
	soundTracksLabel->setEnabled(soundOn);
	tracksSlider->setEnabled(soundOn);
	tracksLabel->setEnabled(soundOn);
}
