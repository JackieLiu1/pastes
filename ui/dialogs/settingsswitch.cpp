#include "ui/dialogs/settingsswitch.h"
#include "ui/common/controlmotion.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>

namespace {
constexpr qreal travel = 20;
constexpr qreal stretch = 4;
constexpr int pressTime = 85;
constexpr int slideTime = 210;
}

SettingsSwitch::SettingsSwitch(const QString &label, bool checked, QWidget *parent)
	: QAbstractButton(parent), m_motion(this)
{
	setCheckable(true);
	setChecked(checked);
	setFixedSize(46, 28);
	setFocusPolicy(Qt::StrongFocus);
	setAccessibleName(label);
	setToolTip(label);
	setAttribute(Qt::WA_Hover);
	m_target = resting();
	m_motion.setStartValue(0.0);
	m_motion.setEndValue(1.0);
	connect(&m_motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
	connect(this, &QAbstractButton::pressed, this, [this] {
		animate({qreal(isChecked()), stretch, qreal(isChecked())}, pressTime);
	});
	connect(this, &QAbstractButton::toggled, this, [this] {
		animate(resting(), slideTime);
	});
	connect(this, &QAbstractButton::released, this, [this] {
		m_dragging = false;
		if (m_target.stretch > 0) animate(resting(), slideTime);
	});
}

SettingsSwitch::Thumb SettingsSwitch::resting(void) const
{
	return {qreal(isChecked()), 0, qreal(isChecked())};
}

SettingsSwitch::Thumb SettingsSwitch::thumb(void) const
{
	if (m_motion.state() == QAbstractAnimation::Stopped) return m_target;
	const qreal t = m_motion.currentValue().toReal();
	const qreal ease = 1-(1-t)*(1-t)*(1-t);
	const qreal distance = m_target.position-m_from.position;
	/* The leading edge gets ahead of the trailing edge in mid-slide.
	 * Both ends stay inside the track, including on a quick reversal. */
	const qreal width = m_from.stretch+(m_target.stretch-m_from.stretch)*ease;
	const qreal pulse = 4*ease*(1-ease)*qAbs(distance);
	const qreal mark = m_target.tick ? qBound(0.0, (t-.31)/.65, 1.0) : qMin(1.0, t*2.5);
	return {m_from.position+distance*ease, width+(stretch-width)*pulse,
		m_from.tick+(m_target.tick-m_from.tick)*mark};
}

void SettingsSwitch::animate(Thumb target, int duration)
{
	m_from = thumb();
	m_motion.stop();
	m_target = target;
	if (isVisible() && style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
		m_motion.setDuration(duration);
		m_motion.start();
	}
	update();
}

void SettingsSwitch::reset(void)
{
	setDown(false);
	m_dragging = false;
	m_motion.stop();
	m_target = resting();
	update();
}

void SettingsSwitch::restoreChecked(bool checked)
{
	/* A successful login-item write immediately reads back the same value.
	 * Let the slide finish unless the system actually corrected it. */
	if (checked == isChecked()) return;
	QSignalBlocker blocker(this);
	setChecked(checked);
	reset();
}

bool SettingsSwitch::event(QEvent *event)
{
	const auto type = event->type();
	if (type == QEvent::Hide || (type == QEvent::EnabledChange && !isEnabled()) ||
	    (isDown() && (type == QEvent::UngrabMouse || type == QEvent::WindowDeactivate ||
			  type == QEvent::FocusOut)))
		reset();
	return QAbstractButton::event(event);
}

bool SettingsSwitch::hitButton(const QPoint &point) const
{
	const int margin = m_dragging ? 13 : 0;
	return rect().adjusted(-margin, -margin, margin, margin).contains(point);
}

void SettingsSwitch::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) m_pressX = event->position().x();
	QAbstractButton::mousePressEvent(event);
}

void SettingsSwitch::track(qreal x)
{
	const qreal dx = x-m_pressX;
	if (!m_dragging && qAbs(dx) < 3) return;
	m_dragging = true;
	m_motion.stop();
	m_target = {qBound(0.0, qreal(isChecked())+dx/travel, 1.0), stretch, qreal(isChecked())};
	update();
}

void SettingsSwitch::mouseMoveEvent(QMouseEvent *event)
{
	if (event->buttons().testFlag(Qt::LeftButton)) {
		if (isDown()) track(event->position().x());
		event->accept();
		return;
	}
	QAbstractButton::mouseMoveEvent(event);
}

void SettingsSwitch::mouseReleaseEvent(QMouseEvent *event)
{
	if (isDown() && event->button() == Qt::LeftButton) {
		/* A fast drag can deliver only the final position. Commit via the
		 * normal button click just once, and only on a change of side. */
		track(event->position().x());
		if (!hitButton(event->position().toPoint()) ||
		    (m_dragging && (m_target.position >= .5) == isChecked())) {
			setDown(false);
			event->accept();
			emit released();
			return;
		}
	}
	QAbstractButton::mouseReleaseEvent(event);
}

void SettingsSwitch::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	const QColor off(dark ? "#505A55" : "#C9D4CD");
	const QColor on(dark ? "#76C5AA" : "#237B68");
	const Thumb frame = thumb();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	if (!isEnabled()) painter.setOpacity(.4);
	if (hasFocus() || (isEnabled() && underMouse())) {
		QColor ring = on;
		ring.setAlpha(hasFocus() ? 176 : 30);
		painter.setPen(QPen(ring, 1));
		painter.drawRoundedRect(QRectF(.5, .5, 45, 27), 13.5, 13.5);
	}

	/* Blend one solid color for the entire track. Keep both strokes at
	 * the perimeter so the center stays flat throughout the gesture. */
	painter.setBrush(ControlMotion::blend(off, on, frame.position));
	painter.setPen(QPen(dark ? QColor(0, 0, 0, 61) : QColor(24, 62, 48, 46), 1));
	painter.drawRoundedRect(QRectF(1.5, 2.5, 43, 23), 11.5, 11.5);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(QColor(255, 255, 255, dark ? 61 : 105), 1));
	painter.drawRoundedRect(QRectF(2.5, 3.5, 41, 21), 10.5, 10.5);

	const QRectF knob(4+(travel-frame.stretch)*frame.position, 5, 18+frame.stretch, 18);
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(dark ? "#F7FCFA" : "#FFFFFF"));
	painter.drawRoundedRect(knob, 9, 9);
	if (frame.tick <= 0) return;
	painter.translate(knob.center()-QPointF(6, 6));
	painter.setOpacity(painter.opacity()*qMin(1.0, frame.tick*2));
	painter.setPen(QPen(QColor(dark ? "#17624F" : "#17634E"), 1.75,
		Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.setBrush(Qt::NoBrush);
	const QLineF first(2, 6.2, 4.8, 9), second(4.8, 9, 10, 3.3);
	QPainterPath tick(first.p1());
	tick.lineTo(first.pointAt(qMin(1.0, frame.tick*3)));
	if (frame.tick > 1.0/3) tick.lineTo(second.pointAt((frame.tick*3-1)/2));
	painter.drawPath(tick);
}
