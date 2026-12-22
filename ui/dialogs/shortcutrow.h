#ifndef PASTES_SHORTCUTROW_H
#define PASTES_SHORTCUTROW_H

#include <QVariantAnimation>
#include <QWidget>

class QHBoxLayout;

class ShortcutRow final : public QWidget
{
	Q_OBJECT
public:
	ShortcutRow(const QString &label, const QString &shortcut, QWidget *parent = nullptr);
	QSize sizeHint(void) const override;
	void setShortcut(const QString &shortcut);
	void addDoubleClick(void);

protected:
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QHBoxLayout *m_keys;
	QVariantAnimation m_hover;
};

#endif
