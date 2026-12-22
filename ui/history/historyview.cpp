#include "ui/history/historyview.h"
#include "ui/history/controlmotion.h"
#include "ui/history/historyemptystate.h"
#include "ui/history/historytabs.h"
#include "ui/history/panelmenubutton.h"
#include "ui/cards/pasteitem.h"
#include "ui/history/searchbar.h"
#include "ui/history/cardswipe.h"
#include "ui/history/cardreflow.h"
#include "ui/history/cardinteraction.h"
#include "ui/history/elasticscroll.h"
#include "platform/windowintegration.h"
#include <QApplication>
#include <QFocusEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QLoggingCategory>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QSettings>
#include <QShortcut>
#include <QStyle>
#include <QVBoxLayout>

Q_LOGGING_CATEGORY(historyFocusLog, "pastes.focus", QtInfoMsg)

namespace {
QString focusDescription(QWidget *widget, QListWidget *list)
{
	if (!widget) return QStringLiteral("none");
	int row = -1;
	for (QWidget *parent = widget; parent; parent = parent->parentWidget()) {
		if (auto *card = qobject_cast<PasteItem *>(parent)) {
			/* A removed card can lose focus after its list item is destroyed. */
			for (int i = 0; i < list->count(); ++i)
				if (list->itemWidget(list->item(i)) == card) { row = i; break; }
			break;
		}
	}
	return QStringLiteral("%1/%2/row=%3").arg(widget->metaObject()->className(),
		widget->objectName()).arg(row);
}

class HistoryListItem final : public QListWidgetItem
{
public:
	CardContent content;
	int number = 0;
	int category = 0;
	qint64 position = 0;
	QByteArray identity;
	bool operator<(const QListWidgetItem &other) const override
	{
		const auto &item = static_cast<const HistoryListItem &>(other);
		if (category != item.category) return category < item.category;
		return position != item.position ? position < item.position : identity < item.identity;
	}
};

HistoryListItem *rowData(QListWidgetItem *item)
{
	return static_cast<HistoryListItem *>(item);
}

class HistoryList final : public QListWidget
{
public:
	using QListWidget::QListWidget;

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		/* Selection belongs to view commands. Restoring an old persistent
		 * card's focus must not select it again and rewind pointer browsing. */
		if (event->type() == QEvent::FocusIn && qobject_cast<PasteItem *>(object))
			return false;
		return QListWidget::eventFilter(object, event);
	}

	bool edit(const QModelIndex &, EditTrigger, QEvent *) override
	{
		/* Cards handle their own interaction. Qt's default editor path
		 * focuses persistent item widgets even with NoEditTriggers,
		 * interrupting IME composition when search changes selection. */
		return false;
	}
};

class UndoButton final : public QPushButton
{
public:
	explicit UndoButton(QWidget *parent) : QPushButton(parent), m_hover(this)
	{
		setObjectName("UndoButton");
		setText(QObject::tr("Undo"));
		setToolTip(QObject::tr("Undo deletion (Ctrl+Z)"));
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_Hover);
		/* Align the painted button with labels, without native layout insets. */
		setAttribute(Qt::WA_LayoutUsesWidgetRect);
		setFixedHeight(24);
		m_hover.setDuration(170);
		QEasingCurve ease(QEasingCurve::BezierSpline);
		ease.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
		m_hover.setEasingCurve(ease);
		m_hover.setStartValue(0.0);
		m_hover.setEndValue(1.0);
		connect(&m_hover, &QVariantAnimation::valueChanged, this, [this] { update(); });
	}

protected:
	void enterEvent(QEnterEvent *event) override
	{
		ControlMotion::animate(this, m_hover, true);
		QPushButton::enterEvent(event);
	}

	void leaveEvent(QEvent *event) override
	{
		ControlMotion::animate(this, m_hover, false);
		QPushButton::leaveEvent(event);
	}

	void hideEvent(QHideEvent *event) override
	{
		m_hover.stop();
		m_hover.setCurrentTime(0);
		QPushButton::hideEvent(event);
	}

	void paintEvent(QPaintEvent *event) override
	{
		const qreal opacity = isDown() ? 1 : m_hover.currentValue().toReal();
		if (opacity > 0) {
			const bool dark = qApp->property("pastesDark").toBool();
			const QColor hover(dark ? "#191C1B" : "#E6EAE4");
			const QColor pressed(dark ? "#3D3D3D" : "#D7E1D3");
			QPainter painter(this);
			painter.setRenderHint(QPainter::Antialiasing);
			painter.setOpacity(opacity);
			painter.setPen(Qt::NoPen);
			painter.setBrush(isDown() ? pressed : hover);
			painter.drawRoundedRect(rect(), 8, 8);
		}
		QPushButton::paintEvent(event);
	}

private:
	QVariantAnimation m_hover;
};
}

HistoryView::HistoryView(HistoryService &history, QWidget *window)
	: MainFrame(window), m_history(history), m_window(window)
{
	setFocusPolicy(Qt::TabFocus);
	setAttribute(Qt::WA_InputMethodEnabled);
	setupUi();
	m_interaction = new CardInteractionController(window, m_list, m_swipe, m_reflow, m_scroll);
	connect(m_interaction, &CardInteractionController::deleteRequested, this, [this](PasteItem *card) {
		m_list->setCurrentItem(card->widgetItem());
		removeCurrent();
	});
	connect(this, &MainFrame::moveFocusPrevNext, this, &HistoryView::moveSelection);
	connect(this, &MainFrame::hideWindow, this, &HistoryView::hideRequested);
	connect(this, &MainFrame::selectItem, this, [this](void) {
		if (PasteItem *card = currentCard()) { m_searchSelection = nullptr; card->copyData(); }
	});
	connect(this, &MainFrame::selectPlainTextItem, this, [this](void) {
		if (PasteItem *card = currentCard()) card->copyData(true);
	});
	connect(&m_history, &HistoryService::entryAdded, this, &HistoryView::addEntry);
	connect(&m_history, &HistoryService::entryRemoved, this, &HistoryView::removeEntry);
	connect(&m_history, &HistoryService::entryReplacing, this, [this](EntryId previous, EntryId replacement) {
		QScopedValueRollback<const char *> cause(m_selectionCause, "sync.replace");
		auto *item = rowData(m_items.value(previous));
		if (!item) return;
		m_replacedCopies[replacement] = qMax(m_replacedCopies.value(replacement), item->content.entry->events.copy);
		if (m_unseenCopies.remove(previous)) m_unseenCopies.insert(replacement);
		if (m_list->currentItem() == item) {
			PasteItem *card = m_cards.value(previous);
			m_syncScrollPosition = m_list->horizontalScrollBar()->value();
			m_syncSelection = replacement;
			QWidget *focused = QApplication::focusWidget();
			m_syncCardFocus = card && (focused == card || (focused && card->isAncestorOf(focused)));
			traceFocus("sync.replaceSelected");
		}
		if (m_searchSelection == item) m_syncSearchSelection = replacement;
	});
	connect(&m_history, &HistoryService::entryChanged, this, &HistoryView::updateEntry);
	connect(&m_history, &HistoryService::favoriteChanged, this, [this](HistoryEntry entry) {
		updateEntry(entry->id);
	});
	connect(&m_history, &HistoryService::loaded, this, [this](void) {
		traceFocus("history.loaded");
		/* The header can leave a tiny, nonempty viewport before first layout.
		 * Let focusOnShow reveal the selection at the actual panel width. */
		applyFilter(true, isVisible());
		emit countChanged();
	});
	connect(&m_history, &HistoryService::undoChanged, this, [this](bool available) {
		updateUndoState();
		if (!available) m_dismissals.clear();
	});
	setupShortcuts();
	QObject::connect(qApp, &QApplication::focusChanged, this, [this](QWidget *old, QWidget *now) {
		if (!((old && old->window() == m_window) || (now && now->window() == m_window))) return;
		qCDebug(historyFocusLog) << "focusChanged" << focusDescription(old, m_list)
			<< "->" << focusDescription(now, m_list);
		traceFocus("focusChanged.state");
	});
	qApp->installEventFilter(this);
}

HistoryView::~HistoryView(void)
{
	/* Child widgets lose focus in QWidget's destructor, after our metadata
	 * logger and other members have been destroyed. Stop callbacks first. */
	qApp->removeEventFilter(this);
	QObject::disconnect(qApp, nullptr, this, nullptr);
	QObject::disconnect(m_list, nullptr, this, nullptr);
	QObject::disconnect(m_list->horizontalScrollBar(), nullptr, this, nullptr);
}

void HistoryView::traceFocus(const char *event) const
{
	const QByteArray reason(event);
	/* Keep normal logs limited to selection, focus and replacement events.
	 * Detailed filter/add traces remain available through QT_LOGGING_RULES. */
	if (!historyFocusLog().isDebugEnabled() && reason != "currentItemChanged" &&
		reason != "history.loaded" && reason != "focusChanged.state" &&
		!reason.startsWith("sync.") && !reason.startsWith("navigation.")) return;
	const PasteItem *card = currentCard();
	const QJsonObject metadata{
		{"event", QString::fromLatin1(event)},
		{"cause", QString::fromLatin1(m_selectionCause ? m_selectionCause : "none")},
		{"currentRow", m_list->currentRow()},
		{"currentId", QString::number(card && card->entry() ? card->entry()->id : EntryId(0))},
		{"replacementId", QString::number(m_syncSelection)},
		{"currentContent", card && card->entry() ? QString::fromLatin1(card->entry()->md5.toHex()) : QString()},
		{"scrollX", m_list->horizontalScrollBar()->value()},
		{"scrollMaximum", m_list->horizontalScrollBar()->maximum()},
		{"viewportX", m_list->viewport()->x()}, {"viewportY", m_list->viewport()->y()},
		{"elasticPosition", m_scroll->position()}, {"overshoot", m_scroll->overshoot()},
		{"currentCardX", card ? card->x() : 0},
		{"currentSelected", card && m_list->currentItem()->isSelected()},
		{"focus", focusDescription(QApplication::focusWidget(), m_list)},
		{"visible", m_window->isVisible()}, {"active", QApplication::activeWindow() == m_window}
	};
	m_focusLog.append(metadata);
	qCInfo(historyFocusLog).noquote() << QJsonDocument(metadata).toJson(QJsonDocument::Compact);
}

void HistoryView::setupShortcuts(void)
{
	QShortcut *shortcut_search = new QShortcut(this);
	shortcut_search->setKey(QKeySequence("Ctrl+f"));
	QObject::connect(shortcut_search, &QShortcut::activated, [this](void) {
		LineEdit *lineedit = this->m_search->findChild<LineEdit *>("", Qt::FindDirectChildrenOnly);
		lineedit->setFocus();
	});
	for (int number = 1; number <= 9; ++number) {
		QShortcut *quickPaste = new QShortcut(QKeySequence(QString("Ctrl+%1").arg(number)), this);
		QObject::connect(quickPaste, &QShortcut::activated, this, [this, number](void) {
			this->pasteNumberedItem(number, false);
		});
		QShortcut *plainPaste = new QShortcut(QKeySequence(QString("Ctrl+Shift+%1").arg(number)), this);
		QObject::connect(plainPaste, &QShortcut::activated, this, [this, number](void) {
			this->pasteNumberedItem(number, true);
		});
	}
	QShortcut *plainSelected = new QShortcut(QKeySequence("Shift+Return"), this);
	QObject::connect(plainSelected, &QShortcut::activated, this, [this](void) {
		PasteItem *item = this->currentCard();
		if (item)
			item->copyData(true);
	});
}

void HistoryView::moveSelection(bool prev, bool wrap)
{
	this->cancelInteractions();
	const int count = this->m_list->count();
	if (count == 0)
		return;

	int row = this->m_list->currentRow();
	if (row < 0)
		row = prev ? count : -1;
	const bool fromSearch = this->m_search->findChild<LineEdit *>("", Qt::FindDirectChildrenOnly)->hasFocus();

	/* Bounded by the item count: if every item is hidden (search filtered
	 * everything out) this gives up instead of looping forever. */
	for (int i = 0; i < count; i++) {
		if (prev)
			--row;
		/* Tab advances the visible selection even while search has focus.
		 * Arrows from search still enter the currently highlighted result. */
		else if (wrap || i > 0 || !fromSearch || row < 0)
			++row;
		if (row < 0 || row >= count) {
			/* Arrow navigation stops at the edge; Tab may wrap around. */
			if (!wrap)
				return;
			row = prev ? count - 1 : 0;
		}

		QListWidgetItem *item = this->m_list->item(row);
		if (item->isHidden()) continue;
		m_list->setCurrentItem(item);
		m_list->scrollToItem(item);
		bindCard(item)->setFocus();
		break;
	}
}

void HistoryView::selectBoundary(bool first)
{
	cancelInteractions();
	/* Complete any deferred item layout before using the scroll range. */
	m_list->doItemsLayout();
	for (int row = first ? 0 : m_list->count()-1;
		row >= 0 && row < m_list->count(); row += first ? 1 : -1) {
		QListWidgetItem *item = m_list->item(row);
		if (item->isHidden()) continue;
		m_list->setCurrentItem(item);
		m_list->scrollToItem(item);
		bindCard(item)->setFocus();
		QScrollBar *bar = m_list->horizontalScrollBar();
		bar->setValue(first ? bar->minimum() : bar->maximum());
		traceFocus(first ? "navigation.home" : "navigation.end");
		return;
	}
}

PasteItem *HistoryView::currentCard(void) const
{
	QListWidgetItem *item = this->m_list->currentItem();
	if (!item || item->isHidden())
		return nullptr;

	return m_cards.value(rowData(item)->content.entry->id);
}

void HistoryView::updateSummary(void)
{
	m_filtered.clear();
	for (int i = 0; i < m_list->count(); ++i) {
		auto *item = rowData(m_list->item(i));
		if (!item->isHidden()) m_filtered.append(item);
		item->number = item->isHidden() ? 0 : m_filtered.size();
	}
	const int number = m_filtered.size();
	refreshCards();
	if (this->m_count) {
		const int count = this->m_list->count();
		this->m_count->setText(m_favoritesOnly ? QObject::tr("%1 favorites").arg(number) :
			(number == count ? QObject::tr("%1 items").arg(count) :
			 QObject::tr("%1 of %2 items").arg(number).arg(count)));
	}
	m_empty->setGeometry(m_list->viewport()->rect());
	if (number) m_empty->setState(HistoryEmptyState::Hidden);
	else if (!m_favoritesOnly && !m_list->count()) m_empty->setState(HistoryEmptyState::EmptyHistory);
	else if (m_favoritesOnly && m_search->findChild<LineEdit *>()->text().isEmpty())
		m_empty->setState(HistoryEmptyState::EmptyFavorites);
	else m_empty->setState(HistoryEmptyState::NoMatches);
}

void HistoryView::pasteNumberedItem(int number, bool plainText)
{
	if (number < 1 || number > m_filtered.size()) return;
	auto *item = m_filtered.at(number-1);
	m_list->setCurrentItem(item);
	bindCard(item)->copyData(plainText);
}

void HistoryView::updateEntry(EntryId id)
{
	auto *item = rowData(m_items.value(id));
	if (!item) return;
	if (PasteItem *card = m_cards.value(id)) {
		card->setIcon(QPixmap::fromImage(item->content.entry->icon));
		card->updateFavorite();
	}
	if (m_favoritesOnly || item->isHidden() == matchesFilter(item, m_search->findChild<LineEdit *>()->text())) {
		cancelInteractions();
		applyFilter();
	}
}

bool HistoryView::matchesFilter(QListWidgetItem *item, const QString &query) const
{
	const auto &content = rowData(item)->content;
	const auto &entry = content.entry;
	return (!m_favoritesOnly || entry->favorite) &&
		(query.isEmpty() || content.searchText().contains(query, Qt::CaseInsensitive) ||
		 (entry->favorite && entry->favoriteDetails.name.contains(query, Qt::CaseInsensitive)));
}

void HistoryView::sortCards(void)
{
	QHash<EntryId, int> rows;
	const auto &entries = m_history.entries();
	for (int i = 0; i < entries.size(); ++i) rows.insert(entries[i]->id, i);
	for (int i = 0; i < m_list->count(); ++i) {
		auto *item = static_cast<HistoryListItem *>(m_list->item(i));
		const auto &entry = item->content.entry;
		item->category = m_favoritesOnly && !entry->favorite ? 1 : 0;
		item->position = m_favoritesOnly && entry->favorite ? entry->favoriteDetails.position : rows.value(entry->id);
		item->identity = entry->md5;
	}
	for (int i = 1; i < m_list->count(); ++i) {
		if (*m_list->item(i) < *m_list->item(i-1)) {
			m_list->sortItems(Qt::AscendingOrder);
			break;
		}
	}
}

void HistoryView::moveFavorite(PasteItem *card, bool left)
{
	if (!m_favoritesOnly) return;
	const int step = left ? -1 : 1;
	for (int row = m_list->row(card->widgetItem())+step; row >= 0 && row < m_list->count(); row += step) {
		if (m_list->item(row)->isHidden()) continue;
		const auto neighbor = rowData(m_list->item(row))->content.entry;
		m_list->setCurrentItem(card->widgetItem());
		m_history.moveFavorite(card->entry()->id, neighbor->id);
		focusCurrent();
		break;
	}
}

void HistoryView::applyFilter(bool resetSelection, bool revealSelection)
{
	QScopedValueRollback<const char *> cause(m_selectionCause,
		m_selectionCause ? m_selectionCause : (resetSelection ? "filter.reset" : "filter"));
	traceFocus(resetSelection ? "applyFilter.reset.begin" : "applyFilter.begin");
	const QString query = m_search->findChild<LineEdit *>()->text();
	QWidget *focused = QApplication::focusWidget();
	const bool cardFocused = focused && m_list->isAncestorOf(focused);
	{
		QScopedValueRollback<bool> guard(m_refreshing, true);
		sortCards();
		QListWidgetItem *first = nullptr;
		for (int row = 0; row < m_list->count(); ++row) {
			auto *item = m_list->item(row);
			item->setHidden(!matchesFilter(item, query));
			if (!first && !item->isHidden()) first = item;
		}
		if (resetSelection || !m_list->currentItem() || m_list->currentItem()->isHidden())
			m_list->setCurrentItem(first);
		if (revealSelection && m_list->currentItem()) m_list->scrollToItem(m_list->currentItem());
	}
	updateSummary();
	if (cardFocused) {
		if (revealSelection) focusCurrent();
		else if (PasteItem *card = currentCard()) card->setFocus();
	}
	traceFocus("applyFilter.end");
}

void HistoryView::setupUi(void)
{
	this->m_search = new SearchBar(this,
					  qBound(260, m_window->width()/3, 360), 38);
	QObject::connect(this->m_search, &SearchBar::hideWindow, [this](void) {
		emit hideRequested();
	});
	QObject::connect(this->m_search, &SearchBar::textChanged, this, [this](const QString &text) {
		cancelInteractions();
		if (!m_searchSelection && !text.isEmpty()) m_searchSelection = m_list->currentItem();
		applyFilter(true);
		if (text.isEmpty()) {
			if (m_searchSelection && !m_searchSelection->isHidden()) {
				m_list->setCurrentItem(m_searchSelection);
				m_list->scrollToItem(m_searchSelection);
			}
			m_searchSelection = nullptr;
		}
	});
	QObject::connect(this->m_search, &SearchBar::selectItem, [this](void) {
		PasteItem *widget = this->currentCard();
		if (!widget)
			return;
		this->m_searchSelection = nullptr;
		widget->copyData();
	});
	QObject::connect(this->m_search, &SearchBar::selectPlainTextItem, this, [this](void) {
		PasteItem *widget = this->currentCard();
		if (widget)
			widget->copyData(true);
	});
	QObject::connect(this->m_search, &SearchBar::moveFocusPrevNext,
			 this, &HistoryView::moveSelection);

	m_menuButton = new PanelMenuButton(this);

	this->m_list = new HistoryList(this);
	this->m_list->setSelectionMode(QAbstractItemView::SingleSelection);
	this->m_list->setHorizontalScrollMode(QListWidget::ScrollPerPixel);
	this->m_list->setFlow(QListView::LeftToRight);
	this->m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	this->m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	this->m_list->setViewMode(QListView::ListMode);
	this->m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
	this->m_list->setFrameShape(QListWidget::NoFrame);
	this->m_list->setSpacing(8);
	this->m_list->setWrapping(false);
	this->m_list->setFocusPolicy(Qt::NoFocus);
	this->m_scroll = new ElasticScrollController(this->m_list);
	this->m_list->viewport()->installEventFilter(this);
	QObject::connect(m_list->horizontalScrollBar(), &QScrollBar::valueChanged, this, &HistoryView::refreshCards);
	QObject::connect(this->m_list, &QListWidget::currentItemChanged, this,
		[this](QListWidgetItem *current, QListWidgetItem *previous) {
		traceFocus("currentItemChanged");
		if (previous) {
			auto *widget = qobject_cast<PasteItem *>(this->m_list->itemWidget(previous));
			if (widget)
				widget->setSelected(false);
		}
		if (current) bindCard(current)->setSelected(true);
		this->m_list->update();
	});

	m_empty = new HistoryEmptyState(m_list->viewport());

	QLabel *brandIcon = new QLabel(this);
	brandIcon->setPixmap(QIcon(":/resources/pastes.svg").pixmap(QSize(30, 30), this->devicePixelRatioF()));
	brandIcon->setFixedSize(30, 30);
	QLabel *brandTitle = new QLabel(QObject::tr("Pastes"), this);
	brandTitle->setObjectName("BrandTitle");
	QWidget *headerDivider = new QWidget(this);
	headerDivider->setObjectName("HeaderDivider");
	headerDivider->setFixedSize(1, 18);
	m_tabs = new HistoryTabs(this);
	connect(m_tabs, &HistoryTabs::favoritesOnlyChanged, this, [this](bool favoritesOnly) {
		cancelInteractions();
		m_favoritesOnly = favoritesOnly;
		m_searchSelection = nullptr;
		applyFilter(true);
		focusCurrent();
	});
	QHBoxLayout *hlayout = new QHBoxLayout();
	hlayout->setSpacing(10);
	hlayout->addWidget(brandIcon);
	hlayout->addWidget(brandTitle);
	hlayout->addSpacing(6);
	hlayout->addWidget(headerDivider, 0, Qt::AlignVCenter);
	hlayout->addWidget(m_tabs);
	this->m_recordingStatus = new QLabel(QObject::tr("Recording paused"), this);
	this->m_recordingStatus->setObjectName("RecordingStatus");
	this->m_recordingStatus->setVisible(!this->m_recordingEnabled);
	hlayout->addWidget(this->m_recordingStatus);
	hlayout->addStretch();
	auto *tools = new QHBoxLayout();
	tools->setSpacing(hlayout->spacing() - SearchBar::halo);
	tools->addWidget(this->m_search);
	tools->addWidget(this->m_menuButton);
	hlayout->addLayout(tools);

	/* Keep animation outside the panel's shadow effect: moving a snapshot
	 * must not invalidate and blur the entire history panel every frame. */
	this->m_swipe = new CardSwipeOverlay(m_window);
	this->m_reflow = new CardReflowOverlay(m_window);
	this->m_count = new QLabel(this);
	this->m_count->setObjectName("HistoryCount");
	this->m_hint = new QLabel(this);
	this->m_hint->setObjectName("KeyboardHint");
	this->m_hint->setVisible(QSettings().value("showKeyboardHints", true).toBool());
	this->m_undoHint = new QLabel(QObject::tr("Removed from history"), this);
	this->m_undoHint->setObjectName("UndoHint");
	this->m_undoButton = new UndoButton(this);
	QObject::connect(this->m_undoButton, &QPushButton::clicked, this, &HistoryView::undo);
	this->m_undoShortcut = new QShortcut(QKeySequence("Ctrl+Z"), this);
	QObject::connect(this->m_undoShortcut, &QShortcut::activated, this, [this](void) {
		LineEdit *search = this->m_search->findChild<LineEdit *>();
		if (search->hasFocus() && search->isUndoAvailable()) search->undo();
		else this->undo();
	});
	this->updateUndoState();
	QHBoxLayout *footer = new QHBoxLayout();
	footer->setContentsMargins(8, 0, 8, 0);
	footer->setSpacing(12);
	footer->addWidget(this->m_count);
	footer->addWidget(this->m_undoHint);
	footer->addWidget(this->m_undoButton);
	footer->addStretch();
	footer->addWidget(this->m_hint);
	QWidget *footerWidget = new QWidget(this);
	footerWidget->setFixedHeight(24);
	footerWidget->setLayout(footer);

	QVBoxLayout *vlayout = new QVBoxLayout();
	/* Let the search halo occupy the existing gap without shifting the cards. */
	const auto &panel = Platform::panelAppearance();
	vlayout->setContentsMargins(panel.margins - QMargins(0, SearchBar::halo, 0, 0));
	vlayout->setSpacing(0);
	vlayout->addLayout(hlayout);
	vlayout->addSpacing(panel.spacing - SearchBar::halo);
	vlayout->addWidget(this->m_list, 1);
	vlayout->addSpacing(panel.spacing);
	vlayout->addWidget(footerWidget);

	this->setLayout(vlayout);
	/* need this for resize this->m_list size */
	this->show();

}
void HistoryView::cancelInteractions(bool swipe, bool reflow, bool scroll)
{
	if (!m_interaction) return;
	m_interaction->reset(swipe, reflow, scroll);
	m_interaction->clearClick();
}

bool HistoryView::eventFilter(QObject *object, QEvent *event)
{
	if (historyFocusLog().isDebugEnabled()) {
		auto *widget = qobject_cast<QWidget *>(object);
		if (widget && widget->window() == m_window &&
			(event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)) {
			qCDebug(historyFocusLog) << event->type() << "reason"
				<< static_cast<QFocusEvent *>(event)->reason() << focusDescription(widget, m_list);
			traceFocus("focusEvent.state");
		}
	}
	if (m_interaction && m_window->isVisible() && m_interaction->handleEvent(object, event)) {
		/* Browsing owns the panel focus until a click selects a card on
		 * release. Do not retain an offscreen card as the activation target. */
		if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel)
			setFocus(Qt::MouseFocusReason);
		return true;
	}
	if (object == m_list->viewport() && event->type() == QEvent::Resize && m_empty)
		m_empty->setGeometry(QRect(QPoint(), static_cast<QResizeEvent *>(event)->size()));
	if (object == m_list->viewport() && (event->type() == QEvent::Show || event->type() == QEvent::Resize))
		refreshCards();
	/* Some input methods filter native keys before ShortcutOverride. Accept
	 * composition while browsing, then hand the first edit to search. */
	if ((event->type() == QEvent::InputMethod || event->type() == QEvent::InputMethodQuery) &&
	    object == QApplication::focusWidget() && m_window->isVisible()) {
		auto *target = QApplication::focusWidget();
		if (target != this && !(qobject_cast<PasteItem *>(target) && isAncestorOf(target)))
			return MainFrame::eventFilter(object, event);
		auto *search = m_search->findChild<LineEdit *>();
		if (event->type() == QEvent::InputMethodQuery) {
			/* Candidate windows need the search caret even for engines
			 * which only deliver a final commit to the application. */
			auto *query = static_cast<QInputMethodQueryEvent *>(event);
			QCoreApplication::sendEvent(search, query);
			const QPoint offset = search->mapTo(this, QPoint()) - target->mapTo(this, QPoint());
			for (auto field : {Qt::ImCursorRectangle, Qt::ImAnchorRectangle, Qt::ImInputItemClipRectangle}) {
				if (query->value(field).isValid())
					query->setValue(field, query->value(field).toRectF().translated(offset));
			}
			return true;
		}
		auto *input = static_cast<QInputMethodEvent *>(event);
		if (!input->preeditString().isEmpty() || !input->commitString().isEmpty()) {
			search->setFocus();
			QCoreApplication::sendEvent(search, input);
			return true;
		}
	}
	if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
	    m_window->isVisible() && QApplication::activeWindow() == m_window) {
		LineEdit *search = m_search->findChild<LineEdit *>("", Qt::FindDirectChildrenOnly);
		auto *receiver = qobject_cast<QWidget *>(object);
		if (receiver && receiver->window() == m_window && object != search) {
			QKeyEvent *key = static_cast<QKeyEvent *>(event);
			if (!search->hasFocus() && (key->key() == Qt::Key_Home || key->key() == Qt::Key_End) &&
				!(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier)) &&
				(receiver == m_window || receiver == this || receiver == m_list ||
				 receiver == m_list->viewport() || qobject_cast<PasteItem *>(receiver))) {
				/* Pointer browsing leaves focus on the panel. Handle boundary
				 * navigation there and cancel overshoot even if the bar is at 0. */
				event->accept();
				if (event->type() == QEvent::KeyPress) selectBoundary(key->key() == Qt::Key_Home);
				return true;
			}
			if (key->key() == Qt::Key_Space) {
				/* Modified Space can switch input methods. An ignored key
				 * can also bubble up here from the search editor. */
				if (key->modifiers() != Qt::NoModifier || search->hasFocus() ||
				    (receiver != m_window && receiver != this && receiver != m_list &&
				     receiver != m_list->viewport() && !qobject_cast<PasteItem *>(receiver)))
					return MainFrame::eventFilter(object, event);
				event->accept();
				if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) previewCurrent();
				return true;
			}
			const bool typing = !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) &&
				!key->text().isEmpty() && key->text().at(0).isPrint();
			if (typing || (key->key() == Qt::Key_Backspace && !search->text().isEmpty())) {
				/* Cocoa queries the input-method target after ShortcutOverride.
				 * Focus search now so the first pinyin key can start composition
				 * instead of becoming literal text via the KeyPress fallback. */
				search->setFocus();
				if (event->type() == QEvent::KeyPress)
					QCoreApplication::sendEvent(search, event);
				event->accept();
				return true;
			}
		}
	}
	return MainFrame::eventFilter(object, event);
}

void HistoryView::resizeEvent(QResizeEvent *event)
{
	MainFrame::resizeEvent(event);
	if (!m_list) return;
	cancelInteractions();
	for (int row = 0; row < m_list->count(); ++row) m_list->item(row)->setSizeHint(cardSize());
	if (m_empty) m_empty->setGeometry(m_list->viewport()->rect());
}

QSize HistoryView::cardSize(void) const { return Platform::cardSize(m_window->size()); }
QMenu *HistoryView::panelMenu(void) const { return m_menuButton->panelMenu(); }

void HistoryView::clearSearch(void)
{
	m_search->findChild<LineEdit *>()->clearSearch();
}

void HistoryView::selectClipboardTab(void) { m_tabs->selectClipboard(); }

void HistoryView::focusCurrent(void)
{
	traceFocus("focusCurrent.begin");
	if (PasteItem *card = currentCard()) {
		card->setFocus();
		m_list->scrollToItem(card->widgetItem());
	} else setFocus();
	traceFocus("focusCurrent.end");
}

void HistoryView::focusOnShow(void)
{
	const auto &entries = m_history.entries();
	const bool selectLatest = m_firstShow ||
		(!entries.isEmpty() && m_unseenCopies.contains(entries.first()->id));
	m_firstShow = false;
	m_unseenCopies.clear();
	LineEdit *search = m_search->findChild<LineEdit *>();
	if (selectLatest && !m_favoritesOnly && search->text().isEmpty()) {
		applyFilter(true, false);
		m_list->doItemsLayout();
		m_list->horizontalScrollBar()->setValue(m_list->horizontalScrollBar()->minimum());
	}
	if (!search->text().isEmpty()) search->setFocus();
	else focusCurrent();
}

void HistoryView::focusEntry(const QByteArray &md5)
{
	for (int row = 0; row < m_list->count(); ++row) {
		if (rowData(m_list->item(row))->content.entry->md5 == md5) {
			m_list->setCurrentRow(row);
			if (currentCard()) currentCard()->setFocus();
			return;
		}
	}
}

void HistoryView::previewCurrent(void)
{
	cancelInteractions();
	if (PasteItem *card = currentCard()) emit previewRequested(card->entry());
}

void HistoryView::setRecordingEnabled(bool enabled)
{
	m_recordingEnabled = enabled;
	m_recordingStatus->setVisible(!enabled);
}

void HistoryView::setKeyboardHintsVisible(bool visible) { m_hint->setVisible(visible); }
void HistoryView::setPrimaryShortcut(const QString &shortcut)
{
	m_shortcutText = shortcut;
	updateShortcutHint();
}

void HistoryView::updateShortcutHint(void)
{
	m_hint->setText(QObject::tr("%1 Open   ·   ← → Browse   ·   Drag ↑ Delete   ·   Enter Paste   ·   Space Preview").arg(m_shortcutText));
}

PasteItem *HistoryView::bindCard(QListWidgetItem *item)
{
	const auto &content = rowData(item)->content;
	const EntryId id = content.entry->id;
	if (auto *existing = m_cards.value(id).data()) return existing;
	QScopedValueRollback<bool> guard(m_refreshing, true);
	auto *card = new PasteItem(nullptr, item);
	card->setAttribute(Qt::WA_InputMethodEnabled);
	m_cards.insert(id, card);
	card->bind(content);
	card->setSelected(item->isSelected());
	connect(card, &PasteItem::copyRequested, this, &HistoryView::copyRequested);
	connect(card, &PasteItem::hideWindow, this, &HistoryView::hideRequested);
	connect(card, &PasteItem::moveFocusPrevNext, this, &HistoryView::moveSelection);
	connect(card, &PasteItem::previewRequested, this, [this, card](void) {
		m_list->setCurrentItem(card->widgetItem()); previewCurrent();
	});
	connect(card, &PasteItem::favoriteRequested, this, [this, card](void) {
		m_history.setFavorite(card->entry()->id, !card->entry()->favorite);
	});
	connect(card, &PasteItem::renameFavoriteRequested, this, [this, card](void) {
		cancelInteractions();
		m_list->setCurrentItem(card->widgetItem());
		emit renameFavoriteRequested(card->entry());
	});
	connect(card, &PasteItem::moveFavoriteRequested, this, [this, card](bool left) {
		moveFavorite(card, left);
	});
	connect(card, &PasteItem::deleteRequested, this, [this, card](void) {
		m_list->setCurrentItem(card->widgetItem()); removeCurrent();
	});
	m_list->setItemWidget(item, card);
	return card;
}

void HistoryView::refreshCards(void)
{
	if (m_refreshing || !m_interaction) return;
	QScopedValueRollback<bool> guard(m_refreshing, true);
	/* Items stay in the list for selection and layout. Only the visible
	 * range and its immediate neighbors need full widget trees. */
	const int count = m_filtered.size();
	const auto bounds = m_list->viewport()->rect();
	const auto rect = [this, bounds](int index) {
		return QStyle::visualRect(m_list->layoutDirection(), bounds,
			m_list->visualItemRect(m_filtered.at(index)));
	};
	int first = 0, last = count;
	while (first < last) {
		const int mid = first + (last-first)/2;
		if (rect(mid).right() < 0) first = mid+1;
		else last = mid;
	}
	while (last < count) {
		const auto area = rect(last);
		if (area.isEmpty() || area.left() >= bounds.width()) break;
		++last;
	}
	QSet<QListWidgetItem *> keep;
	for (int i = qMax(0, first-3); i < qMin(count, last+3); ++i) keep.insert(m_filtered[i]);
	/* Keep the quick-paste targets and the keyboard selection available
	 * even during pointer browsing or when the panel is hidden. */
	for (int i = 0; i < qMin(9, count); ++i) keep.insert(m_filtered[i]);
	if (auto *current = rowData(m_list->currentItem()))
		if (m_items.value(current->content.entry->id) == current) keep.insert(current);
	for (auto it = m_cards.begin(); it != m_cards.end(); ) {
		PasteItem *card = it.value();
		if (card && (keep.contains(card->widgetItem()) || card->hasFocus() ||
			m_interaction->isPressed(card) || m_swipe->sourceCard() == card)) {
			++it;
			continue;
		}
		it = m_cards.erase(it);
		if (card) {
			m_list->removeItemWidget(card->widgetItem());
			card->hide();
		}
	}
	const QString query = m_search->findChild<LineEdit *>()->text();
	for (auto *item : keep) {
		auto *card = bindCard(item);
		const int number = rowData(item)->number;
		card->setSearchQuery(query);
		card->setQuickPasteNumber(number);
		card->setFavoriteVisible(m_favoritesOnly && card->entry()->favorite);
		card->setFavoriteMoves(m_favoritesOnly && number > 1,
			m_favoritesOnly && number > 0 && number < count);
	}
}

void HistoryView::addEntry(HistoryEntry entry, int row, HistoryChange change)
{
	QScopedValueRollback<const char *> cause(m_selectionCause,
		change == HistoryChange::Synced ? "sync.add" : "history.add");
	const EventVersion replacedCopy = m_replacedCopies.take(entry->id);
	const bool restoreSelection = entry->id == m_syncSelection;
	const bool restoreFocus = restoreSelection && m_syncCardFocus;
	if (restoreSelection) { m_syncSelection = 0; m_syncCardFocus = false; }
	if (change != HistoryChange::Loaded && historyFocusLog().isDebugEnabled()) {
		qCDebug(historyFocusLog) << "addEntry" << "change" << int(change) << "row" << row;
		traceFocus("addEntry.begin");
	}
	if (change == HistoryChange::Captured || change == HistoryChange::Synced) cancelInteractions();
	if (change == HistoryChange::Restored) m_reflow->prepare(m_list, nullptr);
	auto *item = new HistoryListItem;
	item->content = CardContent::describe(entry, change == HistoryChange::Loaded);
	if (item->content.kind == CardContent::Invalid) {
		delete item;
		m_history.discard(entry->id);
		return;
	}
	item->setSizeHint(cardSize());
	m_items.insert(entry->id, item);
	{
		QScopedValueRollback<bool> guard(m_refreshing, true);
		m_list->insertItem(row, item);
		item->setHidden(!matchesFilter(item, m_search->findChild<LineEdit *>()->text()));
		/* Defer following a new leading copy until the next ordinary opening.
		 * Replacing a payload or its metadata without a new copy is not an arrival. */
		if (row == 0 && !m_window->isVisible() &&
			(change == HistoryChange::Captured ||
				(change == HistoryChange::Synced && entry->events.copy > replacedCopy)))
			m_unseenCopies.insert(entry->id);
		if ((change == HistoryChange::Captured || restoreSelection) && !item->isHidden())
			m_list->setCurrentItem(item);
		if (entry->id == m_syncSearchSelection) {
			m_syncSearchSelection = 0;
			m_searchSelection = item;
		}
	}
	/* The loaded signal finalizes the batch once. Rebuilding navigation and
	 * numbering for every persisted entry makes startup quadratic. */
	if (change != HistoryChange::Loaded) {
		applyFilter(false, change != HistoryChange::Synced);
		if (restoreFocus && !item->isHidden()) bindCard(item)->setFocus();
		if (restoreSelection) {
			/* setCurrentItem also reveals its row through Qt's currentChanged
			 * path. Finish layout, then retain the user's browsing position. */
			m_list->doItemsLayout();
			m_list->horizontalScrollBar()->setValue(m_syncScrollPosition);
			traceFocus("sync.selectionRestored");
		}
		emit countChanged();
	}
}

void HistoryView::removeEntry(EntryId id, HistoryChange change)
{
	QScopedValueRollback<const char *> cause(m_selectionCause,
		change == HistoryChange::Synced ? "sync.remove" : "history.remove");
	m_unseenCopies.remove(id);
	if (change == HistoryChange::Synced && currentCard() && currentCard()->entry()->id == id)
		traceFocus("sync.removeSelected");
	QListWidgetItem *item = m_items.take(id);
	if (!item) return;
	PasteItem *card = m_cards.take(id);
	m_filtered.removeOne(item);
	const int row = m_list->row(item);
	if (m_searchSelection == item) m_searchSelection = nullptr;
	const bool animate = change == HistoryChange::Deleted;
	{
		QScopedValueRollback<bool> guard(m_refreshing, true);
		if (!animate || (card && (m_interaction->isPressed(card) || m_swipe->sourceCard() == card))) cancelInteractions();
		if (animate) m_reflow->prepare(m_list, card);
		if (card) {
			m_list->removeItemWidget(item);
			card->hide();
		}
		delete item;
		if (animate) {
			int next = -1;
			for (int i = row; i < m_list->count(); ++i)
				if (!m_list->item(i)->isHidden()) { next = i; break; }
			for (int i = qMin(row-1, m_list->count()-1); next < 0 && i >= 0; --i)
				if (!m_list->item(i)->isHidden()) { next = i; break; }
			m_list->setCurrentRow(next);
			if (next >= 0) bindCard(m_list->item(next))->setFocus();
			else setFocus();
		}
	}
	updateSummary();
	emit countChanged();
	if (animate) { layout()->activate(); m_reflow->animate(); }
}

void HistoryView::removeCurrent(void)
{
	m_scroll->cancel();
	PasteItem *card = currentCard();
	if (!card) return;
	const EntryId id = card->entry()->id;
	m_dismissals.insert(id, m_swipe->dismissalId(card));
	m_history.remove(id);
}

void HistoryView::updateUndoState(void)
{
	const bool available = m_history.canUndo();
	m_undoHint->setVisible(available);
	m_undoButton->setVisible(available);
	m_undoShortcut->setEnabled(available);
}

void HistoryView::undo(void)
{
	if (!m_history.canUndo()) return;
	cancelInteractions(false, false);
	if (m_swipe->sourceCard()) m_swipe->cancel();
	const quint64 dismissal = m_dismissals.take(m_history.nextUndoId());
	const auto result = m_history.undo();
	auto *restoredItem = result.entry ? m_items.value(result.entry->id) : nullptr;
	PasteItem *restored = restoredItem ? bindCard(restoredItem) : nullptr;
	if (restored && !restored->widgetItem()->isHidden()) {
		m_list->setCurrentItem(restored->widgetItem());
		m_list->scrollToItem(restored->widgetItem());
		restored->setFocus();
	}
	layout()->activate();
	if (restored && result.inserted) {
		m_list->doItemsLayout();
		m_reflow->animate();
		if (!restored->widgetItem()->isHidden() && m_window->isVisible()) m_swipe->restore(restored, dismissal);
		else m_swipe->cancel();
	} else {
		m_reflow->cancel();
		m_swipe->cancel();
	}
}
