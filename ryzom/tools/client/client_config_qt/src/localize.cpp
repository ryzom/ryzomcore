// Ryzom - MMORPG Framework <https://wiki.ryzom.dev/>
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
#include "localize.h"

#include "client_config_common/localization.h"

#include "nel/misc/i18n.h"

#include <QAbstractButton>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTranslator>

#include <cstdio>

namespace Localize {

const char *const KeyProperty = "uxtKey";

namespace {
bool s_Headless = false;
bool s_OtherDesktop = false;

/// On another virtual desktop a box without a window of the tool to own it would show on the desktop shown
bool hasNoDesktop(QWidget *parent)
{
	return s_OtherDesktop && (parent == nullptr || !parent->isVisible());
}

/// The translation of Qt that is installed, and its language
QTranslator *s_QtTranslator = nullptr;
QString s_QtLanguage;

void applyTo(QWidget *widget)
{
	QVariant key = widget->property(KeyProperty);
	if (!key.isValid())
		return;
	QByteArray keyName = key.toString().toLatin1();

	if (QGroupBox *groupBox = qobject_cast<QGroupBox *>(widget))
		groupBox->setTitle(plainText(keyName.constData()));
	else if (QLabel *label = qobject_cast<QLabel *>(widget))
		label->setText(text(keyName.constData()));
	else if (QAbstractButton *button = qobject_cast<QAbstractButton *>(widget))
		button->setText(text(keyName.constData()));
	else
		nlwarning("The widget '%s' has the text key '%s' and is of a kind that has no text", widget->objectName().toUtf8().constData(), keyName.constData());
}
}

QString text(const char *key)
{
	return QString::fromUtf8(CLIENT_CONFIG::getText(key).c_str());
}

QString plainText(const char *key)
{
	// "OK(&O)" of the languages that do not write with the letters of the shortcuts, then the mark itself
	QString result = text(key);
	result.remove(QRegularExpression(QStringLiteral("\\(&.\\)")));
	result.remove(QLatin1Char('&'));
	return result;
}

void apply(QWidget *root)
{
	applyTo(root);
	const QList<QWidget *> children = root->findChildren<QWidget *>();
	for (QWidget *child : children)
		applyTo(child);
}

void loadQtTranslation()
{
	QString language = QString::fromUtf8(NLMISC::CI18N::getCurrentLanguageCode().c_str());
	if (language == s_QtLanguage)
		return;
	s_QtLanguage = language;

	if (s_QtTranslator != nullptr)
	{
		QCoreApplication::removeTranslator(s_QtTranslator);
		delete s_QtTranslator;
		s_QtTranslator = nullptr;
	}

	// the translations of the Qt the tool is built with (CMakeLists.txt)
	QTranslator *translator = new QTranslator(QCoreApplication::instance());
	if (translator->load(QStringLiteral(":/qt_translations/qtbase_%1.qm").arg(language)))
	{
		QCoreApplication::installTranslator(translator);
		s_QtTranslator = translator;
	}
	else
	{
		nlinfo("Qt has no translation of its own texts in the language '%s', they are in English", language.toUtf8().constData());
		delete translator;
	}
}

void setHeadless(bool headless)
{
	s_Headless = headless;
}

bool isHeadless()
{
	return s_Headless;
}

void setOtherDesktop(bool otherDesktop)
{
	s_OtherDesktop = otherDesktop;
}

bool isOtherDesktop()
{
	return s_OtherDesktop;
}

bool question(QWidget *parent, const QString &message)
{
	if (!s_Headless && hasNoDesktop(parent))
	{
		nlwarning("A question for the user, not shown on the desktop shown, answered no: %s", message.toUtf8().constData());
		return false;
	}
	if (s_Headless)
	{
		nlinfo("Question answered with yes: %s", message.toUtf8().constData());
		return true;
	}

	QMessageBox box(QMessageBox::Question, plainText("uiConfigTitle"), message, QMessageBox::NoButton, parent);
	if (s_OtherDesktop)
		box.setAttribute(Qt::WA_ShowWithoutActivating);
	QPushButton *yes = box.addButton(text("uiYes"), QMessageBox::YesRole);
	box.addButton(text("uiNo"), QMessageBox::NoRole);
	box.setDefaultButton(yes);
	box.exec();
	return box.clickedButton() == yes;
}

void error(QWidget *parent, const QString &message, bool localized)
{
	nlwarning("%s", message.toUtf8().constData());
	if (s_Headless || hasNoDesktop(parent))
	{
		// there may be no log file: the tool writes none while it only renders its pages
		fprintf(stderr, "%s\n", message.toUtf8().constData());
		return;
	}

	QString title = localized ? plainText("uiConfigTitle") : QStringLiteral("Ryzom Configuration");
	QMessageBox box(QMessageBox::Warning, title, message, QMessageBox::NoButton, parent);
	if (s_OtherDesktop)
		box.setAttribute(Qt::WA_ShowWithoutActivating);
	box.addButton(localized ? text("uiConfigOK") : QStringLiteral("OK"), QMessageBox::AcceptRole);
	box.exec();
}

}
