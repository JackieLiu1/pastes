#ifndef PASTES_SYNCACTIONBUTTON_H
#define PASTES_SYNCACTIONBUTTON_H

#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>

class SyncActionButton final : public QPushButton
{
	Q_OBJECT
public:
	enum class Action { Save, Test, Sync };
	enum class State { Idle, Running, Done };

	SyncActionButton(Action action, const QString &text, QWidget *parent);
	QSize sizeHint(void) const override;
	State state(void) const { return m_state; }
	void setState(State state);
	void finish(bool success);

protected:
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	void animateIcon(void);
	Action m_action;
	State m_state = State::Idle;
	QVariantAnimation m_hover, m_icon;
	QTimer m_reset;
};

#endif
