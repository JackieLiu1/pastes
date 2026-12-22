#ifndef PASTES_SYNCICON_H
#define PASTES_SYNCICON_H

#include <QPainter>
#include <QPainterPath>

/* The settings tab and Sync now use the same arrows in a 20-unit square. */
inline void drawSyncArrows(QPainter &painter)
{
	const QRectF circle(2.6, 2.6, 14.8, 14.8);
	QPainterPath arrow;
	arrow.arcMoveTo(circle, 170);
	arrow.arcTo(circle, 170, -129);
	arrow.lineTo(17.3, 7);
	arrow.moveTo(17.3, 2.8);
	arrow.lineTo(17.3, 7);
	arrow.lineTo(13.1, 7);
	painter.drawPath(arrow);
	painter.save();
	painter.translate(20, 20);
	painter.rotate(180);
	painter.drawPath(arrow);
	painter.restore();
}

#endif
