#ifndef PASTES_HISTORYTABS_H
#define PASTES_HISTORYTABS_H

#include <QWidget>

class QButtonGroup;
class QVariantAnimation;

class HistoryTabs final : public QWidget
{
	Q_OBJECT
public:
	explicit HistoryTabs(QWidget *parent);
	void selectClipboard(void);

signals:
	void favoritesOnlyChanged(bool favoritesOnly);

protected:
	void paintEvent(QPaintEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QButtonGroup *m_buttons;
	QVariantAnimation *m_slide;
};

#endif
