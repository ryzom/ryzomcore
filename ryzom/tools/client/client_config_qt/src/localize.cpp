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

#include <QAbstractButton>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>

namespace Localize {

const char *const KeyProperty = "uxtKey";

namespace {
bool s_Headless = false;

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

void setHeadless(bool headless)
{
	s_Headless = headless;
}

bool isHeadless()
{
	return s_Headless;
}

bool question(QWidget *parent, const QString &message)
{
	if (s_Headless)
	{
		nlinfo("Question answered with yes: %s", message.toUtf8().constData());
		return true;
	}

	QMessageBox box(QMessageBox::Warning, plainText("uiConfigTitle"), message, QMessageBox::NoButton, parent);
	QPushButton *yes = box.addButton(text("uiYes"), QMessageBox::YesRole);
	box.addButton(text("uiNo"), QMessageBox::NoRole);
	box.setDefaultButton(yes);
	box.exec();
	return box.clickedButton() == yes;
}

void error(QWidget *parent, const QString &message, bool localized)
{
	nlwarning("%s", message.toUtf8().constData());
	if (s_Headless)
		return;

	QString title = localized ? plainText("uiConfigTitle") : QStringLiteral("Ryzom Configuration");
	QMessageBox box(QMessageBox::Warning, title, message, QMessageBox::NoButton, parent);
	box.addButton(localized ? text("uiConfigOK") : QStringLiteral("OK"), QMessageBox::AcceptRole);
	box.exec();
}

}
