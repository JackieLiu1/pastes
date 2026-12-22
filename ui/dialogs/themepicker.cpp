#include "ui/dialogs/themepicker.h"
#include "ui/common/controlmotion.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPainterPath>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>

namespace {

enum Theme { Light, Dark };
constexpr int inset = 3;
constexpr int themeIconSize = 16;
constexpr int gap = 6;

void drawSun(QPainter &painter, qreal active)
{
	painter.rotate(-22.5*(1-active));
	const qreal scale = .92+.08*active;
	painter.scale(scale, scale);
	painter.drawEllipse(QPointF(), 3.9, 3.9);
	for (int i = 0; i < 8; ++i) {
		painter.drawLine(QLineF(0, -8.9, 0, -6.8));
		painter.rotate(45);
	}
}

void drawMoon(QPainter &painter, qreal active)
{
	painter.rotate(12*(1-active));
	const qreal scale = .94+.06*active;
	painter.scale(scale, scale);
	QPainterPath moon;
	const QRectF outer(-8.1, -7.7, 15.8, 15.8);
	moon.arcMoveTo(outer, 100);
	moon.arcTo(outer, 100, 250);
	moon.arcTo(QRectF(-2.4, -10.9, 13.3, 13.3), -60, -150);
	moon.closeSubpath();
	painter.drawPath(moon);

	painter.translate(4.8, -5.3);
	const qreal size = .66+.34*active;
	painter.scale(size, size);
	QPainterPath star(QPointF(0, -3.3));
	star.quadTo(.2, -.2, 3.3, 0);
	star.quadTo(.2, .2, 0, 3.3);
	star.quadTo(-.2, .2, -3.3, 0);
	star.quadTo(-.2, -.2, 0, -3.3);
	painter.setBrush(painter.pen().color());
	painter.setPen(QPen(painter.pen().color(), .65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.drawPath(star);
}

class ThemeChoice final : public QPushButton
{
public:
	ThemeChoice(Theme theme, const QVariantAnimation &slide, QWidget *parent)
		: QPushButton(parent), m_theme(theme), m_slide(slide)
	{
		setObjectName("SettingsChoice");
		setText(theme == Light ? QObject::tr("Light") : QObject::tr("Dark"));
		setCheckable(true);
		setAutoDefault(false);
		setFlat(true);
		setFocusPolicy(Qt::StrongFocus);
		setAttribute(Qt::WA_LayoutUsesWidgetRect);
		setAttribute(Qt::WA_Hover);
	}

protected:
	void keyPressEvent(QKeyEvent *event) override
	{
		if (event->modifiers() == Qt::NoModifier &&
		    (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)) {
			const bool right = event->key() == Qt::Key_Right;
			auto *target = group()->button(right != isRightToLeft() ? Dark : Light);
			target->setFocus(Qt::TabFocusReason);
			if (!target->isChecked()) target->click();
			return;
		}
		QPushButton::keyPressEvent(event);
	}

	void paintEvent(QPaintEvent *) override
	{
		const bool dark = qApp->property("pastesDark").toBool();
		const qreal active = m_slide.state() == QAbstractAnimation::Running ?
			1-qAbs(m_slide.currentValue().toReal()-m_theme) : qreal(isChecked());
		const QColor accent(dark ? "#A8EED3" : "#115F4B");
		const QColor muted(dark ? "#B8C6BF" : "#475A50");
		const QColor ink = underMouse() ? accent : ControlMotion::blend(muted, accent, active);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (hasFocus() && !underMouse()) {
			painter.setPen(QPen(QColor(dark ? "#76C5AA" : "#237B68"), 1.5));
			painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8, 8);
		}
		QFont label = font();
		label.setPixelSize(12);
		label.setWeight(isChecked() ? QFont::DemiBold : QFont::Medium);
		painter.setFont(label);
		const int labelWidth = painter.fontMetrics().horizontalAdvance(text());
		const int x = (width()-themeIconSize-gap-labelWidth)/2;
		painter.setPen(ink);
		painter.drawText(QRect(x+themeIconSize+gap, 0, labelWidth, height()), Qt::AlignCenter, text());
		painter.translate(x+themeIconSize/2, height()/2);
		painter.scale(themeIconSize/20.0, themeIconSize/20.0);
		painter.setPen(QPen(ink, 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		if (m_theme == Light) drawSun(painter, active);
		else drawMoon(painter, active);
	}

private:
	Theme m_theme;
	const QVariantAnimation &m_slide;
};

}

ThemePicker::ThemePicker(bool dark, QWidget *parent)
	: QWidget(parent), m_choices(this), m_slide(this)
{
	auto *layout = new QHBoxLayout(this);
	layout->setContentsMargins(inset, inset, inset, inset);
	layout->setSpacing(0);
	QFont label = font();
	label.setPixelSize(12);
	label.setWeight(QFont::DemiBold);
	const QFontMetrics metrics(label);
	int width = 78;
	for (Theme theme : {Light, Dark}) {
		auto *button = new ThemeChoice(theme, m_slide, this);
		m_choices.addButton(button, theme);
		layout->addWidget(button);
		width = qMax(width, metrics.horizontalAdvance(button->text())+themeIconSize+gap+20);
	}
	for (auto *button : m_choices.buttons()) button->setFixedSize(width, 30);
	setFixedSize(2*width+2*inset, 36);
	setDark(dark);

	QEasingCurve easing(QEasingCurve::BezierSpline);
	easing.addCubicBezierSegment({.22, .78}, {.21, 1}, {1, 1});
	m_slide.setEasingCurve(easing);
	m_slide.setDuration(205);
	connect(&m_slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
	connect(&m_choices, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
		if (!checked) return;
		const qreal start = m_slide.state() == QAbstractAnimation::Running ?
			m_slide.currentValue().toReal() : 1.0-id;
		m_slide.stop();
		if (isVisible() && start != id && style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
			m_slide.setStartValue(start);
			m_slide.setEndValue(qreal(id));
			m_slide.start();
		}
		update();
		emit darkChanged(id == Dark);
	});
}

void ThemePicker::setDark(bool dark)
{
	/* Loading preferences or reverting a failed save must not write again. */
	QSignalBlocker blocker(&m_choices);
	m_slide.stop();
	m_choices.button(dark ? Dark : Light)->setChecked(true);
	update();
}

void ThemePicker::hideEvent(QHideEvent *event)
{
	m_slide.stop();
	QWidget::hideEvent(event);
}

void ThemePicker::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(QColor(dark ? "#39403C" : "#DCE3D9"));
	painter.setBrush(QColor(dark ? "#1C201F" : "#EBEEE8"));
	painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 11.5, 11.5);
	for (auto *button : m_choices.buttons()) {
		if (button->isChecked() || !button->underMouse()) continue;
		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(dark ? "#303632" : "#F8FBF5"));
		painter.drawRoundedRect(button->geometry(), 9, 9);
	}

	/* Only the position changes. The fill stays solid up to the inset rim. */
	QRectF face = m_choices.checkedButton()->geometry();
	if (m_slide.state() == QAbstractAnimation::Running) {
		const int from = m_choices.button(Light)->x(), to = m_choices.button(Dark)->x();
		face.moveLeft(from+(to-from)*m_slide.currentValue().toReal());
	}
	painter.setPen(QColor(dark ? "#4C947D" : "#8CC9AD"));
	painter.setBrush(QColor(dark ? "#20493D" : "#D1F0E0"));
	painter.drawRoundedRect(face.adjusted(.5, .5, -.5, -.5), 8.5, 8.5);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QColor(255, 255, 255, dark ? 21 : 189));
	painter.drawRoundedRect(face.adjusted(1.5, 1.5, -1.5, -1.5), 7.5, 7.5);
}
