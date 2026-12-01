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
#include "button_text.h"

#include "localize.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QRadioButton>
#include <QStyle>

namespace ButtonText {

namespace {
const char *const s_LabelProperty = "buttonTextLabel";

/// The text of a button: clicks go to the button, and it is enabled with the button
class CButtonTextLabel : public QLabel
{
public:
	CButtonTextLabel(QAbstractButton *button, QWidget *parent)
	    : QLabel(parent)
	    , m_Button(button)
	{
		setWordWrap(true);
		setEnabled(button->isEnabled());
		button->installEventFilter(this);
	}

	bool eventFilter(QObject *watched, QEvent *event) NL_OVERRIDE
	{
		if (watched == m_Button && event->type() == QEvent::EnabledChange)
			setEnabled(m_Button->isEnabled());
		return QLabel::eventFilter(watched, event);
	}

protected:
	void mouseReleaseEvent(QMouseEvent *event) NL_OVERRIDE
	{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		QPoint position = event->position().toPoint();
#else
		QPoint position = event->pos();
#endif
		if (event->button() == Qt::LeftButton && rect().contains(position))
		{
			m_Button->setFocus(Qt::MouseFocusReason);
			m_Button->click();
		}
		QLabel::mouseReleaseEvent(event);
	}

private:
	QAbstractButton *m_Button;
};

void wrap(QAbstractButton *button)
{
	QWidget *parent = button->parentWidget();
	if (parent == nullptr || parent->layout() == nullptr || label(button) != nullptr)
		return;

	// the button and its label take the place of the button in the layout of the form
	QWidget *container = new QWidget(parent);
	container->setObjectName(button->objectName() + QStringLiteral("Container"));
	QLayoutItem *replaced = parent->layout()->replaceWidget(button, container);
	if (replaced == nullptr)
	{
		nlwarning("The button '%s' is not in the layout of its parent, its text does not wrap", button->objectName().toUtf8().constData());
		delete container;
		return;
	}
	delete replaced;

	bool radio = qobject_cast<QRadioButton *>(button) != nullptr;
	QHBoxLayout *layout = new QHBoxLayout(container);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(button->style()->pixelMetric(radio ? QStyle::PM_RadioButtonLabelSpacing : QStyle::PM_CheckBoxLabelSpacing, nullptr, button));

	CButtonTextLabel *textLabel = new CButtonTextLabel(button, container);
	textLabel->setObjectName(button->objectName() + QStringLiteral("Text"));
	textLabel->setText(button->text());
	textLabel->setProperty(Localize::KeyProperty, button->property(Localize::KeyProperty));
	button->setProperty(Localize::KeyProperty, QVariant());
	button->setProperty(s_LabelProperty, QVariant::fromValue(static_cast<QObject *>(textLabel)));
	button->setText(QString());
	button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

	// One line of text is beside the middle of the button, more lines start at its top
	button->setParent(container);
	layout->addWidget(button, 0, Qt::AlignTop);
	layout->addWidget(textLabel, 1);
	textLabel->setMinimumHeight(button->sizeHint().height());
	button->show();
}
}

void wrapAll(QWidget *page)
{
	// the widgets of the page in the order of the Tab key, which a widget loses when it moves into another one
	QList<QWidget *> chain;
	for (QWidget *widget = page->nextInFocusChain(); widget != nullptr && widget != page; widget = widget->nextInFocusChain())
	{
		if (page->isAncestorOf(widget))
			chain << widget;
	}

	const QList<QAbstractButton *> buttons = page->findChildren<QAbstractButton *>();
	for (QAbstractButton *button : buttons)
	{
		if (qobject_cast<QCheckBox *>(button) != nullptr || qobject_cast<QRadioButton *>(button) != nullptr)
			wrap(button);
	}

	for (int i = 1; i < chain.size(); ++i)
		QWidget::setTabOrder(chain[i - 1], chain[i]);
}

QLabel *label(const QAbstractButton *button)
{
	return qobject_cast<QLabel *>(button->property(s_LabelProperty).value<QObject *>());
}

void setText(QAbstractButton *button, const QString &text)
{
	QLabel *textLabel = label(button);
	if (textLabel != nullptr)
		textLabel->setText(text);
	else
		button->setText(text);
}

void setVisible(QAbstractButton *button, bool visible)
{
	// the widget that holds the two
	if (label(button) != nullptr)
		button->parentWidget()->setVisible(visible);
	else
		button->setVisible(visible);
}

}
