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
	QColor pageTop{dark ? "#526F67" : "#FFFFFC"};
	QColor pageBottom{dark ? "#354E48" : "#F6FBF6"};
	QColor rule{dark ? "#85AFA0" : "#ACCABE"};
	QColor seam{dark ? "#0F4236" : "#186454"};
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

void ground(QPainter &p, const Colors &c, bool folder)
{
	QRadialGradient shade(.5, .5, .5);
	shade.setCoordinateMode(QGradient::ObjectBoundingMode);
	shade.setColorAt(0, translucent(c.shadow, folder ? .46 : .32));
	shade.setColorAt(.55, translucent(c.shadow, folder ? .17 : .14));
	shade.setColorAt(1, translucent(c.shadow, 0));
	p.setPen(Qt::NoPen);
	p.setBrush(shade);
	p.drawEllipse(QPointF(78, 106), 66, 9);
	p.drawEllipse(QPointF(folder ? 111 : 117, 109), 30, 5);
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
	page.setColorAt(0, c.pageTop);
	page.setColorAt(.62, c.pageBottom);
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
	stroke(p, c.rule, 3.8);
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

void folderBack(QPainter &p, const Colors &c)
{
	QLinearGradient base(24, 22, 51, 103);
	base.setColorAt(0, QColor(c.dark ? "#62BCA6" : "#6DCEB1"));
	base.setColorAt(.55, c.deep);
	base.setColorAt(1, c.seam);
	QPainterPath back(QPointF(24, 93));
	back.lineTo(19, 32);
	back.quadTo(18, 22, 28, 22);
	back.lineTo(53, 22);
	back.quadTo(59, 22, 63, 27);
	back.lineTo(69, 33);
	back.lineTo(115, 33);
	back.quadTo(125, 33, 125, 43);
	back.lineTo(125, 94);
	back.quadTo(125, 103, 115, 103);
	back.lineTo(35, 103);
	back.quadTo(25, 103, 24, 93);
	p.setPen(QPen(c.seam, 1.45));
	p.setBrush(base);
	p.drawPath(back);
	QPainterPath lip(QPointF(21, 40));
	lip.lineTo(20.6, 32);
	lip.quadTo(20, 23.5, 28, 23.5);
	lip.lineTo(53, 23.5);
	lip.quadTo(58, 23.5, 62, 28);
	lip.lineTo(68, 34.5);
	lip.lineTo(115, 34.5);
	lip.quadTo(123.5, 34.5, 123.5, 43);
	stroke(p, translucent(c.highlight, .73), 1.5);
	p.drawPath(lip);
}

void folderSheets(QPainter &p, const Colors &c)
{
	p.save();
	p.translate(82, 55);
	p.rotate(10);
	p.translate(-82, -55);
	p.setPen(QPen(c.rim, 1.1));
	p.setBrush(c.edge);
	p.drawRoundedRect(QRectF(46, 16, 70, 72), 8.4, 8.4);
	stroke(p, translucent(c.pearl, .53), 1.5);
	p.drawRoundedRect(QRectF(47, 17, 68, 70), 7.4, 7.4);
	p.restore();

	p.translate(75, 58);
	p.rotate(-5);
	p.translate(-75, -58);
	QLinearGradient page(42, 29, 66, 86);
	page.setColorAt(0, c.pageTop);
	page.setColorAt(.6, c.pageBottom);
	page.setColorAt(1, c.edge);
	p.setPen(QPen(c.rim, 1.1));
	p.setBrush(page);
	p.drawRoundedRect(QRectF(34, 26, 79, 63), 8.4, 8.4);
	stroke(p, translucent(c.pearl, .74), 1);
	p.drawRoundedRect(QRectF(35.4, 27.4, 76.2, 60.2), 7, 7);
	stroke(p, c.jade, 4.5);
	p.drawLine(46, 38, 67, 38);
	stroke(p, c.rule, 3.8);
	p.drawLine(46, 48, 88, 48);
}

void folderCover(QPainter &p, const Colors &c)
{
	QLinearGradient jade(43, 40, 82, 102);
	jade.setColorAt(0, QColor(c.dark ? "#82DABB" : "#A1EAD1"));
	jade.setColorAt(.54, QColor(c.dark ? "#43AC90" : "#64CAB0"));
	jade.setColorAt(1, QColor(c.dark ? "#28816F" : "#3AA189"));
	QPainterPath cover(QPointF(25, 94));
	cover.lineTo(18, 60);
	cover.quadTo(16, 51, 26, 51);
	cover.lineTo(66, 51);
	cover.quadTo(70, 51, 73, 47);
	cover.lineTo(77, 43);
	cover.quadTo(80, 40, 86, 40);
	cover.lineTo(126, 40);
	cover.quadTo(136, 40, 134, 51);
	cover.lineTo(126, 94);
	cover.quadTo(124, 102, 115, 102);
	cover.lineTo(36, 102);
	cover.quadTo(27, 102, 25, 94);
	p.fillPath(cover.translated(0, 2), c.seam);
	p.setPen(QPen(QColor(c.dark ? "#80CBB7" : "#368A72"), 1.3));
	p.setBrush(jade);
	p.drawPath(cover);
	stroke(p, translucent(c.pearl, .6), 1.6);
	QTransform inset;
	inset.translate(76, 71);
	inset.scale(.974, .95);
	inset.translate(-76, -71);
	p.drawPath(inset.map(cover));
	stroke(p, translucent(c.seam, .29), 5);
	p.drawLine(36, 65, 54, 65);
	stroke(p, translucent(c.pearl, .86), 4.1);
	p.drawLine(36, 64, 54, 64);
}

void goldStar(QPainter &p, const Colors &c)
{
	const QColor edge(c.dark ? "#AA6E22" : "#B57825");
	const QColor sun(c.dark ? "#FFF3C0" : "#FFF9D6");
	QLinearGradient gold(95, 51, 116, 108);
	gold.setColorAt(0, QColor(c.dark ? "#FFEDAC" : "#FFE89D"));
	gold.setColorAt(.5, QColor(c.dark ? "#FFD86D" : "#FFD061"));
	gold.setColorAt(1, QColor(c.dark ? "#F1AB4D" : "#EFA239"));
	static const QPainterPath star = [] {
		QPainterPath path(QPointF(108, 54));
		path.quadTo(110, 49, 113, 54);
		path.lineTo(120, 68);
		path.quadTo(120.6, 69.3, 122.5, 69.6);
		path.lineTo(137.2, 72);
		path.quadTo(143, 73, 139, 77.2);
		path.lineTo(128.1, 87.6);
		path.quadTo(127, 88.6, 127.4, 90.3);
		path.lineTo(129.8, 105);
		path.quadTo(130.5, 110.2, 125.6, 107.8);
		path.lineTo(112.1, 100.8);
		path.quadTo(110.4, 100, 108.8, 100.8);
		path.lineTo(95.5, 107.8);
		path.quadTo(90.5, 110.3, 91.3, 105);
		path.lineTo(93.7, 90.2);
		path.quadTo(94, 88.6, 92.9, 87.5);
		path.lineTo(82.2, 77);
		path.quadTo(78.2, 73.1, 83.8, 72.1);
		path.lineTo(98.8, 69.6);
		path.quadTo(100.3, 69.3, 101, 68);
		path.closeSubpath();
		return path;
	}();
	QTransform shadow;
	shadow.translate(108.5, 85.8);
	shadow.scale(1.05, 1.05);
	shadow.translate(-110.5, -82);
	p.fillPath(shadow.map(star), translucent(c.shadow, .28));
	p.setPen(QPen(edge, 1.6));
	p.setBrush(edge);
	p.drawPath(star.translated(0, 1.6));
	p.setPen(QPen(edge, 1.2));
	p.setBrush(gold);
	p.drawPath(star);
	const QPointF center(110.5, 82);
	p.save();
	p.translate(center);
	p.scale(.925, .925);
	p.translate(-center);
	stroke(p, translucent(sun, .8), 1.45);
	p.drawPath(star);
	p.restore();
	p.setPen(Qt::NoPen);
	p.setBrush(translucent(sun, .32));
	p.drawConvexPolygon(QPolygonF{center, {110.5, 56}, {102, 71}});
	p.drawConvexPolygon(QPolygonF{center, {85, 74}, {96, 88}});
	p.drawConvexPolygon(QPolygonF{center, {126.5, 104}, {111, 98}});
	p.setBrush(translucent(edge, .16));
	p.drawConvexPolygon(QPolygonF{center, {136, 74}, {125.5, 88}});
	p.drawConvexPolygon(QPolygonF{center, {110.5, 98}, {95, 104}});
	stroke(p, sun, 2.2);
	p.drawPolyline(QPolygonF{{108, 61}, {103, 71}, {98.5, 72}});
}

QEasingCurve bezier(QPointF first, QPointF second)
{
	QEasingCurve curve(QEasingCurve::BezierSpline);
	curve.addCubicBezierSegment(first, second, {1, 1});
	return curve;
}

qreal progress(int ms, int delay, int duration)
{
	static const auto ease = bezier({.24, .74}, {.33, 1});
	return ease.valueForProgress(qBound(0.0, qreal(ms-delay)/duration, 1.0));
}

void openFolder(QPainter &p, int ms, const Colors &colors)
{
	/* The cover opens about its bottom edge before the star lands. */
	const qreal t = progress(ms, 60, 270);
	if (t <= 0) return;
	const qreal enter = qMin(t/.8, 1.0);
	const qreal peak = t < .8 ? enter : (1-t)/.2;
	p.save();
	p.setOpacity(enter);
	p.translate(0, 104 + 8*(1-enter) - peak);
	p.scale(1, 1 - .37*(1-enter) + .035*peak);
	p.translate(75, 68-104);
	p.rotate(-3);
	p.translate(-75, -68);
	folderCover(p, colors);
	p.restore();

	if (ms <= 140) return;
	static const auto fall = bezier({.25, .04}, {.56, 1});
	static const auto rebound = bezier({0, 0}, {.58, 1});
	static const auto settle = bezier({.42, 0}, {.58, 1});
	const qreal phase = (ms-140)/360.0;
	const qreal landed = fall.valueForProgress(qMin(phase/.6, 1.0));
	const qreal bounce = rebound.valueForProgress(qBound(0.0, (phase-.6)/.21, 1.0));
	const qreal rest = settle.valueForProgress(qBound(0.0, (phase-.81)/.19, 1.0));
	const qreal impact = landed - bounce;
	const qreal lift = bounce - rest;
	const qreal size = 1 - .38*(1-landed) + .06*impact - .015*lift;
	p.save();
	p.setOpacity(landed);
	p.translate(110 + 5*(1-landed), 81 - 29*(1-landed) + 1.7*impact - lift);
	p.rotate(8 - 25*(1-landed) + 3*impact - 1.2*lift);
	p.scale(size, size);
	p.translate(-110, -81);
	goldStar(p, colors);
	p.restore();
}

void drawIllustration(QPainter &p, int ms, const Colors &colors, bool folder)
{
	p.save();
	const qreal shade = progress(ms, 0, folder ? 275 : 285);
	p.setOpacity(shade);
	p.translate(80, 0);
	p.scale(1 - (folder ? .43 : .4)*(1-shade), 1);
	p.translate(-80, 0);
	ground(p, colors, folder);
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
	if (folder) {
		layer(folderBack, 0, 300, {74, 65}, -3, {{0, 12}, -5, .94}, {{0, -1}, .6});
		layer(folderSheets, 38, 290, {76, 62}, 0, {{0, 23}, 9, .9}, {{0, -2}, -1.1});
		openFolder(p, ms, colors);
		return;
	}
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
	if ((state == NoMatches || state == EmptyFavorites) && isVisible() &&
		style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0)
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
	if ((m_state != NoMatches && m_state != EmptyFavorites) || scale*artHeight < 36)
		return QLabel::paintEvent(event);

	const int ms = m_reveal.state() == QAbstractAnimation::Running ? m_reveal.currentTime() : revealMs;
	const qreal top = (height()-line-gap-scale*artHeight)/2;
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.translate((width()-scale*artWidth)/2, top);
	painter.scale(scale, scale);
	drawIllustration(painter, ms, Colors{dark}, m_state == EmptyFavorites);
	painter.restore();

	const qreal caption = progress(ms, 160, 305);
	painter.setOpacity(caption);
	painter.setPen(QColor(dark ? "#B4BCB9" : "#303735"));
	painter.drawText(QRectF(0, top + scale*artHeight + gap + 4*(1-caption), width(), line),
		Qt::AlignCenter, fontMetrics().elidedText(text(), Qt::ElideRight, width()));
}
