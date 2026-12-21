#ifndef PASTES_FAVORITEICON_H
#define PASTES_FAVORITEICON_H

#include <QPainter>
#include <QPainterPath>

/* The card and history tab share a 16 DIP star. */
inline void drawFavoriteStar(QPainter &painter, const QColor &color, bool filled)
{
	QPainterPath star;
	star.moveTo(8, 1);
	star.lineTo(10.1, 5.3);
	star.lineTo(14.9, 6);
	star.lineTo(11.4, 9.4);
	star.lineTo(12.2, 14.2);
	star.lineTo(8, 11.9);
	star.lineTo(3.8, 14.2);
	star.lineTo(4.6, 9.4);
	star.lineTo(1.1, 6);
	star.lineTo(5.9, 5.3);
	star.closeSubpath();
	painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	QColor fill = color;
	fill.setAlpha(filled ? 48 : 0);
	painter.setBrush(fill);
	painter.drawPath(star);
}

#endif
