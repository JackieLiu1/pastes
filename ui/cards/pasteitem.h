#ifndef PASTEITEM_H
#define PASTEITEM_H

#include "ui/cards/pasteitemcontext.h"
#include "ui/cards/pasteitembarnner.h"
#include "core/clipboarddata.h"
#include "core/itemdata.h"

#include <QListWidgetItem>
#include <QWidget>
#include <QResizeEvent>
#include <QLabel>
#include <QByteArray>
#include <QGraphicsDropShadowEffect>
#include <QMimeData>
#include <QDebug>

/* Keep the display choice independent of the lifetime of a card widget.
 * In particular, a filtered-out row must remain searchable and copyable. */
struct CardContent
{
	enum Kind { Invalid, Text, RichText, Files, Bitmap, Empty };
	HistoryEntry entry;
	Kind kind = Invalid;
	QSize imageSize;
	bool trim = true;

	static CardContent describe(const HistoryEntry &entry, bool loaded);
	QString searchText(void) const;
};

class PasteItem : public QWidget
{
	Q_OBJECT
public:
	explicit PasteItem(QWidget *parent = nullptr, QListWidgetItem *item = nullptr);
	bool setEntry(const HistoryEntry &entry, bool loaded = false);
	void bind(const CardContent &content);
	const HistoryEntry &entry(void) const { return m_content.entry; }
	void setIcon(QPixmap);
	void setTime(QDateTime &);
	void updateFavorite(void);
	void setFavoriteVisible(bool visible);
	void setFavoriteMoves(bool left, bool right);
	void copyData(bool plainText = false, bool paste = true);
	void setSearchQuery(const QString &query) { m_context->setSearchQuery(query); }
	void setQuickPasteNumber(int number);
	void setSelected(bool selected);
	void setPressed(bool pressed);
	QPixmap beginSwipe(void);
	void endSwipe(void);

	QString text(void) const { return m_content.searchText(); }

	QListWidgetItem *widgetItem(void)
	{
		return m_listwidget_item;
	}

protected:
	bool event(QEvent *event);
	void resizeEvent(QResizeEvent *event);
	void mouseDoubleClickEvent(QMouseEvent *event);
	void keyPressEvent(QKeyEvent *event);
	void contextMenuEvent(QContextMenuEvent *event);

private:
	void setPlainText(QString);
	void setRichText(QString richText, QString plainText);
	bool setUrls(QList<QUrl> &);
	void setCardKind(const char *kind);
	bool setPathPreview(const QString &text);
	QWidget				*m_frame;
	QGraphicsDropShadowEffect	*m_frame_effect;

	/* barnner and context */
	Barnner				*m_barnner;
	StackedWidget			*m_context;
	QLabel				*m_quick_paste_number;
	int m_number = 0;

	/* scroll list widget item */
	QListWidgetItem			*m_listwidget_item;

	CardContent m_content;
	bool m_moveLeft = false;
	bool m_moveRight = false;

Q_SIGNALS:
	void hideWindow(void);
	void copyRequested(HistoryEntry entry, bool plainText, bool paste);
	void moveFocusPrevNext(bool prev, bool wrap);
	void previewRequested(void);
	void deleteRequested(void);
	void favoriteRequested(void);
	void renameFavoriteRequested(void);
	void moveFavoriteRequested(bool left);
};

#endif // PASTEITEM_H
