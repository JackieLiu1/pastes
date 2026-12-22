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

void clipboardBack(QPainter &p, const Colors &c)
{
	const QColor ridge(c.dark ? "#65BEA4" : "#256E5D");
	const QColor deep(c.dark ? "#226E5E" : "#15735D");
	QLinearGradient board(42, 15, 79, 104);
	board.setColorAt(0, QColor(c.dark ? "#88E0C1" : "#95E9CC"));
	board.setColorAt(.4, QColor(c.dark ? "#55BC9E" : "#52C3A0"));
	board.setColorAt(1, deep);
	p.setPen(QPen(ridge, 1.2));
	p.setBrush(deep);
	p.drawRoundedRect(QRectF(26.5, 17.5, 83, 89.5), 11, 11);
	p.setPen(QPen(ridge, 1.3));
	p.setBrush(board);
	p.drawRoundedRect(QRectF(26.5, 15, 83, 89.5), 11, 11);
	stroke(p, translucent(c.highlight, .72), 1.5);
	p.drawRoundedRect(QRectF(28, 16.5, 80, 86.5), 9.5, 9.5);
	QPainterPath shine(QPointF(31, 30));
	shine.lineTo(31, 26);
	shine.quadTo(31, 19.4, 38, 19.4);
	shine.lineTo(52, 19.4);
	stroke(p, translucent(c.pearl, .54), 1.5);
	p.drawPath(shine);
}

void clipboardPaper(QPainter &p, const Colors &c)
{
	QLinearGradient page(50, 23, 66, 95);
	page.setColorAt(0, c.pageTop);
	page.setColorAt(.68, c.pageBottom);
	page.setColorAt(1, QColor(c.dark ? "#2C443D" : "#E2EEE6"));
	p.setPen(Qt::NoPen);
	p.setBrush(translucent(c.shadow, .22));
	p.drawRoundedRect(QRectF(34, 26, 68.5, 73.5), 6.5, 6.5);
	p.setPen(QPen(QColor(c.dark ? "#65BEA4" : "#256E5D"), 1));
	p.setBrush(c.edge);
	p.drawRoundedRect(QRectF(34, 24.5, 68.5, 73.3), 6.5, 6.5);
	p.setPen(QPen(c.rim, 1));
	p.setBrush(page);
	p.drawRoundedRect(QRectF(34, 22.7, 68.5, 72.7), 6.5, 6.5);
	stroke(p, translucent(c.pearl, .63), 1.3);
	p.drawRoundedRect(QRectF(35.2, 23.9, 66.1, 70.3), 5.4, 5.4);
	stroke(p, c.jade, 5.1);
	p.drawLine(QLineF(46.5, 39.5, 68.5, 39.5));
	stroke(p, c.rule, 3.9);
	p.drawLine(QLineF(46.5, 52, 88.5, 52));
	p.drawLine(QLineF(46.5, 62.5, 83, 62.5));
	p.drawLine(QLineF(46.5, 73, 66.5, 73));
	stroke(p, translucent(c.rule, .52), 3.9);
	p.drawLine(QLineF(46.5, 83.5, 57, 83.5));
}

void clipboardClip(QPainter &p, const Colors &c)
{
	const QColor silver(c.dark ? "#CEDCD9" : "#EDEFF1");
	const QColor steel(c.dark ? "#7D9B94" : "#AFC2BD");
	const QColor glint(c.dark ? "#EBFFF9" : "#FCFFFB");
	const QColor edge(c.dark ? "#60837B" : "#667E77");
	QLinearGradient metal(48, 5, 55, 28);
	metal.setColorAt(0, silver);
	metal.setColorAt(.38, steel);
	metal.setColorAt(.52, silver);
	metal.setColorAt(.83, glint);
	metal.setColorAt(1, steel);
	p.setPen(Qt::NoPen);
	p.setBrush(translucent(c.shadow, .25));
	p.drawRoundedRect(QRectF(47.5, 17.2, 41, 14.2), 5, 5);
	QPainterPath clip(QPointF(52.5, 13));
	clip.lineTo(58, 13);
	clip.quadTo(60.5, 13, 61.2, 10.5);
	clip.cubicTo(64, 3.8, 72, 3.8, 74.8, 10.5);
	clip.quadTo(75.5, 13, 78, 13);
	clip.lineTo(83.5, 13);
	clip.quadTo(88.5, 13, 88.5, 18);
	clip.lineTo(88.5, 24);
	clip.quadTo(88.5, 28.5, 84, 28.5);
	clip.lineTo(52, 28.5);
	clip.quadTo(47.5, 28.5, 47.5, 24);
	clip.lineTo(47.5, 18);
	clip.quadTo(47.5, 13, 52.5, 13);
	p.setPen(QPen(edge, 1.3));
	p.setBrush(metal);
	p.drawPath(clip);
	QPainterPath shine(QPointF(49.2, 18.3));
	shine.quadTo(49.2, 14.6, 53, 14.6);
	shine.lineTo(58.5, 14.6);
	shine.quadTo(61.7, 14.6, 62.8, 11);
	shine.quadTo(64.2, 7.8, 68, 7.8);
	stroke(p, translucent(c.pearl, .85), 1.55);
	p.drawPath(shine);
	p.setBrush(QColor(c.dark ? "#226E5E" : "#15735D"));
	p.setPen(QPen(glint, 1.3));
	p.drawEllipse(QPointF(68, 12.5), 3.2, 3.2);
	stroke(p, translucent(edge, .55), 2.1);
	p.drawLine(QLineF(53.8, 22.5, 82.2, 22.5));
	stroke(p, glint, 1.4);
	p.drawLine(QLineF(53.8, 23.9, 82.2, 23.9));
}

void clipboardPhoto(QPainter &p, const Colors &c)
{
	const QColor edge(c.dark ? "#538478" : "#71A496");
	p.setPen(Qt::NoPen);
	p.setBrush(translucent(c.shadow, .25));
	p.drawRoundedRect(QRectF(75.5, 61.8, 62.5, 49.8), 7.5, 7.5);
	p.setPen(QPen(edge, 1.1));
	p.setBrush(QColor(c.dark ? "#80A69C" : "#C8DCD2"));
	p.drawRoundedRect(QRectF(77.5, 59, 61, 50), 7.5, 7.5);
	p.setBrush(QColor(c.dark ? "#DEEDE5" : "#FFFEF7"));
	p.drawRoundedRect(QRectF(77.5, 57.2, 61, 50), 7.5, 7.5);
	stroke(p, translucent(c.pearl, .75), 1.3);
	p.drawRoundedRect(QRectF(78.8, 58.5, 58.4, 47.4), 6.2, 6.2);

	QPainterPath print;
	print.addRoundedRect(QRectF(82.5, 62.2, 51, 36.7), 4, 4);
	QLinearGradient sky(113, 62, 109, 99);
	sky.setColorAt(0, QColor(c.dark ? "#4E9ABA" : "#85CDE6"));
	sky.setColorAt(1, QColor(c.dark ? "#BBEBDE" : "#EFFAF6"));
	p.fillPath(print, sky);
	QLinearGradient sun(115, 68, 123, 78);
	sun.setColorAt(0, QColor(c.dark ? "#FFF3A1" : "#FFE995"));
	sun.setColorAt(1, QColor(c.dark ? "#F9B53F" : "#FFB442"));
	p.setBrush(sun);
	p.setPen(QPen(QColor(c.dark ? "#FFF3BC" : "#FFFAD9"), 1.15));
	p.drawEllipse(QPointF(119.5, 73), 6.6, 6.6);

	p.save();
	p.setClipPath(print, Qt::IntersectClip);
	QPainterPath mountain(QPointF(82, 88));
	mountain.lineTo(94.5, 74);
	mountain.quadTo(97.5, 70.7, 100.6, 74);
	mountain.lineTo(118, 92.5);
	mountain.lineTo(118, 100);
	mountain.lineTo(82, 100);
	p.fillPath(mountain, QColor(c.dark ? "#569E91" : "#65A99E"));
	QPainterPath snow(QPointF(90.5, 78.5));
	snow.lineTo(94.5, 74);
	snow.quadTo(97.5, 70.7, 100.6, 74);
	snow.lineTo(105.6, 79.4);
	snow.lineTo(100.2, 78.1);
	snow.lineTo(97.4, 80.2);
	snow.lineTo(94, 77.7);
	p.fillPath(snow, QColor(c.dark ? "#D2F7EE" : "#F2FFFB"));
	QPainterPath meadow(QPointF(82, 88.3));
	meadow.cubicTo(90.5, 82.3, 95.7, 83.5, 102, 87);
	meadow.lineTo(124, 100);
	meadow.lineTo(82, 100);
	p.fillPath(meadow, QColor(c.dark ? "#A2D37E" : "#A2D777"));
	QLinearGradient hills(101, 83, 106, 99);
	hills.setColorAt(0, QColor(c.dark ? "#55BC9E" : "#52C3A0"));
	hills.setColorAt(1, QColor(c.dark ? "#17604F" : "#167662"));
	QPainterPath hill(QPointF(89, 100));
	hill.cubicTo(105, 93.4, 110.8, 85.6, 121, 83.4);
	hill.quadTo(128, 81.8, 134, 85);
	hill.lineTo(134, 100);
	p.fillPath(hill, hills);
	QPainterPath crest(QPointF(101.5, 95.3));
	crest.quadTo(117.5, 83, 126, 84.7);
	stroke(p, translucent(c.highlight, .72), 1.3);
	p.drawPath(crest);
	p.restore();
	stroke(p, translucent(edge, .55), .95);
	p.drawPath(print);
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

struct GroundShadow {
	int duration;
	qreal startScale;
	qreal opacity;
	qreal falloff;
	QRectF base;
	QRectF detail;
};

void drawShadow(QPainter &p, const Colors &c, int ms, const GroundShadow &shape)
{
	const qreal t = progress(ms, 0, shape.duration);
	QRadialGradient shade(.5, .5, .5);
	shade.setCoordinateMode(QGradient::ObjectBoundingMode);
	shade.setColorAt(0, translucent(c.shadow, shape.opacity));
	shade.setColorAt(.55, translucent(c.shadow, shape.falloff));
	shade.setColorAt(1, translucent(c.shadow, 0));
	p.save();
	p.setOpacity(t);
	p.translate(80, 0);
	p.scale(shape.startScale + (1-shape.startScale)*t, 1);
	p.translate(-80, 0);
	p.setPen(Qt::NoPen);
	p.setBrush(shade);
	p.drawEllipse(shape.base);
	p.drawEllipse(shape.detail);
	p.restore();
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

void closeClip(QPainter &p, int ms, const Colors &colors)
{
	const qreal t = progress(ms, 80, 215);
	if (t <= 0) return;
	const qreal enter = qMin(t/.76, 1.0);
	const qreal peak = t < .76 ? enter : (1-t)/.24;
	p.save();
	p.setOpacity(enter);
	p.translate(0, 10 - 7*(1-enter) + peak);
	p.scale(1, 1 - .26*(1-enter) + .08*peak);
	p.translate(68, 61-10);
	p.rotate(-6);
	p.translate(-68, -61);
	clipboardClip(p, colors);
	p.restore();
}

void drawIllustration(QPainter &p, int ms, const Colors &colors, HistoryEmptyState::State state)
{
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
	if (state == HistoryEmptyState::EmptyHistory) {
		drawShadow(p, colors, ms, {280, .55, .38, .14, {13, 99, 134, 19}, {84, 105.5, 58, 11}});
		layer(clipboardBack, 0, 295, {68, 61}, -6, {{0, 12}, 6, .94}, {{0, -1}, -.8});
		layer(clipboardPaper, 35, 270, {68, 61}, -6, {{2, 20}, 4, .96}, {{0, -2}, -.5});
		closeClip(p, ms, colors);
		layer(clipboardPhoto, 145, 355, {108, 84}, 10, {{23, 9}, 14, .82}, {{-1.5, -1}, -1.8, 1.02});
		return;
	}
	if (state == HistoryEmptyState::EmptyFavorites) {
		drawShadow(p, colors, ms, {275, .57, .46, .17, {12, 97, 132, 18}, {81, 104, 60, 10}});
		layer(folderBack, 0, 300, {74, 65}, -3, {{0, 12}, -5, .94}, {{0, -1}, .6});
		layer(folderSheets, 38, 290, {76, 62}, 0, {{0, 23}, 9, .9}, {{0, -2}, -1.1});
		openFolder(p, ms, colors);
		return;
	}
	drawShadow(p, colors, ms, {285, .6, .32, .14, {12, 97, 132, 18}, {87, 104, 60, 10}});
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
	m_revealPending = state != Hidden;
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
	if (isVisible()) reveal();
	else show();
}

void HistoryEmptyState::reveal(void)
{
	m_revealPending = false;
	if (style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0)
		m_reveal.start();
}

void HistoryEmptyState::showEvent(QShowEvent *event)
{
	QLabel::showEvent(event);
	/* Loading can finish before the panel opens. Reveal each state only once. */
	if (m_revealPending) reveal();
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
	if (m_state == Hidden || scale*artHeight < 36)
		return QLabel::paintEvent(event);

	const int ms = m_reveal.state() == QAbstractAnimation::Running ? m_reveal.currentTime() : revealMs;
	const qreal top = (height()-line-gap-scale*artHeight)/2;
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.save();
	painter.setRenderHint(QPainter::Antialiasing);
	painter.translate((width()-scale*artWidth)/2, top);
	painter.scale(scale, scale);
	drawIllustration(painter, ms, Colors{dark}, m_state);
	painter.restore();

	const qreal caption = progress(ms, 160, 305);
	painter.setOpacity(caption);
	painter.setPen(QColor(dark ? "#B4BCB9" : "#303735"));
	painter.drawText(QRectF(0, top + scale*artHeight + gap + 4*(1-caption), width(), line),
		Qt::AlignCenter, fontMetrics().elidedText(text(), Qt::ElideRight, width()));
}
