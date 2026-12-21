#ifndef PASTES_PANELMENUBUTTON_H
#define PASTES_PANELMENUBUTTON_H

#include <QPushButton>
#include <QVariantAnimation>

class QMenu;

class PanelMenuButton final : public QPushButton
{
public:
	explicit PanelMenuButton(QWidget *parent);
	QMenu *panelMenu(void) const { return m_menu; }

protected:
	bool eventFilter(QObject *object, QEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	QMenu *m_menu;
	QVariantAnimation m_hover;
	QVariantAnimation m_motion;
};

#endif
