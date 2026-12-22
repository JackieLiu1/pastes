#ifndef PASTES_HISTORYEMPTYSTATE_H
#define PASTES_HISTORYEMPTYSTATE_H

#include <QLabel>
#include <QVariantAnimation>

class HistoryEmptyState final : public QLabel
{
public:
	enum State { Hidden, EmptyHistory, EmptyFavorites, NoMatches };

	explicit HistoryEmptyState(QWidget *parent);
	void setState(State state);

protected:
	void hideEvent(QHideEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	State m_state = Hidden;
	QVariantAnimation m_reveal;
};

#endif
