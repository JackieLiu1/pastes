#include "ui/dialogs/shortcutrow.h"
#include "ui/common/controlmotion.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>

namespace {

enum class Symbol { None, Shift, Command, Control, Windows, Enter, Space, Mouse };

Symbol keySymbol(const QString &key)
{
	if (key == "Shift") return Symbol::Shift;
	if (key == "Cmd") return Symbol::Command;
	if (key == "Ctrl") return Symbol::Control;
	if (key == "Win") return Symbol::Windows;
	if (key == QObject::tr("Enter")) return Symbol::Enter;
	if (key == "Space") return Symbol::Space;
	return Symbol::None;
}

void drawSymbol(QPainter &painter, Symbol symbol)
{
	painter.scale(14.0/16, 14.0/16);
	painter.setPen(QPen(painter.pen().color(), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	QPainterPath path;
	switch (symbol) {
	case Symbol::Shift:
		path.moveTo(8, 1.6);
		path.lineTo(1.4, 8.4);
		path.lineTo(4.9, 8.4);
		path.lineTo(4.9, 14.1);
		path.lineTo(11.1, 14.1);
		path.lineTo(11.1, 8.4);
		path.lineTo(14.6, 8.4);
		path.closeSubpath();
		break;
	case Symbol::Command:
		path.moveTo(5.8, 5.8);
		path.arcTo(1.6, 1.6, 4.2, 4.2, -90, -270);
		path.arcTo(1.6, 10.2, 4.2, 4.2, 0, -270);
		path.arcTo(10.2, 10.2, 4.2, 4.2, 90, -270);
		path.arcTo(10.2, 1.6, 4.2, 4.2, 180, -270);
		path.closeSubpath();
		break;
	case Symbol::Control:
		path.moveTo(2.3, 10.6);
		path.lineTo(8, 4.9);
		path.lineTo(13.7, 10.6);
		break;
	case Symbol::Windows:
		for (int y : {2, 9})
			for (int x : {2, 9}) path.addRect(x, y, 5, 5);
		break;
	case Symbol::Enter:
		path.moveTo(13.6, 3.2);
		path.lineTo(13.6, 8);
		path.quadTo(13.6, 9.8, 11.8, 9.8);
		path.lineTo(2, 9.8);
		path.moveTo(5.7, 6.1);
		path.lineTo(2, 9.8);
		path.lineTo(5.7, 13.5);
		break;
	case Symbol::Space:
		path.moveTo(1.6, 6.5);
		path.lineTo(1.6, 10);
		path.lineTo(14.4, 10);
		path.lineTo(14.4, 6.5);
		break;
	case Symbol::Mouse:
		path.addRoundedRect(QRectF(3.35, 1.25, 9.3, 13.5), 4.65, 4.65);
		path.moveTo(8, 4.1);
		path.lineTo(8, 6.5);
		break;
	case Symbol::None:
		return;
	}
	painter.drawPath(path);
}

class KeyLabel final : public QLabel
{
public:
	KeyLabel(const QString &text, Symbol symbol, const QVariantAnimation &hover, QWidget *parent)
		: QLabel(text, parent), m_symbol(symbol), m_hover(hover)
	{
		setObjectName(symbol == Symbol::Mouse ? "SettingsMouse" : "SettingsKey");
		setTextFormat(Qt::PlainText);
		setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
		QFont label = font();
		label.setPixelSize(12);
		label.setWeight(symbol == Symbol::Mouse ? QFont::Medium : QFont::DemiBold);
		setFont(label);
	}

	QSize sizeHint(void) const override
	{
		const int width = fontMetrics().horizontalAdvance(text())+symbolWidth();
		return QSize(m_symbol == Symbol::Mouse ? width : qMax(27, width+18), 26);
	}

	QSize minimumSizeHint(void) const override { return sizeHint(); }

protected:
	void paintEvent(QPaintEvent *) override
	{
		const bool dark = qApp->property("pastesDark").toBool();
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (m_symbol == Symbol::Mouse) {
			painter.setPen(QColor(dark ? "#B8C6BF" : "#475A50"));
		} else {
			const auto tint = [&](const char *light, const char *night,
					      const char *lightHover, const char *nightHover) {
				return ControlMotion::blend(QColor(dark ? night : light),
					QColor(dark ? nightHover : lightHover), m_hover.currentValue().toReal());
			};
			painter.setPen(tint("#ACD6C1", "#42715F", "#78BA9B", "#67AE94"));
			painter.setBrush(tint("#E5F5EC", "#203D34", "#CFF0DF", "#245244"));
			painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 6.5, 6.5);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(tint("#185B48", "#ACE6D1", "#0A513C", "#C3FBE4"));
		}
		const int textWidth = fontMetrics().horizontalAdvance(text());
		const int x = (width()-symbolWidth()-textWidth)/2;
		painter.drawText(QRect(x+symbolWidth(), 0, textWidth, height()), Qt::AlignCenter, text());
		if (m_symbol == Symbol::None) return;
		painter.translate(x, (height()-14)/2);
		drawSymbol(painter, m_symbol);
	}

private:
	int symbolWidth(void) const
	{
		if (m_symbol == Symbol::None) return 0;
		return 14+(m_symbol == Symbol::Mouse ? 3 : 5);
	}

	Symbol m_symbol;
	const QVariantAnimation &m_hover;
};

QLabel *separator(const QString &text, QWidget *parent)
{
	auto *label = new QLabel(text, parent);
	label->setObjectName("SettingsKeySeparator");
	return label;
}

}

ShortcutRow::ShortcutRow(const QString &label, const QString &shortcut, QWidget *parent)
	: QWidget(parent), m_keys(new QHBoxLayout), m_hover(this)
{
	auto *row = new QHBoxLayout(this);
	row->setContentsMargins(0, 0, 0, 0);
	auto *caption = new QLabel(label, this);
	caption->setObjectName("AppDialogValue");
	row->addWidget(caption);
	row->addStretch();
	row->addLayout(m_keys);
	m_keys->setSpacing(5);
	setMinimumHeight(30);
	setShortcut(shortcut);

	QEasingCurve ease(QEasingCurve::BezierSpline);
	ease.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
	m_hover.setEasingCurve(ease);
	m_hover.setDuration(145);
	m_hover.setStartValue(0.0);
	m_hover.setEndValue(1.0);
	connect(&m_hover, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

QSize ShortcutRow::sizeHint(void) const
{
	/* Leave room to tighten the rows on short screens. */
	return QWidget::sizeHint().expandedTo(QSize(0, 42));
}

void ShortcutRow::setShortcut(const QString &shortcut)
{
	while (m_keys->count()) delete m_keys->itemAt(0)->widget();
	if (shortcut == QObject::tr("Tray icon")) {
		auto *tray = new QLabel(shortcut, this);
		tray->setObjectName("AppDialogValue");
		m_keys->addWidget(tray);
		return;
	}
	for (const QString &key : shortcut.split('+', Qt::SkipEmptyParts)) {
		if (m_keys->count()) m_keys->addWidget(separator(QStringLiteral("+"), this));
		m_keys->addWidget(new KeyLabel(key, keySymbol(key), m_hover, this));
	}
}

void ShortcutRow::addDoubleClick(void)
{
	m_keys->addWidget(separator(QObject::tr("or"), this));
	m_keys->addWidget(new KeyLabel(QObject::tr("Double-click"), Symbol::Mouse, m_hover, this));
}

void ShortcutRow::enterEvent(QEnterEvent *event)
{
	ControlMotion::animate(this, m_hover, true);
	QWidget::enterEvent(event);
}

void ShortcutRow::leaveEvent(QEvent *event)
{
	ControlMotion::animate(this, m_hover, false);
	QWidget::leaveEvent(event);
}

void ShortcutRow::hideEvent(QHideEvent *event)
{
	ControlMotion::animate(this, m_hover, false);
	QWidget::hideEvent(event);
}
