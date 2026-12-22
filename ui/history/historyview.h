#ifndef PASTES_HISTORYVIEW_H
#define PASTES_HISTORYVIEW_H

#include "ui/history/mainframe.h"
#include "application/historyservice.h"
#include "platform/diagnosticlog.h"
#include <QHash>
#include <QPointer>
#include <QSet>

class SearchBar;
class HistoryEmptyState;
class HistoryTabs;
class PanelMenuButton;
class QMenu;
class PasteItem;
class QListWidget;
class QListWidgetItem;
class QLabel;
class QPushButton;
class QShortcut;
class CardSwipeOverlay;
class CardReflowOverlay;
class ElasticScrollController;
class CardInteractionController;

/* History presentation: card binding, filtering, selection and animations.
 * Commands go to HistoryService; the window handles copy/paste and dialogs. */
class HistoryView final : public MainFrame
{
	Q_OBJECT
public:
	HistoryView(HistoryService &history, QWidget *window);
	~HistoryView(void) override;
	void cancelInteractions(bool swipe = true, bool reflow = true, bool scroll = true);
	void clearSearch(void);
	void selectClipboardTab(void);
	void focusCurrent(void);
	void focusOnShow(void);
	void focusEntry(const QByteArray &md5);
	void setPrimaryShortcut(const QString &shortcut);
	void setRecordingEnabled(bool enabled);
	void setKeyboardHintsVisible(bool visible);
	QMenu *panelMenu(void) const;

signals:
	void hideRequested(void);
	void copyRequested(HistoryEntry entry, bool plainText, bool paste);
	void previewRequested(HistoryEntry entry);
	void renameFavoriteRequested(HistoryEntry entry);
	void countChanged(void);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	void setupUi(void);
	void traceFocus(const char *event) const;
	void applyFilter(bool resetSelection = false, bool revealSelection = true);
	void sortCards(void);
	void moveFavorite(PasteItem *card, bool left);
	void updateEntry(EntryId id);
	bool matchesFilter(QListWidgetItem *item, const QString &query) const;
	PasteItem *bindCard(QListWidgetItem *item);
	void refreshCards(void);
	void setupShortcuts(void);
	void addEntry(HistoryEntry entry, int row, HistoryChange change);
	void removeEntry(EntryId id, HistoryChange change);
	void removeCurrent(void);
	void undo(void);
	void updateUndoState(void);
	void updateSummary(void);
	void updateShortcutHint(void);
	void moveSelection(bool previous, bool wrap);
	void selectBoundary(bool first);
	void pasteNumberedItem(int number, bool plainText);
	void previewCurrent(void);
	PasteItem *currentCard(void) const;
	QSize cardSize(void) const;

	HistoryService &m_history;
	QWidget *m_window;
	SearchBar *m_search = nullptr;
	QListWidget *m_list = nullptr;
	QListWidgetItem *m_searchSelection = nullptr;
	EntryId m_syncSelection = 0;
	EntryId m_syncSearchSelection = 0;
	int m_syncScrollPosition = 0;
	bool m_syncCardFocus = false;
	const char *m_selectionCause = nullptr;
	mutable Platform::DiagnosticLog m_focusLog{Platform::DiagnosticLog::focusPath()};
	QHash<EntryId, QListWidgetItem *> m_items;
	QList<QListWidgetItem *> m_filtered;
	QHash<EntryId, QPointer<PasteItem>> m_cards;
	bool m_refreshing = false;
	QHash<EntryId, EventVersion> m_replacedCopies;
	QSet<EntryId> m_unseenCopies;
	QHash<EntryId, quint64> m_dismissals;
	QLabel *m_count = nullptr;
	QLabel *m_hint = nullptr;
	QLabel *m_recordingStatus = nullptr;
	HistoryEmptyState *m_empty = nullptr;
	QLabel *m_undoHint = nullptr;
	PanelMenuButton *m_menuButton = nullptr;
	HistoryTabs *m_tabs = nullptr;
	QPushButton *m_undoButton = nullptr;
	QShortcut *m_undoShortcut = nullptr;
	CardSwipeOverlay *m_swipe = nullptr;
	CardReflowOverlay *m_reflow = nullptr;
	ElasticScrollController *m_scroll = nullptr;
	CardInteractionController *m_interaction = nullptr;
	QString m_shortcutText;
	bool m_recordingEnabled = true;
	bool m_favoritesOnly = false;
	bool m_firstShow = true;
};

#endif
