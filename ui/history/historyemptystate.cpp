#include "ui/history/historyemptystate.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>

namespace {

constexpr int revealMs = 500;
constexpr qreal artWidth = 160;
constexpr qreal artHeight = 122;

struct Colors {
	bool dark;
	QColor leaf{dark ? "#80D7B9" : "#8FDBC2"};
	QColor deep{dark ? "#156452" : "#126955"};
	QColor jade{dark ? "#80D9B7" : "#217F69"};
	QColor rim{dark ? "#63AA97" : "#5A9D85"};
	QColor edge{dark ? "#344E49" : "#BCD8CB"};
	QColor highlight{dark ? "#B0F5E1" : "#C4F4E4"};
	QColor pearl{dark ? "#DDFFF7" : "#FFFFFF"};
	QColor shadow{dark ? "#000A07" : "#153E32"};
};

QColor translucent(QColor color, qreal opacity)
{
	color.setAlphaF(opacity);
	return color;
}

void stroke(QPainter &p, const QColor &color, qreal width)
{
	p.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);
}

void ground(QPainter &p, const Colors &c)
{
	QRadialGradient shade(.5, .5, .5);
	shade.setCoordinateMode(QGradient::ObjectBoundingMode);
	shade.setColorAt(0, translucent(c.shadow, .32));
	shade.setColorAt(.55, translucent(c.shadow, .14));
	shade.setColorAt(1, translucent(c.shadow, 0));
	p.setPen(Qt::NoPen);
	p.setBrush(shade);
	p.drawEllipse(QPointF(78, 106), 66, 9);
	p.drawEllipse(QPointF(117, 109), 30, 5);
}

void backSheet(QPainter &p, const Colors &c)
{
	QLinearGradient jade(27, 17, 75, 96);
	jade.setColorAt(0, c.leaf);
	jade.setColorAt(1, c.deep);
	p.setPen(Qt::NoPen);
	p.setBrush(c.deep);
	p.drawRoundedRect(QRectF(27, 19.5, 67, 79), 10, 10);
	p.setBrush(jade);
	p.drawRoundedRect(QRectF(27, 17, 67, 79), 10, 10);
	stroke(p, translucent(c.pearl, .36), 1);
	p.drawRoundedRect(QRectF(28, 18, 65, 77), 9, 9);
}

void middleSheet(QPainter &p, const Colors &c)
{
	p.setPen(QPen(c.rim, 1.2));
	p.setBrush(c.leaf);
	p.drawRoundedRect(QRectF(45, 12, 65, 81), 9, 9);
	stroke(p, translucent(c.pearl, .52), 1);
	p.drawRoundedRect(QRectF(46, 13, 63, 79), 8, 8);
}

void frontSheet(QPainter &p, const Colors &c)
{
	QLinearGradient page(35, 20, 89, 98);
	page.setColorAt(0, QColor(c.dark ? "#526F67" : "#FFFFFC"));
	page.setColorAt(.62, QColor(c.dark ? "#354E48" : "#F6FBF6"));
	page.setColorAt(1, c.edge);
	p.setPen(Qt::NoPen);
	p.setBrush(translucent(c.shadow, .21));
	p.drawRoundedRect(QRectF(35, 24, 67, 79), 9, 9);
	p.setPen(QPen(c.rim, 1.1));
	p.setBrush(c.edge);
	p.drawRoundedRect(QRectF(35, 22, 67, 79), 9, 9);
	p.setBrush(page);
	p.drawRoundedRect(QRectF(35, 20, 67, 78), 9, 9);
	stroke(p, translucent(c.pearl, .67), 1);
	p.drawRoundedRect(QRectF(36.3, 21.3, 64.4, 75.4), 7.7, 7.7);
	stroke(p, c.jade, 5.2);
	p.drawLine(49, 38, 69, 38);
	stroke(p, QColor(c.dark ? "#85AFA0" : "#ACCABE"), 3.8);
	p.drawLine(49, 51, 86, 51);
	p.drawLine(49, 62, 82, 62);
	p.drawLine(49, 73, 70, 73);

	QPainterPath clip(QPointF(87, 20));
	clip.lineTo(87, 13);
	clip.arcTo(77, 8, 10, 10, 0, 180);
	clip.lineTo(77, 28);
	clip.arcTo(77, 24.85, 6.3, 6.3, 180, 180);
	clip.lineTo(83.3, 19);
	stroke(p, translucent(c.shadow, .22), 3.5);
	p.drawPath(clip.translated(0, 1.2));
	stroke(p, QColor(c.dark ? "#91EED2" : "#427D71"), 2.7);
	p.drawPath(clip);
}

void magnifier(QPainter &p, const Colors &c)
{
	const QPointF center(96, 69.5);
	QLinearGradient metal(0, 0, .85, 1);
	metal.setCoordinateMode(QGradient::ObjectBoundingMode);
	metal.setColorAt(0, c.highlight);
	metal.setColorAt(.28, c.leaf);
	metal.setColorAt(.7, c.jade);
	metal.setColorAt(1, c.deep);
	stroke(p, translucent(c.shadow, .17), 5);
	p.drawEllipse(QPointF(95, 73), 23.5, 23.5);
	stroke(p, translucent(c.shadow, .17), 11);
	p.drawLine(112, 90, 130, 108);

	p.save();
	p.translate(96, 70);
	p.rotate(-45);
	stroke(p, c.deep, 8);
	p.drawLine(0, 21, 0, 36);
	stroke(p, c.highlight, 2);
	p.drawLine(-2, 24, -2, 33);
	p.setPen(Qt::NoPen);
	p.setBrush(c.deep);
	p.drawRoundedRect(QRectF(-6.5, 28, 13, 28), 5.3, 5.3);
	p.setPen(QPen(c.deep, .9));
	p.setBrush(metal);
	p.drawRoundedRect(QRectF(-6.5, 27, 12, 27.5), 5.3, 5.3);
	stroke(p, translucent(c.pearl, .43), 1.6);
	p.drawLine(-4, 33, -4, 49);
	stroke(p, c.highlight, 1.6);
	p.drawLine(-6, 32, 5, 32);
	p.restore();

	QLinearGradient glass(81, 52, 111, 88);
	glass.setColorAt(0, QColor(c.dark ? "#729F96" : "#F0FFFB"));
	glass.setColorAt(.71, QColor(c.dark ? "#426D66" : "#C6EFE2"));
	glass.setColorAt(1, QColor(c.dark ? "#264B44" : "#8ED6C3"));
	p.setPen(Qt::NoPen);
	p.setBrush(c.deep);
	p.drawEllipse(QPointF(96, 70.8), 26.1, 26.1);
	p.setPen(QPen(c.rim, 1.1));
	p.setBrush(metal);
	p.drawEllipse(center, 25.5, 25.5);
	stroke(p, translucent(c.pearl, .55), 1.25);
	p.drawEllipse(center, 24.4, 24.4);
	p.setPen(QPen(c.deep, 1.4));
	p.setBrush(glass);
	p.drawEllipse(center, 20.7, 20.7);
	stroke(p, QColor(c.dark ? "#8ED8C1" : "#74AFA0"), 4.9);
	p.drawLine(QLineF(81, 62.8, 105, 61.5));
	p.drawLine(QLineF(81, 75.8, 93, 75.2));
	QPainterPath glint(QPointF(78, 69));
	glint.cubicTo(78, 57, 90, 49, 102, 53);
	glint.cubicTo(98, 54, 89, 61, 85, 75);
	glint.cubicTo(82, 76, 78, 74, 78, 69);
	p.fillPath(glint, translucent(c.pearl, .27));
	stroke(p, translucent(c.pearl, .86), 2.4);
	p.drawArc(QRectF(79, 52.5, 34, 34), 96*16, 41*16);
	stroke(p, translucent(c.pearl, .57), 1.8);
	p.drawArc(QRectF(79, 52.5, 34, 34), -60*16, 33*16);
}

qreal progress(int ms, int delay, int duration)
{
	static const QEasingCurve ease = [] {
		QEasingCurve curve(QEasingCurve::BezierSpline);
		curve.addCubicBezierSegment({.24, .74}, {.33, 1}, {1, 1});
		return curve;
	}();
	return ease.valueForProgress(qBound(0.0, qreal(ms-delay)/duration, 1.0));
}

void drawStack(QPainter &p, int ms, const Colors &colors)
{
	p.save();
	const qreal shade = progress(ms, 0, 285);
	p.setOpacity(shade);
	p.translate(80, 0);
	p.scale(.6 + .4*shade, 1);
	p.translate(-80, 0);
	ground(p, colors);
	p.restore();

	/* Move from the initial pose past the resting pose, then settle. */
	struct Pose {
		QPointF offset;
		qreal turn;
		qreal scale = 1;
	};
	const auto layer = [&](auto draw, int delay, int duration, QPointF pivot, qreal angle,
			       Pose from, Pose overshoot) {
		const qreal t = progress(ms, delay, duration);
		if (t <= 0) return;
		const qreal enter = qMin(t/.78, 1.0);
		const qreal peak = t < .78 ? enter : (1-t)/.22;
		const qreal size = 1 + (from.scale-1)*(1-enter) + (overshoot.scale-1)*peak;
		p.save();
		p.setOpacity(enter);
		p.translate(pivot + from.offset*(1-enter) + overshoot.offset*peak);
		p.rotate(angle + from.turn*(1-enter) + overshoot.turn*peak);
		p.scale(size, size);
		p.translate(-pivot);
		draw(p, colors);
		p.restore();
	};
	layer(backSheet, 0, 305, {62, 58}, -13, {{9, 11}, 13, .96}, {{-1, -1}, -1.5});
	layer(middleSheet, 40, 305, {77, 56}, 10, {{-6, 10}, -13, .97}, {{1, -1}, 1});
	layer(frontSheet, 65, 295, {69, 62}, -3, {{0, 13}, 3, .97}, {{0, -1}, -.4});
	layer(magnifier, 140, 360, {104, 85}, 0, {{-16, -7}, -16, .82}, {{1.7, .6}, 1.8, 1.015});
}

}

HistoryEmptyState::HistoryEmptyState(QWidget *parent) : QLabel(parent), m_reveal(this)
{
	setObjectName("EmptyState");
	setAlignment(Qt::AlignCenter);
	setTextFormat(Qt::PlainText);
	setAttribute(Qt::WA_TransparentForMouseEvents);
	hide();
	m_reveal.setDuration(revealMs);
	m_reveal.setStartValue(0);
	m_reveal.setEndValue(revealMs);
	connect(&m_reveal, &QVariantAnimation::valueChanged, this, [this] { update(); });
}

void HistoryEmptyState::setState(State state)
{
	if (state == m_state) return;
	m_state = state;
	m_reveal.stop();
	switch (state) {
	case Hidden:
		hide();
		return;
	case EmptyHistory:
		setText(QObject::tr("Copy something to get started"));
		break;
	case EmptyFavorites:
		setText(QObject::tr("Right-click an item in history to add it to Favorites"));
		break;
	case NoMatches:
		setText(QObject::tr("No matching items"));
		break;
	}
	show();
	if (state == NoMatches && isVisible() && style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0)
		m_reveal.start();
}

void HistoryEmptyState::hideEvent(QHideEvent *event)
{
	m_reveal.stop();
	QLabel::hideEvent(event);
}

void HistoryEmptyState::paintEvent(QPaintEvent *event)
{
	const int line = qMax(21, fontMetrics().height());
	const int gap = 10;
	const qreal scale = qMin(qMin(142, width())/artWidth, (height()-line-gap)/artHeight);
	if (m_state != NoMatches || scale*artHeight < 36) return QLabel::paintEvent(event);

	const int ms = m_reveal.state() == QAbstractAnimation::Running ? m_reveal.currentTime() : revealMs;
	const qreal top = (height()-line-gap-scale*artHeight)/2;
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.translate((width()-scale*artWidth)/2, top);
	painter.scale(scale, scale);
	drawStack(painter, ms, Colors{dark});
	painter.restore();

	const qreal caption = progress(ms, 160, 305);
	painter.setOpacity(caption);
	painter.setPen(QColor(dark ? "#B4BCB9" : "#303735"));
	painter.drawText(QRectF(0, top + scale*artHeight + gap + 4*(1-caption), width(), line),
		Qt::AlignCenter, fontMetrics().elidedText(text(), Qt::ElideRight, width()));
}
