#include "ui/dialogs/syncactionbutton.h"
#include "ui/common/controlmotion.h"
#include "ui/common/syncicon.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>

namespace {

constexpr int glyphSize = 16;
constexpr int gap = 7;

void drawAction(QPainter &painter, SyncActionButton::Action action)
{
	using Action = SyncActionButton::Action;
	QPainterPath path;
	switch (action) {
	case Action::Save:
		path.moveTo(4.7, 2.6);
		path.lineTo(13.3, 2.6);
		path.lineTo(17.4, 6.7);
		path.lineTo(17.4, 15.3);
		path.quadTo(17.4, 17.4, 15.3, 17.4);
		path.lineTo(4.7, 17.4);
		path.quadTo(2.6, 17.4, 2.6, 15.3);
		path.lineTo(2.6, 4.7);
		path.quadTo(2.6, 2.6, 4.7, 2.6);
		path.moveTo(6.1, 2.6);
		path.lineTo(6.1, 7);
		path.lineTo(12.7, 7);
		path.lineTo(12.7, 2.6);
		path.moveTo(6, 17.4);
		path.lineTo(6, 12.3);
		path.quadTo(6, 11.3, 7, 11.3);
		path.lineTo(13, 11.3);
		path.quadTo(14, 11.3, 14, 12.3);
		path.lineTo(14, 17.4);
		break;
	case Action::Test:
		path.moveTo(1.5, 10);
		path.lineTo(5.7, 10);
		path.lineTo(7.9, 3.5);
		path.lineTo(12.1, 16.5);
		path.lineTo(14.3, 10);
		path.lineTo(18.5, 10);
		break;
	case Action::Sync:
		drawSyncArrows(painter);
		return;
	}
	painter.drawPath(path);
}

}

SyncActionButton::SyncActionButton(Action action, const QString &text, QWidget *parent)
	: QPushButton(text, parent), m_action(action)
{
	setObjectName("SyncAction");
	setAccessibleName(text);
	setAutoDefault(false);
	setFlat(true);
	setAttribute(Qt::WA_LayoutUsesWidgetRect);
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
	QFont label = font();
	label.setPixelSize(12);
	label.setWeight(QFont::DemiBold);
	setFont(label);

	QEasingCurve ease(QEasingCurve::BezierSpline);
	ease.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
	m_hover.setEasingCurve(ease);
	m_hover.setDuration(145);
	for (auto *motion : {&m_hover, &m_icon}) {
		motion->setStartValue(0.0);
		motion->setEndValue(1.0);
		connect(motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
	}
	m_reset.setSingleShot(true);
	connect(&m_reset, &QTimer::timeout, this, [this] { setState(State::Idle); });
}

QSize SyncActionButton::sizeHint(void) const
{
	return QSize(fontMetrics().horizontalAdvance(text())+glyphSize+gap+28, 35);
}

void SyncActionButton::setState(State state)
{
	if (state == m_state) return;
	m_state = state;
	m_reset.stop();
	if (state == State::Done) m_reset.start(1150);
	animateIcon();
	update();
}

void SyncActionButton::finish(bool success)
{
	/* A scheduled sync has no initiating button. */
	if (m_state == State::Running)
		setState(success ? State::Done : State::Idle);
}

void SyncActionButton::animateIcon(void)
{
	m_icon.stop();
	if (!isVisible() || m_state == State::Idle ||
	    style()->styleHint(QStyle::SH_Widget_Animation_Duration) <= 0) return;
	const bool running = m_state == State::Running;
	m_icon.setLoopCount(running ? -1 : 1);
	m_icon.setDuration(running ? 770 : 210);
	m_icon.setEasingCurve(running ? QEasingCurve::Linear : QEasingCurve::OutQuad);
	m_icon.start();
}

void SyncActionButton::enterEvent(QEnterEvent *event)
{
	ControlMotion::animate(this, m_hover, true);
	QPushButton::enterEvent(event);
}

void SyncActionButton::leaveEvent(QEvent *event)
{
	ControlMotion::animate(this, m_hover, false);
	QPushButton::leaveEvent(event);
}

void SyncActionButton::showEvent(QShowEvent *event)
{
	QPushButton::showEvent(event);
	if (m_state == State::Running) animateIcon();
}

void SyncActionButton::hideEvent(QHideEvent *event)
{
	m_icon.stop();
	ControlMotion::animate(this, m_hover, false);
	QPushButton::hideEvent(event);
}

void SyncActionButton::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	const bool primary = m_action == Action::Save;
	const qreal emphasis = m_state != State::Idle || isDown() ? 1.0 : m_hover.currentValue().toReal();
	const auto tint = [dark, emphasis](const char *light, const char *night,
					  const char *lightHover, const char *nightHover) {
		return ControlMotion::blend(QColor(dark ? night : light),
			QColor(dark ? nightHover : lightHover), emphasis);
	};
	const QColor fill = primary ? tint("#237B68", "#76C5AA", "#196B58", "#94DCC1")
				    : tint("#FBFEF9", "#252E2B", "#DDF3E8", "#20493D");
	const QColor rim = primary ? fill : tint("#A5CEBB", "#477462", "#77B89F", "#65AD93");
	const QColor ink = primary ? QColor(dark ? "#13382C" : "#FFFFFF") : QColor(dark ? "#A8EED3" : "#115F4B");
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	if (!isEnabled() && m_state != State::Running) painter.setOpacity(.5);
	painter.setPen(rim);
	painter.setBrush(fill);
	painter.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 9.5, 9.5);
	painter.setBrush(Qt::NoBrush);
	if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
		painter.setPen(QPen(ink, 1.5));
		painter.drawRoundedRect(rect().adjusted(3, 3, -3, -3), 7, 7);
	}
	painter.setPen(ink);
	painter.drawText(rect().adjusted(14+glyphSize+gap, 0, -14, 0), Qt::AlignCenter, text());
	painter.translate(14+glyphSize*.5, height()*.5);
	painter.scale(glyphSize/20.0, glyphSize/20.0);
	painter.setPen(QPen(ink, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	const qreal progress = m_icon.state() == QAbstractAnimation::Running ? m_icon.currentValue().toReal() : 1.0;
	switch (m_state) {
	case State::Idle:
		painter.translate(-10, -10);
		drawAction(painter, m_action);
		break;
	case State::Running:
		painter.rotate(progress*360);
		painter.setPen(QPen(ink, 2.25, Qt::SolidLine, Qt::RoundCap));
		painter.drawArc(QRectF(-8.8, -8.8, 17.6, 17.6), 45*16, 270*16);
		break;
	case State::Done: {
		const qreal scale = .8+.2*progress;
		painter.scale(scale, scale);
		painter.setOpacity(.1+.9*progress);
		painter.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		QPainterPath tick;
		tick.moveTo(-7.8, -.3);
		tick.lineTo(-2.2, 5.3);
		tick.lineTo(7.8, -5.3);
		painter.drawPath(tick);
		break;
	}
	}
}
