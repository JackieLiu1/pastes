#ifndef PASTES_CARDMENU_H
#define PASTES_CARDMENU_H

#include <QMenu>

class CardMenu final : public QMenu
{
public:
	enum Icon { Copy, PlainText, Preview, Favorite, Unfavorite, Rename, Left, Right, Delete };

	explicit CardMenu(QWidget *parent);
	QAction *addItem(Icon icon, const QString &text, const QKeySequence &shortcut = {});
	QAction *choose(const QPoint &position);

protected:
	void keyPressEvent(QKeyEvent *event) override;

private:
	QAction *m_chosen = nullptr;
};

#endif
