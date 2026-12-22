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
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	void reveal(void);

	State m_state = Hidden;
	bool m_revealPending = false;
	QVariantAnimation m_reveal;
};

#endif
