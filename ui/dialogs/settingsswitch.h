#ifndef PASTES_SETTINGSSWITCH_H
#define PASTES_SETTINGSSWITCH_H

#include <QAbstractButton>
#include <QVariantAnimation>

class SettingsSwitch final : public QAbstractButton
{
	Q_OBJECT
public:
	SettingsSwitch(const QString &label, bool checked, QWidget *parent);
	void restoreChecked(bool checked);

protected:
	bool event(QEvent *event) override;
	bool hitButton(const QPoint &point) const override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	struct Thumb {
		qreal position;
		qreal stretch;
		qreal tick;
	};
	Thumb resting(void) const;
	Thumb thumb(void) const;
	void animate(Thumb target, int duration);
	void track(qreal x);
	void reset(void);

	QVariantAnimation m_motion;
	Thumb m_from{}, m_target{};
	qreal m_pressX = 0;
	bool m_dragging = false;
};

#endif
