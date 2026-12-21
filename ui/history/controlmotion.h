#ifndef PASTES_CONTROLMOTION_H
#define PASTES_CONTROLMOTION_H

#include <QStyle>
#include <QVariantAnimation>
#include <QWidget>

namespace ControlMotion {

inline void animate(QWidget *widget, QVariantAnimation &motion, bool on)
{
	motion.setDirection(on ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
	const int target = on ? motion.duration() : 0;
	if (!widget->isVisible() || widget->style()->styleHint(QStyle::SH_Widget_Animation_Duration) <= 0) {
		motion.stop();
		motion.setCurrentTime(target);
	} else if (motion.state() == QAbstractAnimation::Stopped && motion.currentTime() != target) {
		motion.start();
	}
}

inline QColor blend(const QColor &from, const QColor &to, qreal amount)
{
	return QColor::fromRgbF(from.redF() + (to.redF()-from.redF())*amount,
		from.greenF() + (to.greenF()-from.greenF())*amount,
		from.blueF() + (to.blueF()-from.blueF())*amount);
}

}

#endif
