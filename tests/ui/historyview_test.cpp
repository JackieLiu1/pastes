#include "tests/application/memoryrepository.h"
#include "ui/history/historyview.h"
#include "ui/history/historytabs.h"
#include "ui/cards/pasteitem.h"
#include "ui/history/searchbar.h"
#include "ui/history/cardinteraction.h"
#include "ui/history/cardswipe.h"
#include "ui/history/elasticscroll.h"
#include "ui/preview/previewdialog.h"
#include "ui/common/sourceiconview.h"
#include "ui/common/filepreview.h"
#include <QApplication>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPromise>
#include <QShortcut>
#include <QScrollBar>
#include <QStyle>
#include <QTemporaryDir>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QWheelEvent>

void viewCommands(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.setAttribute(Qt::WA_DontShowOnScreen);
	window.resize(1200, 360);
	auto *view = new HistoryView(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(view);
	history.load();
	repository.finishLoad({textEntry("first"), textEntry("second"), textEntry("third")});
	auto *list = view->findChild<QListWidget *>();
	require(list && list->count() == 3, "History cards did not bind to the service");
	auto card = [&](int row) { return qobject_cast<PasteItem *>(list->itemWidget(list->item(row))); };
	HistoryEntry copied;
	bool plain = false;
	QObject::connect(view, &HistoryView::copyRequested, view,
		[&](HistoryEntry entry, bool plainText, bool) { copied = entry; plain = plainText; });
	QKeyEvent copy(QEvent::KeyPress, Qt::Key_Return, Qt::ShiftModifier);
	QCoreApplication::sendEvent(card(0), &copy);
	require(copied && copied->mimeData->text() == "first" && plain, "Card copy command lost its typed payload");
	QKeyEvent remove(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
	QCoreApplication::sendEvent(card(0), &remove);
	require(list->count() == 2 && history.entries().size() == 2, "Delete command did not update model and view");
	require(copied->mimeData->text() == "first", "Removed card invalidated an independent consumer");
	QShortcut *undo = nullptr;
	for (QShortcut *shortcut : view->findChildren<QShortcut *>())
		if (shortcut->key() == QKeySequence("Ctrl+Z")) undo = shortcut;
	require(undo && undo->isEnabled(), "Undo action unavailable after deletion");
	QMetaObject::invokeMethod(undo, "activated", Qt::DirectConnection);
	require(list->count() == 3 && card(0)->entry()->mimeData->text() == "first", "Undo did not restore the first card");
	auto *search = view->findChild<LineEdit *>();
	search->setText("second");
	require(list->item(0)->isHidden() && !list->item(1)->isHidden() && list->item(2)->isHidden(), "Search filtering changed");
	history.discard(history.entries().first()->id);
	search->clear();
	require(list->count() == 2 && !list->item(0)->isHidden(), "Search retained a removed selection");

	/* Invalid persisted content is removed without dangling item pointers. */
	MemoryRepository otherRepository;
	HistoryService otherHistory(otherRepository);
	QWidget otherWindow;
	otherWindow.setAttribute(Qt::WA_DontShowOnScreen);
	HistoryView otherView(otherHistory, &otherWindow);
	otherHistory.load();
	otherRepository.finishLoad({textEntry("")});
	require(otherHistory.entries().isEmpty() && otherView.findChild<QListWidget *>()->count() == 0,
		"Undisplayable persisted entry was retained");
}


void virtualHistoryCards(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.setAttribute(Qt::WA_DontShowOnScreen);
	window.resize(1200, 420);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	QList<HistoryEntry> entries;
	for (int i = 0; i < 512; ++i) entries.append(textEntry(QString("record %1").arg(i)));
	history.load();
	repository.finishLoad(entries);
	window.show();
	auto *list = view.findChild<QListWidget *>();
	list->doItemsLayout();
	auto card = [&](int row) { return qobject_cast<PasteItem *>(list->itemWidget(list->item(row))); };
	require(list->count() == entries.size() && card(0) && !card(400), "History created offscreen cards");
	const auto selected = list->currentItem();
	for (int row : {75, 328, 45, 211, 511, 0}) {
		list->scrollToItem(list->item(row), QAbstractItemView::PositionAtCenter);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		require(list->currentItem() == selected && card(0), "Pointer browsing changed keyboard selection");
		require(list->findChildren<PasteItem *>().size() < 30, "Old cards accumulated while browsing");
		require(card(row) && card(row)->entry() == entries.at(row), "Scrolling bound the wrong entry");
		for (int i = 0; i < list->count(); ++i) {
			const auto rect = list->visualItemRect(list->item(i));
			if (!rect.intersects(list->viewport()->rect())) continue;
			require(card(i) && card(i)->geometry() == rect && card(i)->entry() == entries.at(i),
				"Visible card and click target diverged");
		}
	}
	require(!card(400), "An offscreen card remained mounted");
	history.setFavorite(entries[400]->id, true);
	history.setFavoriteName(entries[400]->id, "far match");
	auto *search = view.findChild<LineEdit *>();
	search->setText("far match");
	require(card(400) && list->currentRow() == 400, "Search missed an unmounted favorite");
	HistoryEntry copied;
	QObject::connect(&view, &HistoryView::copyRequested, &view,
		[&](HistoryEntry entry, bool, bool) { copied = entry; });
	card(400)->copyData();
	require(copied == entries[400], "Filtered card copied the wrong entry");
	search->clear();
	history.discard(entries[310]->id);
	list->scrollToItem(list->item(399));
	require(card(399) && card(399)->entry() == copied, "Removing an unmounted row broke selection");
}

void undoButtonHover(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.setAttribute(Qt::WA_DontShowOnScreen);
	window.resize(900, 440);
	QFile theme(":/resources/theme-light.qss");
	require(theme.open(QFile::ReadOnly), "Missing light theme");
	window.setStyleSheet(QString::fromUtf8(theme.readAll()));
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	auto entry = textEntry("restore me");
	history.load();
	repository.finishLoad({entry});
	window.show();
	auto *button = view.findChild<QPushButton *>("UndoButton");
	require(button && button->isHidden() && history.remove(entry->id), "Could not reveal Undo");
	layout.activate();
	require(button->isVisible() && button->height() == 24 && button->icon().isNull() &&
		button->text() == "Undo" && button->focusPolicy() == Qt::NoFocus,
		"Undo lost its compact text-only layout");
	auto *hover = button->findChild<QVariantAnimation *>();
	require(hover && hover->duration() == 170, "Undo hover transition missing");
	const QRect geometry = button->geometry();
	const auto idle = button->grab().toImage();
	const auto center = button->rect().center();
	QEnterEvent enter(center, button->mapTo(&window, center), button->mapToGlobal(center));
	QCoreApplication::sendEvent(button, &enter);
	if (button->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
		require(hover->state() == QAbstractAnimation::Running, "Undo hover did not start");
		hover->setCurrentTime(75);
		const auto midway = button->grab().toImage();
		QEvent leave(QEvent::Leave);
		QCoreApplication::sendEvent(button, &leave);
		require(hover->direction() == QAbstractAnimation::Backward && hover->currentTime() == 75 &&
			button->grab().toImage() == midway, "Leaving Undo jumped during the fade");
		QCoreApplication::sendEvent(button, &enter);
		hover->setCurrentTime(hover->duration());
		require(idle != midway && button->grab().toImage() != midway, "Undo did not fade in");
	}
	require(button->geometry() == geometry && button->grab().toImage() != idle,
		"Undo hover moved the button or lacked feedback");
	button->click();
	require(button->isHidden() && hover->currentTime() == 0 && !history.canUndo() &&
		history.entries().size() == 1, "Undo retained hover or failed to restore the entry");
}

void historyTabSelection(void)
{
	MemoryRepository repository; HistoryService history(repository);
	QWidget window; window.resize(1000, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window); layout.addWidget(&view);
	auto saved = textEntry("match saved");
	history.load(); repository.finishLoad({textEntry("match ordinary"), saved});
	history.setFavorite(saved->id, true);
	auto *tabs = view.findChild<HistoryTabs *>();
	auto *all = view.findChild<QPushButton *>("HistoryTab");
	auto *favorites = view.findChild<QPushButton *>("FavoritesTab");
	auto *list = view.findChild<QListWidget *>();
	auto *search = view.findChild<LineEdit *>();
	require(tabs && all && favorites, "Missing history tab controls");
	window.show(); window.activateWindow();
	waitUntil([&] { return QApplication::activeWindow() == &window; });
	require(all->isChecked() && all->size() == favorites->size() &&
		all->geometry().united(favorites->geometry()) == tabs->rect(),
		"History segments did not cover the track evenly");
	search->setFocus(); search->setText("match");
	const QPoint center = favorites->rect().center();
	for (auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
		QMouseEvent mouse(type, center, favorites->mapToGlobal(center), Qt::LeftButton,
			type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
		QCoreApplication::sendEvent(favorites, &mouse);
	}
	require(favorites->isChecked() && !all->isChecked() && list->item(1)->isHidden() &&
		search->text() == "match" && list->itemWidget(list->currentItem())->hasFocus(),
		"Tab click delayed filtering, cleared search or lost card focus");
	auto *slide = tabs->findChild<QVariantAnimation *>();
	require(slide, "Missing tab animation");
	if (tabs->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
		require(slide->state() == QAbstractAnimation::Running, "Visible selection did not slide");
		slide->setCurrentTime(slide->duration()/2);
		const QRectF midpoint = slide->currentValue().toRectF();
		require(midpoint.width() > all->width() && midpoint.contains(tabs->rect().center()),
			"Selection did not stretch across the tab boundary");
		view.selectClipboardTab();
		require(slide->currentValue().toRectF() == midpoint && !list->item(1)->isHidden(),
			"Reversing the slide jumped or delayed clipboard selection");
	}
	view.selectClipboardTab();
	favorites->setFocus();
	require(favorites->hasFocus(), "Could not focus the favorites segment");
	for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
		QKeyEvent space(type, Qt::Key_Space, Qt::NoModifier, " ");
		QCoreApplication::sendEvent(favorites, &space);
	}
	require(favorites->isChecked() && list->item(1)->isHidden() && search->text() == "match",
		"Keyboard activation did not preserve the search and switch categories");
	window.hide();
	view.selectClipboardTab();
	require(slide->state() == QAbstractAnimation::Stopped && all->isChecked(),
		"Hidden clipboard reset left a stale slide");
}

void favoritesFilter(void)
{
	MemoryRepository repository; HistoryService history(repository);
	QWidget window; window.resize(1200, 450);
	HistoryView view(history, &window);
	auto ordinary = textEntry("ordinary"), alpha = textEntry("saved alpha"), beta = textEntry("saved beta");
	history.load(); repository.finishLoad({ordinary, alpha, beta});
	auto *list = view.findChild<QListWidget *>();
	auto *favorites = view.findChild<QPushButton *>("FavoritesTab");
	auto *all = view.findChild<QPushButton *>("HistoryTab");
	auto card = [&](int row) { return qobject_cast<PasteItem *>(list->itemWidget(list->item(row))); };
	auto *star = card(1)->findChild<QPushButton *>("FavoriteButton");
	require(star->isHidden(), "History displayed an ordinary card star");
	card(1)->favoriteRequested(); history.setFavorite(beta->id, true);
	require(alpha->favorite && star->isChecked() && star->isHidden(),
		"Favorite command lost its state or displayed a star in history");
	history.setFavoriteName(alpha->id, "<b>常用命令</b>");
	favorites->click();
	require(!star->isHidden(), "Favorites hid the card star");
	require(card(0)->entry() == alpha && card(1)->entry() == beta && list->item(2)->isHidden() && list->currentRow() == 0,
		"Favorites did not use fixed order and select the first visible card");
	auto *name = card(0)->findChild<QLabel *>("CardType");
	require(name->textFormat() == Qt::PlainText && name->accessibleName() == alpha->favoriteDetails.name &&
		name->toolTip().contains(alpha->favoriteDetails.name.toHtmlEscaped()) &&
		!card(0)->findChild<QLabel *>("FavoriteName"),
		"Favorite title interpreted markup, lost its full name or added another content row");
	HistoryEntry renamed;
	QObject::connect(&view, &HistoryView::renameFavoriteRequested, &view, [&](HistoryEntry entry) { renamed = entry; });
	QKeyEvent rename(QEvent::KeyPress, Qt::Key_F2, Qt::NoModifier);
	QCoreApplication::sendEvent(card(0), &rename);
	require(renamed == alpha, "Favorite rename shortcut lost the typed entry");
	auto *search = view.findChild<LineEdit *>(); search->setText("常用");
	require(!list->item(0)->isHidden() && list->item(1)->isHidden(), "Favorite name was not searchable");
	search->setText("beta");
	require(list->currentRow() == 1 && list->item(0)->isHidden(), "Search bypassed the favorites filter");
	HistoryEntry copied;
	QObject::connect(&view, &HistoryView::copyRequested, &view, [&](HistoryEntry entry, bool, bool) { copied = entry; });
	for (QShortcut *shortcut : view.findChildren<QShortcut *>())
		if (shortcut->key() == QKeySequence("Ctrl+1")) QMetaObject::invokeMethod(shortcut, "activated");
	require(copied == beta, "Quick paste numbering included hidden cards");
	search->clear();
	list->setCurrentRow(0); auto *selected = list->currentItem(); auto *selectedCard = card(0);
	history.moveFavorite(alpha->id, beta->id);
	require(card(1) == selectedCard && list->currentItem() == selected && card(0)->entry() == beta,
		"Sorting destroyed a card widget or selected another item");
	history.record(textEntry("saved alpha"));
	const auto recopy = history.entries().first();
	require(card(1)->entry() == recopy && recopy->favorite && !list->item(1)->isHidden(),
		"Re-copy reset the fixed favorite position");
	history.record(textEntry("new ordinary"));
	require(card(0)->entry() == beta && list->currentItem() == card(1)->widgetItem(),
		"Ordinary capture bypassed favorites or stole selection");
	all->click();
	for (int row = 0; row < list->count(); ++row)
		require(!list->item(row)->isHidden() && card(row)->entry() == history.entries()[row] &&
			card(row)->findChild<QPushButton *>("FavoriteButton")->isHidden(),
			"History tab lost its chronological order or displayed a favorite star");
	favorites->click();
	card(0)->findChild<QPushButton *>("FavoriteButton")->click();
	require(list->currentItem() == card(0)->widgetItem() && card(0)->entry() == recopy,
		"Unstarring retained an invisible selection");
	card(0)->findChild<QPushButton *>("FavoriteButton")->click();
	require(list->currentRow() == -1 && view.findChild<QLabel *>("EmptyState")->text().contains("Right-click"),
		"Empty favorites retained a hidden selection");
}

void emptySearchReveal(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(900, 440);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	repository.finishLoad({textEntry("发布计划")});
	auto *search = view.findChild<LineEdit *>();
	auto *list = view.findChild<QListWidget *>();
	auto *empty = view.findChild<QLabel *>("EmptyState");
	require(empty && empty->isHidden() && empty->testAttribute(Qt::WA_TransparentForMouseEvents),
		"Empty state obscured history or intercepted the pointer");
	auto *reveal = empty->findChild<QVariantAnimation *>();
	require(reveal && reveal->duration() == 500, "Missing search reveal");
	window.show();
	window.activateWindow();
	search->setFocus();
	waitUntil([&] { return search->hasFocus(); });
	search->setText("发布会");
	require(empty->isVisible() && empty->geometry() == list->viewport()->rect() &&
		empty->text() == "No matching items" && !list->currentItem() && search->hasFocus(),
		"Missing search message or search lost focus");
	if (empty->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
		require(reveal->state() == QAbstractAnimation::Running, "Search reveal did not start");
		reveal->setCurrentTime(120);
		const auto sheets = empty->grab().toImage();
		search->setText("发布会议");
		require(reveal->currentTime() == 120, "Another missed query restarted the reveal");
		reveal->setCurrentTime(reveal->duration());
		require(empty->grab().toImage() != sheets, "Empty search illustration stayed static");
	} else {
		require(reveal->state() == QAbstractAnimation::Stopped, "Disabled motion still played");
	}
	search->setText("发布");
	require(empty->isHidden() && list->currentRow() == 0 && search->hasFocus(),
		"Returning results left the empty state over the cards");
	search->setText("发布会");
	search->clear();
	require(empty->isHidden() && reveal->state() == QAbstractAnimation::Stopped,
		"Clearing search left the reveal running");
	search->setText("发布会");
	window.hide();
	require(reveal->state() == QAbstractAnimation::Stopped, "Hidden search kept animating");
}

void emptyClipboardReveal(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(900, 440);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	auto *empty = view.findChild<QLabel *>("EmptyState");
	auto *reveal = empty->findChild<QVariantAnimation *>();
	auto *list = view.findChild<QListWidget *>();
	history.load();
	repository.finishLoad({});
	require(reveal->state() == QAbstractAnimation::Stopped, "Hidden clipboard started its reveal");
	window.show();
	const bool animate = empty->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0;
	require(empty->isVisible() && empty->geometry() == list->viewport()->rect() &&
		empty->text() == "Copy something to get started" &&
		(reveal->state() == QAbstractAnimation::Running) == animate,
		"First opening lost the clipboard prompt or ignored the motion preference");
	const QRect art(0, 0, empty->width(), empty->height()/2);
	if (animate) {
		reveal->setCurrentTime(105);
		const auto opening = empty->grab(art).toImage();
		view.findChild<LineEdit *>()->setText("missing");
		require(reveal->currentTime() == 105, "Filtering empty history restarted the reveal");
		view.clearSearch();
		reveal->setCurrentTime(reveal->duration());
		require(empty->grab(art).toImage() != opening, "Clipboard artwork stayed static");
	}
	const auto board = empty->grab(art).toImage();
	window.hide();
	window.show();
	require(reveal->state() == QAbstractAnimation::Stopped && empty->grab(art).toImage() == board,
		"Reopening unchanged history replayed the reveal");
	view.findChild<QPushButton *>("FavoritesTab")->click();
	if (animate) reveal->setCurrentTime(reveal->duration());
	require(empty->grab(art).toImage() != board, "Empty favorites retained the clipboard");
	view.selectClipboardTab();
	history.record(textEntry("first copy"));
	require(empty->isHidden() && list->currentRow() == 0 &&
		reveal->state() == QAbstractAnimation::Stopped, "First copy left the clipboard over the card");
	require(history.remove(history.entries().first()->id), "Could not remove the last entry");
	require(empty->isVisible() && (reveal->state() == QAbstractAnimation::Running) == animate,
		"Deleting the last entry lost the empty clipboard");
	view.findChild<QPushButton *>("UndoButton")->click();
	require(empty->isHidden() && list->currentRow() == 0 &&
		reveal->state() == QAbstractAnimation::Stopped, "Undo left the clipboard reveal running");
}

void emptyFavoritesReveal(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(900, 440);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	repository.finishLoad({});
	auto *search = view.findChild<LineEdit *>();
	auto *favorites = view.findChild<QPushButton *>("FavoritesTab");
	auto *empty = view.findChild<QLabel *>("EmptyState");
	auto *reveal = empty->findChild<QVariantAnimation *>();
	window.show();
	favorites->click();
	require(empty->isVisible() && empty->text().contains("Right-click"),
		"Empty history hid the favorites prompt");
	search->setText("missing");
	require(empty->text() == "No matching items", "Searching an empty collection kept the folder");
	search->clear();
	const bool animate = empty->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0;
	if (animate) {
		require(reveal->state() == QAbstractAnimation::Running, "Folder reveal did not start");
		reveal->setCurrentTime(120);
	}
	history.record(textEntry("ordinary"));
	require(empty->isVisible() && (!animate || reveal->currentTime() == 120),
		"Ordinary capture interrupted the folder reveal");
	const QRect art(0, 0, empty->width(), empty->height()/2);
	const auto opening = empty->grab(art).toImage();
	if (animate) reveal->setCurrentTime(reveal->duration());
	const auto folder = empty->grab(art).toImage();
	require(!animate || opening != folder, "Folder reveal stayed static");
	search->setText("missing");
	if (animate) reveal->setCurrentTime(reveal->duration());
	require(empty->text() == "No matching items" && empty->grab(art).toImage() != folder,
		"Searching favorites retained the folder");
	search->clear();
	require(empty->text().contains("Right-click"), "Clearing search lost the favorites prompt");
	const auto saved = history.entries().first();
	history.setFavorite(saved->id, true);
	require(empty->isHidden() && reveal->state() == QAbstractAnimation::Stopped,
		"Adding a favorite left the folder over the card");
	history.setFavorite(saved->id, false);
	require(empty->isVisible() && empty->text().contains("Right-click") &&
		(reveal->state() == QAbstractAnimation::Running) == animate,
		"Removing the last favorite ignored the motion preference");
	view.selectClipboardTab();
	require(empty->isHidden() && reveal->state() == QAbstractAnimation::Stopped,
		"Leaving favorites kept the folder reveal running");
}

void searchHighlights(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.setAttribute(Qt::WA_DontShowOnScreen);
	window.resize(900, 440);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	const QString text = "发布\n\n发布\n\n<b>Release</b>";
	/* QLabel clips an unbroken word instead of wrapping it mid-word. */
	const QString word = QString("Release").repeated(12);
	const QString html = "<b>发</b>布<br><i>" + word + "</i>";
	auto rich = textEntry("发布\n" + word);
	rich->mimeData->setHtml(html);
	history.load();
	repository.finishLoad({textEntry(text), rich});
	window.show();
	auto *list = view.findChild<QListWidget *>();
	list->doItemsLayout();
	auto *search = view.findChild<LineEdit *>();
	auto *plain = list->itemWidget(list->item(0))->findChild<QLabel *>("ContextTextFrame");
	auto *styled = list->itemWidget(list->item(1))->findChild<QLabel *>("ContextTextFrame");
	const auto original = plain->grab().toImage();
	const auto formatted = styled->grab().toImage();

	/* Count separate bands of jade, independent of glyphs, fonts and DPI. */
	auto bands = [](QLabel *label) {
		const auto image = label->grab().toImage().convertToFormat(QImage::Format_ARGB32);
		int count = 0;
		bool previous = false;
		for (int y = 0; y < image.height(); ++y) {
			const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
			bool hit = false;
			for (int x = 0; x < image.width(); ++x) {
				const QRgb pixel = pixels[x];
				if (qAlpha(pixel) > 50 && qGreen(pixel) - qRed(pixel) > 20 &&
					qBlue(pixel) > qRed(pixel)) {
					hit = true;
					break;
				}
			}
			if (hit && !previous) ++count;
			previous = hit;
		}
		return count;
	};
	search->setText("发布");
	require(bands(plain) == 2 && bands(styled) == 1,
		"Missing repeated Chinese matches or a match across rich formatting");
	search->setText("rELEASE");
	require(bands(plain) == 1 && bands(styled) == 1,
		"Changing the query left stale matches or rewrapped a long word");
	require(plain->textFormat() == Qt::PlainText && plain->text() == text &&
		styled->textFormat() == Qt::RichText && styled->text() == html &&
		rich->mimeData->html() == html, "Highlighting changed the label or copied HTML");
	search->clear();
	require(plain->grab().toImage() == original && styled->grab().toImage() == formatted,
		"Clearing search did not restore the original card rendering");
}

void longTextCards(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	HistoryView view(history, &window);
	const QString fullText = QString(1500000, 'x') + " searchable tail";
	auto plain = textEntry(fullText);
	auto rich = textEntry(fullText);
	rich->mimeData->setHtml("<p>" + fullText + "</p>");
	auto markup = textEntry("<b>literal clipboard text</b>");
	auto formatted = textEntry("formatted");
	formatted->mimeData->setHtml("<b>formatted</b>");
	auto medium = textEntry(QString(2000, 'm'));
	auto lines = textEntry(QString("short line\n").repeated(50) + "last line");
	auto unicode = textEntry(QString(255, 'u') + QString::fromUtf8("😀") + QString(100, 'v'));
	int countChanges = 0;
	QObject::connect(&view, &HistoryView::countChanged, &view, [&] { ++countChanges; });
	history.load();
	repository.finishLoad({plain, rich, markup, formatted, medium, lines, unicode});
	auto *list = view.findChild<QListWidget *>();
	require(list->count() == 7 && countChanges == 1, "History load did not finalize its card batch once");
	for (int row : {0, 1}) {
		auto *card = qobject_cast<PasteItem *>(list->itemWidget(list->item(row)));
		auto *label = card->findChild<QLabel *>("ContextTextFrame");
		require(label && label->text().size() <= 257 && label->text().endsWith(QChar(0x2026)),
			"Long card text was not reduced to an excerpt");
		require(label->textFormat() == Qt::PlainText && card->text() == fullText,
			"Card excerpt replaced the searchable content");
		require(card->entry()->mimeData->text() == fullText, "Card excerpt truncated clipboard content");
		require(label->findChild<QLabel *>()->text().startsWith(QString::number(fullText.size())),
			"Card footer reported the excerpt length instead of the full length");
	}
	auto *literal = list->itemWidget(list->item(2))->findChild<QLabel *>("ContextTextFrame");
	auto *styled = list->itemWidget(list->item(3))->findChild<QLabel *>("ContextTextFrame");
	require(literal->textFormat() == Qt::PlainText && literal->text() == markup->mimeData->text(),
		"Plain clipboard markup was interpreted as HTML");
	require(styled->textFormat() == Qt::RichText && styled->text() == formatted->mimeData->html(),
		"Ordinary rich-text formatting was lost");
	auto *mediumLabel = list->itemWidget(list->item(4))->findChild<QLabel *>("ContextTextFrame");
	require(mediumLabel->text().size() <= 257 && mediumLabel->text().endsWith(QChar(0x2026)),
		"A medium-size record still filled the card with thousands of characters");
	auto *lineLabel = list->itemWidget(list->item(5))->findChild<QLabel *>("ContextTextFrame");
	require(lineLabel->text().count('\n') < 12 && lineLabel->text().endsWith(QChar(0x2026)),
		"Short lines exceeded the card excerpt's line budget");
	auto *unicodeLabel = list->itemWidget(list->item(6))->findChild<QLabel *>("ContextTextFrame");
	require(QString::fromUtf8(unicodeLabel->text().toUtf8()) == unicodeLabel->text(),
		"Card excerpt split a Unicode surrogate pair");
	view.findChild<LineEdit *>()->setText("searchable tail");
	require(!list->item(0)->isHidden() && !list->item(1)->isHidden() && list->item(2)->isHidden(),
		"Search could not find text beyond the card excerpt");
	HistoryEntry copied;
	QObject::connect(&view, &HistoryView::copyRequested, &view,
		[&](HistoryEntry entry, bool, bool) { copied = entry; });
	QKeyEvent copy(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QCoreApplication::sendEvent(list->itemWidget(list->item(1)), &copy);
	require(copied == rich && copied->mimeData->html() == rich->mimeData->html(),
		"Copy command lost the original rich content");
	PreviewDialog preview(*plain, &window);
	require(preview.findChild<QPlainTextEdit *>("PreviewText")->toPlainText() == fullText,
		"Explicit preview was truncated with the card excerpt");
}

void syncedSelection()
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	HistoryView view(history, &window);
	history.load(); repository.finishLoad({textEntry("selected item", QDateTime::currentDateTime().addSecs(-10))});
	auto *list = view.findChild<QListWidget *>();
	list->setCurrentRow(0);
	auto *selected = list->currentItem();
	auto *search = view.findChild<LineEdit *>();
	search->setText("selected");
	history.mergeSynced(textEntry("remote item"), {});
	require(list->currentItem() == selected, "Remote arrival stole the current selection");
	require(list->item(0)->isHidden(), "Remote arrival bypassed the active filter");
}

void syncedReplacementSelection(void)
{
	for (bool cardFocus : {false, true}) {
		for (bool differentIdentity : {false, true}) {
			MemoryRepository repository;
			HistoryService history(repository);
			QWidget window;
			window.resize(1200, 450);
			HistoryView view(history, &window);
			QVBoxLayout layout(&window);
			layout.addWidget(&view);
			const QDateTime now = QDateTime::currentDateTime();
			auto local = textEntry("selected item", now.addSecs(-10));
			/* Sync normalizes MIME content and can map a different local key. */
			if (differentIdentity) local->md5 = QByteArray(16, 'l');
			history.load();
			repository.finishLoad({local,
				textEntry("second item", now.addSecs(-20)), textEntry("third item", now.addSecs(-30))});
			auto *list = view.findChild<QListWidget *>();
			auto *search = view.findChild<LineEdit *>();
			window.show();
			window.activateWindow();
			waitUntil([&] { return QApplication::activeWindow() == &window; });
			if (cardFocus) view.focusCurrent();
			else search->setFocus();
			waitUntil([&] { return cardFocus ? list->itemWidget(list->currentItem())->hasFocus() : search->hasFocus(); });
			auto replacement = textEntry("selected item", now);
			bool synchronized = false;
			QTimer::singleShot(40, &view, [&] {
				history.mergeSynced(replacement, differentIdentity ? QList<QByteArray>{local->md5} : QList<QByteArray>{});
				synchronized = true;
			});
			waitUntil([&] { return synchronized; });
			auto *selected = qobject_cast<PasteItem *>(list->itemWidget(list->currentItem()));
			require(selected && selected->entry() == replacement && list->currentRow() == 0,
				"Sync replacement selected the neighboring card instead of the same content");
			require(cardFocus ? selected->hasFocus() : search->hasFocus(),
				"Sync replacement lost card focus or interrupted search input");
			/* A later replacement of an unselected card must not steal selection. */
			list->setCurrentRow(2);
			auto *third = list->currentItem();
			history.mergeSynced(textEntry("selected item", now.addSecs(1)), {});
			require(list->currentItem() == third, "Unselected sync replacement stole selection");
			history.mergeSynced(nullptr, {replacement->md5});
			require(list->currentItem() == third, "Remote deletion stole an unrelated selection");
		}
	}
}

void searchNavigation(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	repository.finishLoad({textEntry("hidden before"), textEntry("match first"),
		textEntry("hidden between"), textEntry("match last")});
	auto *list = view.findChild<QListWidget *>();
	auto *search = view.findChild<LineEdit *>();
	window.show(); window.activateWindow();
	search->setFocus();
	waitUntil([&] { return search->hasFocus(); });
	search->setText("match");
	require(list->currentRow() == 1 && search->hasFocus(), "Search did not preselect its first match");
	auto press = [&](int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
		QWidget *focused = QApplication::focusWidget();
		require(focused != nullptr, "Navigation fixture lost focus");
		QKeyEvent event(QEvent::KeyPress, key, modifiers);
		QCoreApplication::sendEvent(focused, &event);
	};
	auto selected = [&](int row) {
		return list->currentRow() == row && list->itemWidget(list->item(row))->hasFocus();
	};
	press(Qt::Key_Tab);
	require(selected(3), "First Tab from search did not advance past the selected result");
	press(Qt::Key_Right);
	require(selected(3), "Right arrow wrapped past the final search result");
	search->setFocus(); press(Qt::Key_Tab);
	require(selected(1), "Tab from search did not wrap from the last visible result");
	press(Qt::Key_Left);
	require(selected(1), "Left arrow wrapped before the first search result");
	search->setFocus(); press(Qt::Key_Backtab, Qt::ShiftModifier);
	require(selected(3), "Shift-Tab from search did not wrap backwards");
	press(Qt::Key_Backtab, Qt::ShiftModifier);
	require(selected(1), "Shift-Tab on a card did not skip hidden results");
	press(Qt::Key_Tab); press(Qt::Key_Tab);
	require(selected(1), "Tab stopped cycling after entering the cards");

	/* Preserve the search arrow's existing focus-transfer behavior. */
	search->setFocus(); press(Qt::Key_Right);
	require(selected(1), "Right arrow from search stopped entering the current result");
	search->setFocus(); search->setText("match last"); press(Qt::Key_Tab);
	require(selected(3), "Tab failed with a single search result");
	search->setFocus(); search->setText("no matches");
	press(Qt::Key_Tab); press(Qt::Key_Backtab, Qt::ShiftModifier);
	require(search->hasFocus(), "Tab left search when there were no visible results");

	search->clear(); list->setCurrentRow(1); search->setFocus(); press(Qt::Key_Tab);
	require(selected(2), "Tab from empty search did not advance the current selection");
	list->setCurrentRow(-1); search->setFocus(); press(Qt::Key_Tab);
	require(selected(0), "Tab without a selection did not enter the first result");
}

void searchInputMethod(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load(); repository.finishLoad({textEntry("是中文"), textEntry("other")});
	auto *search = view.findChild<LineEdit *>();
	auto *list = view.findChild<QListWidget *>();
	window.show(); window.activateWindow(); view.focusCurrent();
	waitUntil([&] { return QApplication::activeWindow() == &window; });
	require(list->itemWidget(list->item(0))->hasFocus(), "Fixture did not focus its card");

	/* Cocoa checks shortcuts before asking the focused editor to compose.
	 * The first letter must already belong to search at that point. */
	QKeyEvent first(QEvent::ShortcutOverride, Qt::Key_S, Qt::NoModifier, "s");
	QCoreApplication::sendEvent(QApplication::focusWidget(), &first);
	require(search->hasFocus(), "First search key reached the input method with a card focused");
	require(search->text().isEmpty(), "Shortcut routing inserted the raw pinyin letter");
	QInputMethodEvent preedit("shi", {});
	QCoreApplication::sendEvent(search, &preedit);
	require(search->text().isEmpty() && !list->item(1)->isHidden(), "Uncommitted pinyin filtered history");
	QInputMethodEvent commit;
	commit.setCommitString(QString::fromUtf8("是"));
	QCoreApplication::sendEvent(search, &commit);
	require(search->text() == QString::fromUtf8("是"), "Committed Chinese retained raw pinyin");
	require(!list->item(0)->isHidden() && list->item(1)->isHidden(), "Committed Chinese did not filter history");

	search->clear(); view.focusCurrent();
	QKeyEvent latinStart(QEvent::ShortcutOverride, Qt::Key_O, Qt::NoModifier, "o");
	QCoreApplication::sendEvent(QApplication::focusWidget(), &latinStart);
	QKeyEvent latin(QEvent::KeyPress, Qt::Key_O, Qt::NoModifier, "o");
	QCoreApplication::sendEvent(QApplication::focusWidget(), &latin);
	require(search->text() == "o", "Direct Latin typing was lost or duplicated");

	search->clear();
	for (QWidget *target : {list->itemWidget(list->item(0)), static_cast<QWidget *>(&view)}) {
		require(target, "Missing input method target");
		target->setFocus();
		QInputMethodQueryEvent query(Qt::ImEnabled | Qt::ImCursorRectangle);
		QCoreApplication::sendEvent(target, &query);
		require(target->hasFocus() && target->testAttribute(Qt::WA_InputMethodEnabled) &&
			query.value(Qt::ImEnabled).toBool(),
			"Browsing disabled the input method before a switch or first key");
		require(target->mapToGlobal(query.value(Qt::ImCursorRectangle).toRect().topLeft()) ==
			search->mapToGlobal(search->inputMethodQuery(Qt::ImCursorRectangle).toRect().topLeft()),
			"Candidate window was not anchored at the search caret");
		QInputMethodEvent empty;
		QCoreApplication::sendEvent(target, &empty);
		require(target->hasFocus(), "An empty input method update interrupted browsing");
		if (target == &view) {
			QInputMethodEvent start("shi", {});
			QCoreApplication::sendEvent(target, &start);
			require(search->hasFocus() && search->text().isEmpty(),
				"Native preedit did not reach the search editor");
		}
		QInputMethodEvent result;
		result.setCommitString(QString::fromUtf8("是"));
		QCoreApplication::sendEvent(QApplication::focusWidget(), &result);
		require(search->hasFocus() && search->text() == QString::fromUtf8("是") &&
			list->item(1)->isHidden(), "Direct input method commit did not filter once");
		search->clear();
	}
}

void searchNavigationGeometry(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	window.setStyleSheet("QListWidget { border: 0; }");
	history.load();
	repository.finishLoad({textEntry("match first"), textEntry("match second"), textEntry("other")});
	auto *search = view.findChild<LineEdit *>();
	auto *list = view.findChild<QListWidget *>();
	auto *scroll = view.findChild<ElasticScrollController *>();
	window.show(); window.activateWindow(); search->setFocus();
	waitUntil([&] { return search->hasFocus(); });
	list->doItemsLayout();
	const QPoint origin = list->viewport()->pos();
	const int cardTop = list->itemWidget(list->item(0))->mapTo(&window, QPoint()).y();
	auto pressTab = [&] {
		QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
		QCoreApplication::sendEvent(QApplication::focusWidget(), &tab);
		require(list->viewport()->pos() == origin, "Tab moved the idle viewport");
		require(list->itemWidget(list->item(0))->mapTo(&window, QPoint()).y() == cardTop,
			"Tab shifted the row of cards vertically");
	};
	pressTab();
	require(list->currentRow() == 1 && list->itemWidget(list->item(1))->hasFocus(),
		"Tab no longer advances from search to the next card");
	search->setFocus(); search->setText("match");
	pressTab();
	require(list->currentRow() == 1, "Filtered Tab stopped advancing selection");

	/* Cancelling real overshoot must still return to the settled layout. */
	scroll->beginDrag(); scroll->dragTo(80);
	require(list->viewport()->x() > origin.x(), "Fixture did not stretch the viewport");
	search->setFocus(); pressTab();
	require(!scroll->active() && list->currentRow() == 0,
		"Tab failed to cancel overshoot and cycle selection");
	scroll->wheel(-80, true, Qt::ScrollBegin);
	require(list->viewport()->x() > origin.x(), "Fixture did not stretch with a touchpad");
	scroll->cancel();
	require(list->viewport()->pos() == origin, "Touchpad cancellation did not restore the viewport");
}

void pointerBrowsingKeepsPosition(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	QList<HistoryEntry> entries;
	for (int i = 0; i < 12; ++i) entries.append(textEntry(QString("browse %1").arg(i)));
	repository.finishLoad(entries);
	auto *list = view.findChild<QListWidget *>();
	auto *scroll = view.findChild<ElasticScrollController *>();
	window.show(); window.activateWindow(); view.focusCurrent();
	waitUntil([&] { return QApplication::activeWindow() == &window; });
	list->doItemsLayout();
	QWidget *first = list->itemWidget(list->item(0));
	QWidget *viewport = list->viewport();
	const QPoint local = viewport->rect().center();
	const QPoint global = viewport->mapToGlobal(local);
	/* Selection can advance before native activation restores the old focus. */
	list->setCurrentRow(3);
	list->horizontalScrollBar()->setValue(0);
	QWheelEvent wheel(local, global, QPoint(-900, 0), {}, Qt::NoButton,
		Qt::NoModifier, Qt::ScrollBegin, false);
	QCoreApplication::sendEvent(viewport, &wheel);
	require(list->horizontalScrollBar()->value() == 900 && list->currentRow() == 3,
		"Pointer browsing changed selection or failed to scroll");
	/* The first native activation can restore focus to the previously
	 * selected persistent card after browsing has already started. */
	QFocusEvent restore(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
	QCoreApplication::sendEvent(first, &restore);
	require(list->horizontalScrollBar()->value() == 900 && list->currentRow() == 3 && scroll->active(),
		"Restoring old card focus rewound pointer browsing");
	require(view.hasFocus(), "Pointer browsing kept focus on an offscreen card");
	QWheelEvent end(local, global, {}, {}, Qt::NoButton,
		Qt::NoModifier, Qt::ScrollEnd, false);
	QCoreApplication::sendEvent(viewport, &end);
	auto mouse = [&](QEvent::Type type, const QPoint &delta) {
		QMouseEvent event(type, local+delta, global+delta,
			type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
			type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
			Qt::NoModifier);
		QCoreApplication::sendEvent(viewport, &event);
	};
	first->setFocus(Qt::OtherFocusReason);
	mouse(QEvent::MouseButtonPress, {});
	mouse(QEvent::MouseMove, {-80, 0});
	require(view.hasFocus() && list->horizontalScrollBar()->value() == 980,
		"Dragging retained stale card focus or reset its origin");
	mouse(QEvent::MouseButtonRelease, {-80, 0});
	scroll->cancel();
	QKeyEvent next(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
	QCoreApplication::sendEvent(&view, &next);
	require(list->currentRow() == 4 && list->itemWidget(list->item(4))->hasFocus() &&
		list->visualItemRect(list->item(4)).intersects(viewport->rect()),
		"Keyboard navigation no longer focuses and reveals its selected card");
	const int selected = list->currentRow();
	const int position = list->horizontalScrollBar()->value();
	QCoreApplication::sendEvent(first, &restore);
	require(list->currentRow() == selected && list->horizontalScrollBar()->value() == position,
		"Stale card focus changed an explicit selection");
	/* Background sync must not reveal an offscreen selection while browsing. */
	view.setFocus();
	list->horizontalScrollBar()->setValue(list->horizontalScrollBar()->maximum()/2);
	const int browsingPosition = list->horizontalScrollBar()->value();
	auto chosen = qobject_cast<PasteItem *>(list->itemWidget(list->currentItem()))->entry();
	history.mergeSynced(textEntry("remote browsing item", QDateTime::currentDateTime().addDays(-1)), {});
	require(list->horizontalScrollBar()->value() == browsingPosition,
		"A remote arrival scrolled back to the selected card");
	auto replacement = cloneEntry(*chosen);
	replacement->time = QDateTime::currentDateTime().addSecs(10);
	replacement->events.copy = nextVersion(chosen->events.copy);
	history.mergeSynced(replacement, {});
	require(qobject_cast<PasteItem *>(list->itemWidget(list->currentItem()))->entry() == replacement &&
		list->horizontalScrollBar()->value() == browsingPosition && view.hasFocus(),
		"Sync replacement rewound browsing or stole neutral panel focus");
}

void interruptedScrollNavigation(void)
{
	MemoryRepository repository; HistoryService history(repository);
	QWidget window; window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window); layout.addWidget(&view);
	QList<HistoryEntry> entries;
	for (int i = 0; i < 20; ++i) entries.append(textEntry(QString("navigation %1").arg(i)));
	history.load(); repository.finishLoad(entries);
	auto *list = view.findChild<QListWidget *>();
	auto *scroll = view.findChild<ElasticScrollController *>();
	window.show(); window.activateWindow(); view.focusCurrent();
	waitUntil([&] { return QApplication::activeWindow() == &window; });
	list->doItemsLayout();
	const QPoint origin = list->viewport()->pos();
	auto wheel = [&](int distance, Qt::ScrollPhase phase) {
		QWidget *viewport = list->viewport();
		const QPoint point = viewport->rect().center();
		QWheelEvent event(point, viewport->mapToGlobal(point), QPoint(-distance, 0), {},
			Qt::NoButton, Qt::NoModifier, phase, false);
		QCoreApplication::sendEvent(viewport, &event);
	};
	auto press = [&](int key) {
		QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
		QCoreApplication::sendEvent(QApplication::focusWidget(), &event);
	};
	auto mouse = [&](QWidget *target, QEvent::Type type) {
		const QPoint point = target->rect().center();
		QMouseEvent event(type, point, target->mapToGlobal(point), Qt::LeftButton,
			type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
		QCoreApplication::sendEvent(target, &event);
	};
	wheel(900, Qt::ScrollBegin);
	require(list->horizontalScrollBar()->value() == 900 && view.hasFocus(),
		"Touchpad fixture did not scroll with panel focus");
	press(Qt::Key_Home);
	require(list->currentRow() == 0 && list->horizontalScrollBar()->value() == 0 && !scroll->active() &&
		list->viewport()->pos() == origin && list->itemWidget(list->item(0))->hasFocus(),
		"Home during touchpad scrolling did not restore the first card and viewport");
	/* Remaining native inertia belongs to the interrupted gesture. */
	wheel(120, Qt::ScrollMomentum); wheel(0, Qt::ScrollEnd);
	require(list->horizontalScrollBar()->value() == 0 && list->viewport()->pos() == origin,
		"Late touchpad momentum moved the Home selection offscreen");
	for (int repeat = 0; repeat < 12; ++repeat) {
		wheel(-120, Qt::ScrollBegin);
		require(list->viewport()->x() > origin.x(), "Fixture did not reach elastic overshoot");
		QWidget *first = list->itemWidget(list->item(0));
		if (repeat%2) {
			/* A native momentum event may arrive between mouse-down and up. */
			mouse(first, QEvent::MouseButtonPress);
			wheel(20, Qt::ScrollMomentum);
		}
		press(Qt::Key_Home);
		require(list->horizontalScrollBar()->value() == 0 && !scroll->active() &&
			list->viewport()->pos() == origin && list->currentRow() == 0,
			"Home at the left boundary retained overshoot with an unchanged scrollbar");
		if (repeat%2) mouse(first, QEvent::MouseButtonRelease);
		wheel(40, Qt::ScrollMomentum); wheel(0, Qt::ScrollEnd);
		require(list->viewport()->pos() == origin && list->horizontalScrollBar()->value() == 0 &&
			list->currentItem()->isSelected() && !first->isHidden() &&
			list->visualItemRect(list->item(0)).intersects(list->viewport()->rect()) &&
			first->geometry() == list->visualItemRect(list->item(0)),
			"Click release or late inertia hid the Home selection or shifted the viewport");
		press(Qt::Key_End);
		require(list->currentRow() == list->count()-1 && !scroll->active() &&
			list->viewport()->pos() == origin &&
			list->visualItemRect(list->currentItem()).intersects(list->viewport()->rect()),
			"End did not reveal the final selected card");
		wheel(120, Qt::ScrollBegin); press(Qt::Key_Home);
		require(list->horizontalScrollBar()->value() == 0 && list->viewport()->pos() == origin,
			"Returning Home from right overshoot shifted the viewport");
	}
	view.setFocus();
	press(Qt::Key_Right);
	require(list->currentRow() == 1 && list->itemWidget(list->item(1))->hasFocus(),
		"Arrow navigation failed after interrupted touchpad scrolling");
	/* Filtered boundary commands skip hidden cards; an empty result is safe. */
	auto *search = view.findChild<LineEdit *>(); search->setText("navigation 1"); view.setFocus();
	press(Qt::Key_End);
	require(list->currentRow() == 19, "End selected a hidden search result");
	press(Qt::Key_Home);
	require(list->currentRow() == 1, "Home selected a hidden search result");
	search->setText("no matching cards"); view.setFocus(); press(Qt::Key_Home); press(Qt::Key_End);
	require(list->currentRow() == -1 && list->horizontalScrollBar()->maximum() == 0,
		"Boundary navigation retained a stale scroll range for empty results");
	/* Home/End in the editor retain their text-editing meaning. */
	search->setFocus();
	search->setText("navigation"); search->setCursorPosition(5);
	const int searchRow = list->currentRow();
	press(Qt::Key_Home);
	require(search->hasFocus() && list->currentRow() == searchRow && search->text() == "navigation",
		"History navigation intercepted Home in the search editor");
}

void elasticViewportRelayout(void)
{
	QListWidget list;
	list.resize(800, 300); list.setFlow(QListView::LeftToRight);
	list.setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	list.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	list.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	for (int i = 0; i < 12; ++i) {
		auto *item = new QListWidgetItem(QString::number(i), &list);
		item->setSizeHint(QSize(250, 250));
	}
	ElasticScrollController scroll(&list);
	list.show(); list.doItemsLayout();
	scroll.wheel(-120, true, Qt::ScrollBegin);
	list.setStyleSheet("QListWidget { border: 6px solid black; }");
	list.doItemsLayout();
	const QPoint layoutOrigin = list.contentsRect().topLeft();
	scroll.cancel();
	require(list.viewport()->pos() == layoutOrigin,
		"Cancelling an interrupted layout restored an obsolete viewport origin");
	scroll.wheel(400, true, Qt::ScrollBegin); scroll.cancel();
	list.horizontalScrollBar()->setValue(0);
	require(list.viewport()->pos() == layoutOrigin && list.visualItemRect(list.item(0)).left() == 0,
		"Scrolling after a viewport layout change could not return to the left edge");
}

void dragReleaseInertia(void)
{
	QListWidget list;
	list.setAttribute(Qt::WA_DontShowOnScreen);
	list.resize(800, 300);
	list.setFlow(QListView::LeftToRight);
	list.setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
	list.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	list.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	list.setFocusPolicy(Qt::NoFocus);
	for (int i = 0; i < 80; ++i) {
		auto *item = new QListWidgetItem(QString::number(i), &list);
		item->setSizeHint(QSize(240, 240));
	}
	ElasticScrollController scroll(&list);
	list.show();
	list.doItemsLayout();
	auto *bar = list.horizontalScrollBar();
	require(bar->maximum() > 10000, "Inertia fixture has no scrolling range");
	const QPoint origin = list.viewport()->pos();
	auto pause = [](int milliseconds) {
		QEventLoop loop;
		QTimer::singleShot(milliseconds, Qt::PreciseTimer, &loop, &QEventLoop::quit);
		loop.exec();
	};
	auto settle = [&] { waitUntil([&] { return !scroll.active(); }); };
	auto fling = [&](qreal distance, int interval = 8, qreal finalTravel = 32,
			 qint64 *duration = nullptr, int initialHold = 0, qreal *initialSpeed = nullptr,
			 QList<QPointF> *samples = nullptr, int finalDelay = 0) {
		bar->setValue(4000);
		scroll.beginDrag();
		if (initialHold) pause(initialHold);
		const qreal direction = distance < 0 ? -1 : 1;
		const qreal tail = qMin(qAbs(distance), finalTravel);
		const qreal prefix = qAbs(distance)-tail;
		QElapsedTimer coastClock;
		QTimer sampleTimer;
		sampleTimer.setTimerType(Qt::PreciseTimer);
		sampleTimer.setInterval(16);
		QObject::connect(&sampleTimer, &QTimer::timeout, &list, [&] {
			samples->append(QPointF(coastClock.nsecsElapsed()/1e9, scroll.position()));
		});
		scroll.dragTo(direction*prefix);
		/* Advance by elapsed time so late timer delivery does not change
		 * the intended pointer speed. Do not clamp the final sample: a
		 * late event must keep moving at that speed beyond the deadline. */
		QElapsedTimer gestureClock;
		gestureClock.start();
		const int gestureDuration = interval*16;
		qreal progress = 0;
		while (progress < 1) {
			pause(interval);
			if (finalDelay && gestureClock.elapsed()+interval >= gestureDuration) {
				pause(finalDelay);
				finalDelay = 0;
			}
			progress = gestureClock.nsecsElapsed()/(gestureDuration*1e6);
			scroll.dragTo(direction*(prefix+tail*progress));
		}
		const qreal released = scroll.position();
		coastClock.start();
		/* Release immediately; timer setup and assertions must not add a
		 * stationary interval that changes the velocity being compared. */
		scroll.releaseDrag();
		require(qAbs(released-(4000-direction*(prefix+tail*progress))) < 1,
			"Dragging stopped tracking the pointer");
		if (samples) {
			samples->append(QPointF(0, released));
			sampleTimer.start();
		}
		if (initialSpeed) {
			// Measure a completed frame, not a timeout that can run before a
			// pending animation frame and divide old motion by newer wall time.
			bool moved = false;
			QObject observer;
			QObject::connect(bar, &QScrollBar::valueChanged, &observer, [&] {
				if (moved || scroll.position() == released) return;
				*initialSpeed = (scroll.position()-released)/(coastClock.nsecsElapsed()/1e9);
				moved = true;
			});
			waitUntil([&] { return moved; });
		}
		settle();
		sampleTimer.stop();
		if (samples) samples->append(QPointF(coastClock.nsecsElapsed()/1e9, scroll.position()));
		if (duration) *duration = coastClock.elapsed();
		return scroll.position()-released;
	};
	const qreal tinyTravel = fling(-24);
	qint64 shortDuration = 0, fastDuration = 0;
	const qreal shortTravel = fling(-64, 8, 32, &shortDuration);
	const qreal longTravel = fling(-320);
	const qreal slowTravel = fling(-320, 24);
	QList<QPointF> fastSamples;
	const qreal fastTravel = fling(-320, 8, 128, &fastDuration, 0, nullptr, &fastSamples);
	const qreal heldBeforeMoving = fling(-320, 8, 32, nullptr, 120);
	const qreal delayedTravel = fling(-320, 8, 32, nullptr, 0, nullptr, nullptr, 40);
	qInfo() << "release inertia: tiny" << tinyTravel << "short" << shortTravel << "long" << longTravel
		<< "slow" << slowTravel << "fast" << fastTravel << "held" << heldBeforeMoving
		<< "delayed" << delayedTravel
		<< "duration ms" << shortDuration << fastDuration;
	require(tinyTravel >= 0 && tinyTravel < 80, "Brief movement coasted too far");
	require(shortTravel > 0 && shortTravel < 100, "Moderate release coasted too far");
	require(qAbs(delayedTravel-longTravel) < 8, "A late final pointer sample changed the release speed");
	require(qAbs(longTravel-shortTravel) < 8 && qAbs(heldBeforeMoving-longTravel) < 8,
		"Earlier travel or time held changed the same release speed");
	require(fastTravel > longTravel*2 && longTravel > slowTravel*2,
		"Release speed did not control the coast distance");
	require(shortDuration > 300 && shortDuration < 900 && fastDuration > 1300 && fastDuration < 1900,
		"Release inertia stopped abruptly or lingered too long");
	auto positionBeforeEnd = [&](qreal seconds) {
		const qreal time = fastSamples.constLast().x()-seconds;
		for (int i = fastSamples.size()-1; i >= 0; --i)
			if (fastSamples[i].x() <= time) return fastSamples[i].y();
		return fastSamples.constFirst().y();
	};
	const qreal tailTravel = qAbs(fastSamples.constLast().y()-positionBeforeEnd(0.24));
	const qreal previousTravel = qAbs(positionBeforeEnd(0.24)-positionBeforeEnd(0.48));
	qInfo() << "soft tail: last/previous 240 ms px" << tailTravel << previousTravel;
	require(fastTravel < 600 && tailTravel < 6 && previousTravel > tailTravel*3,
		"The final movement kept braking sharply or extended the browsing range");
	const qreal capped = fling(-800);
	const qreal veryLong = fling(-1500);
	qInfo() << "long-stroke inertia:" << capped << veryLong;
	require(qAbs(capped-longTravel) < 8 && qAbs(veryLong-longTravel) < 8,
		"Long strokes amplified the same release speed");
	qreal fastInitialSpeed = 0, narrowInitialSpeed = 0;
	const qreal fastBoundedTravel = fling(-1500, 8, 896, nullptr, 0, &fastInitialSpeed);
	list.resize(160, 300); list.doItemsLayout();
	const qreal narrowTravel = fling(-1500, 8, 896, nullptr, 0, &narrowInitialSpeed);
	qInfo() << "fast flick: initial px/s" << fastInitialSpeed << narrowInitialSpeed
		<< "tail px" << fastBoundedTravel << narrowTravel;
	require(fastInitialSpeed > 3000 && narrowInitialSpeed > fastInitialSpeed*0.8,
		"Fast flick velocity was capped by the viewport or tail distance");
	require(fastBoundedTravel > 500 && fastBoundedTravel <= 901 && narrowTravel <= 901,
		"A fast release coasted too far");
	list.resize(800, 300); list.doItemsLayout();
	require(fling(320) < -shortTravel/2, "Rightward drag lost its inertia direction");

	bar->setValue(4000);
	scroll.beginDrag(); scroll.dragTo(-320); scroll.dragTo(-308);
	const qreal reversed = scroll.position();
	scroll.releaseDrag(); settle();
	require(scroll.position() < reversed && reversed-scroll.position() <= 901,
		"Reversal retained forward momentum or exceeded the browsing range");
	bar->setValue(4000);
	scroll.beginDrag(); scroll.dragTo(-320); scroll.dragTo(-318);
	const qreal jittered = scroll.position();
	scroll.releaseDrag(); settle();
	require(scroll.position()-jittered > longTravel/2, "Minor pointer jitter discarded the release speed");

	bar->setValue(4000);
	scroll.beginDrag(); scroll.dragTo(-320); pause(120);
	const qreal held = scroll.position();
	/* MouseButtonRelease reports the same endpoint after stopping at B. */
	scroll.dragTo(-320); scroll.releaseDrag();
	require(!scroll.active() && scroll.position() == held, "Stopping at B still launched inertia");
	pause(60);
	require(scroll.position() == held, "Stopped release moved after the event returned");
	scroll.beginDrag(); scroll.dragTo(-320); pause(60);
	const qreal brieflyStopped = scroll.position();
	scroll.releaseDrag();
	require(!scroll.active() && scroll.position() == brieflyStopped, "A brief stop retained stale speed");
	scroll.beginDrag(); scroll.dragTo(-320); pause(120); scroll.dragTo(-322);
	const qreal corrected = scroll.position();
	scroll.releaseDrag();
	require(!scroll.active() && scroll.position() == corrected,
		"A tiny correction after stopping restored the old fling");
	bar->setValue(4000);
	scroll.beginDrag(); scroll.dragTo(-320); pause(120); scroll.dragTo(-380);
	const qreal resumed = scroll.position();
	scroll.releaseDrag(); settle();
	require(scroll.position()-resumed > longTravel, "A resumed moving release lost its momentum");
	scroll.beginDrag(); scroll.dragTo(-320); scroll.releaseDrag(false);
	require(!scroll.active(), "Cancelled drag still started inertia");
	const qreal beforeTouchpad = scroll.position();
	scroll.wheel(80, true, Qt::ScrollBegin);
	require(qAbs(scroll.position()-beforeTouchpad-80) < 1, "Native touchpad movement was amplified");
	const qreal touchpad = scroll.position();
	scroll.wheel(20, true, Qt::ScrollMomentum);
	require(qAbs(scroll.position()-touchpad-20) < 1, "Native touchpad inertia was amplified");
	scroll.wheel(0, true, Qt::ScrollEnd);

	bar->setValue(0);
	scroll.beginDrag(); scroll.dragTo(120); scroll.releaseDrag(); settle();
	require(bar->value() == 0 && list.viewport()->pos() == origin, "Left edge failed to return");
	bar->setValue(bar->maximum()-40);
	scroll.beginDrag(); scroll.dragTo(-400); scroll.releaseDrag(); settle();
	require(bar->value() == bar->maximum() && list.viewport()->pos() == origin, "Right edge failed to return");
	bar->setValue(4000);
	scroll.beginDrag(); scroll.dragTo(-320); scroll.releaseDrag();
	scroll.beginDrag();
	const qreal stopped = scroll.position();
	pause(40);
	require(scroll.position() == stopped, "Press failed to stop inertia");
	scroll.releaseDrag(false);
	scroll.beginDrag(); scroll.dragTo(-320); scroll.releaseDrag(); list.hide();
	require(!scroll.active() && list.viewport()->pos() == origin, "Hide failed to cancel inertia");
}

void previewKeyboardRouting(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	auto first = textEntry("first preview"), second = textEntry("second preview");
	repository.finishLoad({first, second});
	auto *list = view.findChild<QListWidget *>();
	auto *search = view.findChild<LineEdit *>();
	window.show(); window.activateWindow(); view.focusCurrent();
	waitUntil([&] { return QApplication::activeWindow() == &window; });
	list->setCurrentRow(1);
	HistoryEntry previewed;
	int requests = 0;
	QObject::connect(&view, &HistoryView::previewRequested, &view,
		[&](HistoryEntry entry) { previewed = entry; ++requests; });
	auto press = [](QWidget *receiver, bool repeat = false) {
		QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, " ", repeat);
		QCoreApplication::sendEvent(receiver, &space);
	};
	QWidget *card = list->itemWidget(list->item(1));
	auto modifiedSpace = [&](QWidget *receiver, Qt::KeyboardModifiers modifiers) {
		const int before = requests, row = list->currentRow();
		QKeyEvent shortcut(QEvent::ShortcutOverride, Qt::Key_Space, modifiers, " ");
		shortcut.ignore();
		QCoreApplication::sendEvent(receiver, &shortcut);
		require(!shortcut.isAccepted(), "Preview reserved a modified Space shortcut");
		QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, modifiers, " ");
		QCoreApplication::sendEvent(receiver, &press);
		require(requests == before && list->currentRow() == row && search->text().isEmpty(),
			"Modified Space previewed a card or typed into search");
	};
	for (QWidget *receiver : {static_cast<QWidget *>(&view), list->viewport(), &window, card}) {
		const int before = requests;
		receiver->setFocus();
		for (auto modifier : {Qt::ControlModifier, Qt::MetaModifier, Qt::AltModifier, Qt::ShiftModifier})
			modifiedSpace(receiver, modifier);
		press(receiver);
		require(requests == before+1 && previewed == second,
			"Space did not preview the selected entry outside card focus");
		press(receiver, true);
		require(requests == before+1, "Holding Space repeated the preview command");
	}
	search->setFocus();
	modifiedSpace(search, Qt::ControlModifier);
	require(search->hasFocus(), "Input source switch moved focus away from search");
	search->setText("second");
	const int before = requests;
	press(search);
	require(requests == before && search->text() == "second ", "Preview consumed a search space");
	QInputMethodEvent preedit("shi", {});
	QCoreApplication::sendEvent(search, &preedit);
	press(search);
	require(requests == before && search->hasFocus(), "Preview interrupted candidate selection");
	QInputMethodEvent cancel;
	QCoreApplication::sendEvent(search, &cancel);
	search->setText("no matching entry");
	view.setFocus();
	press(&view);
	require(requests == before, "Space previewed a hidden result");
	search->clear();
	PreviewDialog dialog(*first, &window);
	dialog.show(); dialog.activateWindow();
	waitUntil([&] { return QApplication::activeWindow() == &dialog; });
	press(&view);
	require(requests == before, "Space opened history behind a modal preview");
	dialog.hide(); window.hide();
	/* Exercise the card's own keyboard handler without the panel filter. */
	list->setCurrentRow(0);
	view.focusCurrent();
	modifiedSpace(list->itemWidget(list->currentItem()), Qt::ControlModifier);
}

void composingSearchCommands(void)
{
	QWidget window;
	QVBoxLayout layout(&window);
	SearchBar bar(&window, 360, 38);
	layout.addWidget(&bar);
	auto *search = bar.findChild<LineEdit *>();
	auto *clear = search->findChild<QAbstractButton *>("SearchClear");
	require(clear && clear->focusPolicy() == Qt::NoFocus && !clear->accessibleName().isEmpty(),
		"Search clear control took keyboard focus or lost its label");
	const QPoint icon = clear->geometry().center();
	int pasted = 0, moved = 0, hidden = 0;
	QObject::connect(&bar, &SearchBar::selectItem, [&] { ++pasted; });
	QObject::connect(&bar, &SearchBar::selectPlainTextItem, [&] { ++pasted; });
	QObject::connect(&bar, &SearchBar::moveFocusPrevNext, [&](bool, bool) { ++moved; });
	QObject::connect(&bar, &SearchBar::hideWindow, [&] { ++hidden; });
	window.show(); window.activateWindow(); search->setFocus();
	waitUntil([&] { return search->hasFocus(); });
	const QRect caret = search->inputMethodQuery(Qt::ImCursorRectangle).toRect();
	require(!clear->isEnabled() && !search->childAt(icon) && caret.left() > icon.x(),
		"Empty search lens intercepted a click or overlapped the caret");
	for (int key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Escape, Qt::Key_Tab,
		Qt::Key_Backtab, Qt::Key_Right, Qt::Key_Down, Qt::Key_Space}) {
		QInputMethodEvent preedit("shi", {});
		QCoreApplication::sendEvent(search, &preedit);
		require(!clear->isEnabled(), "Uncommitted pinyin enabled the clear button");
		QKeyEvent shortcut(QEvent::ShortcutOverride, key, Qt::ShiftModifier);
		shortcut.ignore();
		QCoreApplication::sendEvent(search, &shortcut);
		require(shortcut.isAccepted(), "Composition leaked a shortcut to the panel");
		QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
		QCoreApplication::sendEvent(search, &press);
		require(!pasted && !moved && !hidden, "Composition triggered a panel command");
	}
	QInputMethodEvent cancel;
	QCoreApplication::sendEvent(search, &cancel);
	search->clear();
	QInputMethodEvent partial("wen", {});
	partial.setCommitString(QString::fromUtf8("中"));
	QCoreApplication::sendEvent(search, &partial);
	require(search->text() == QString::fromUtf8("中"), "Partial commit saved its remaining pinyin");
	QKeyEvent composingEnter(QEvent::KeyPress, Qt::Key_Return, Qt::ShiftModifier);
	QCoreApplication::sendEvent(search, &composingEnter);
	require(!pasted, "Partial commit ended composition before its remaining candidates");
	require(clear->isEnabled() && search->childAt(icon) == clear,
		"Committed text did not turn the search lens into a clear target");
	clear->click();
	require(search->text().isEmpty() && search->hasFocus() && !clear->isEnabled(),
		"Clearing search retained input method text or lost editor focus");
	QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
	QCoreApplication::sendEvent(search, &enter);
	QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
	QCoreApplication::sendEvent(search, &tab);
	require(pasted == 1 && moved == 1, "Panel commands did not resume after composition");
	search->setText("saved");
	search->clearFocus();
	clear->click();
	require(search->hasFocus() && search->text().isEmpty() && !search->childAt(icon),
		"Clearing from browsing did not restore the editor and passive lens");
}

void searchKeepsInputFocus(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.resize(1200, 450);
	HistoryView view(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(&view);
	history.load();
	repository.finishLoad({textEntry("other"), textEntry("收到 sd")});
	auto *search = view.findChild<LineEdit *>();
	auto *list = view.findChild<QListWidget *>();
	window.show(); window.activateWindow(); search->setFocus();
	waitUntil([&] { return search->hasFocus(); });
	int focusLosses = 0;
	QObject observer;
	QObject::connect(qApp, &QApplication::focusChanged, &observer,
		[&](QWidget *before, QWidget *) { if (before == search) ++focusLosses; });

	/* The first match must change the current row. Merely restoring search
	 * focus afterward commits Cocoa's still-active preedit a second time. */
	QInputMethodEvent preedit("s'd", {});
	QCoreApplication::sendEvent(search, &preedit);
	QInputMethodEvent commit;
	commit.setCommitString("sd");
	QCoreApplication::sendEvent(search, &commit);
	require(search->text() == "sd" && list->currentRow() == 1,
		"Latin IME confirmation did not select the matching result");
	require(focusLosses == 0, "Search filtering temporarily stole input focus");
	search->clear();
	require(list->currentRow() == 0 && focusLosses == 0,
		"Restoring the previous selection stole search focus");

	QInputMethodEvent partial("dao", {});
	partial.setCommitString(QString::fromUtf8("收"));
	QCoreApplication::sendEvent(search, &partial);
	require(search->text() == QString::fromUtf8("收") && list->currentRow() == 1 && focusLosses == 0,
		"Filtering a partial Chinese commit interrupted composition");
	commit.setCommitString(QString::fromUtf8("到"));
	QCoreApplication::sendEvent(search, &commit);
	require(search->text() == QString::fromUtf8("收到") && focusLosses == 0,
		"Chinese confirmation lost search focus");
	search->setText("no match");
	require(list->item(0)->isHidden() && list->item(1)->isHidden() && search->hasFocus() && focusLosses == 0,
		"An empty result set stole search focus");
}

void pointerCommands(void)
{
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	window.setAttribute(Qt::WA_DontShowOnScreen);
	window.resize(1200, 360);
	auto *view = new HistoryView(history, &window);
	QVBoxLayout layout(&window);
	layout.addWidget(view);
	history.load();
	repository.finishLoad({textEntry("drag first"), textEntry("drag second")});
	auto *list = view->findChild<QListWidget *>();
	auto *pointer = view->findChild<CardInteractionController *>();
	auto *swipe = window.findChild<CardSwipeOverlay *>();
	for (QWidget *child : window.findChildren<QWidget *>())
		if (child->isWindow()) child->setAttribute(Qt::WA_DontShowOnScreen);
	window.show();
	list->doItemsLayout();
	auto *card = qobject_cast<PasteItem *>(list->itemWidget(list->item(0)));
	require(pointer && swipe && card && card->isVisible(), "Gesture fixture is not laid out");
	const QPoint origin = card->mapToGlobal(card->rect().center());
	auto mouse = [&](QEvent::Type type, const QPoint &delta) {
		const QPoint global = origin+delta;
		const bool move = type == QEvent::MouseMove;
		QMouseEvent event(type, card->mapFromGlobal(global), global,
			move ? Qt::NoButton : Qt::LeftButton,
			type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
			Qt::NoModifier);
		require(pointer->handleEvent(card, &event), "Gesture was not handled");
	};
	/* Horizontal direction must stay locked even after moving upward. */
	mouse(QEvent::MouseButtonPress, {});
	mouse(QEvent::MouseMove, {-50, -2});
	mouse(QEvent::MouseMove, {-50, -260});
	mouse(QEvent::MouseButtonRelease, {-50, -260});
	require(history.entries().size() == 2 && !history.canUndo(), "Browsing turned into deletion");
	/* The final release position can cancel an otherwise ready deletion. */
	mouse(QEvent::MouseButtonPress, {});
	mouse(QEvent::MouseMove, {0, -260});
	require(swipe->ready(), "Upward drag did not reach dismissal threshold");
	mouse(QEvent::MouseButtonRelease, {0, -20});
	require(history.entries().size() == 2 && !history.canUndo(), "Below-threshold release deleted a card");
	view->cancelInteractions();
	mouse(QEvent::MouseButtonPress, {});
	mouse(QEvent::MouseMove, {0, -260});
	mouse(QEvent::MouseButtonRelease, {0, -260});
	require(history.entries().size() == 1 && list->count() == 1, "Dismissal was not committed at release");
	require(swipe->dismissalId(card) != 0, "Dismissal lost its visual identity");
	for (QShortcut *shortcut : view->findChildren<QShortcut *>()) {
		if (shortcut->key() == QKeySequence("Ctrl+Z"))
			QMetaObject::invokeMethod(shortcut, "activated", Qt::DirectConnection);
	}
	require(list->count() == 2 && history.entries().first()->mimeData->text() == "drag first",
		"Immediate undo lost the original position");
	require(swipe->sourceCard() && swipe->offset() > 200,
		"Immediate undo did not continue from the live drag position");
	view->cancelInteractions();
	require(swipe->sourceCard() == nullptr, "Cancelling interactions retained the restored card");
}

void imageFilePreviews(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath(QString::fromUtf8("预览 image.png"));
	QImage pixels(64, 48, QImage::Format_RGB32);
	pixels.fill(Qt::cyan);
	require(pixels.save(path), "Cannot save preview image fixture");
	auto file = textEntry(path);
	file->mimeData->setUrls({QUrl::fromLocalFile(path)});
	file->md5 = ClipboardContent::fingerprint(*file->mimeData);
	auto checkPreview = [](const HistoryEntry &entry, bool image, const QString &fallback = QString()) {
		const QByteArray fingerprint = ClipboardContent::fingerprint(*entry->mimeData);
		PreviewDialog dialog(*entry);
		const auto *text = dialog.findChild<QPlainTextEdit *>("PreviewText");
		bool picture = false;
		for (const QWidget *child : dialog.findChildren<QWidget *>())
			picture |= child->accessibleName() == QObject::tr("Image preview");
		require(picture == image && bool(text) != image, "Preview chose the wrong content representation");
		if (text) require(text->toPlainText() == fallback, "Preview lost its original path fallback");
		require(ClipboardContent::fingerprint(*entry->mimeData) == fingerprint,
			"Preview changed the clipboard payload");
	};
	checkPreview(file, true);
	checkPreview(textEntry(path), true);
	checkPreview(textEntry('"'+path+'"'), true);
	checkPreview(textEntry(QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)), true);
	auto rich = textEntry(path);
	rich->mimeData->setHtml("<p>"+path+"</p>");
	checkPreview(rich, true);
	auto bitmap = textEntry("");
	bitmap->mimeData->setImageData(pixels);
	checkPreview(bitmap, true);

	/* Opening a card must preserve a file payload, including its commands. */
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	HistoryView view(history, &window);
	history.load(); repository.finishLoad({file});
	auto *list = view.findChild<QListWidget *>();
	require(list->count() == 1, "Image file card did not load");
	auto *card = qobject_cast<PasteItem *>(list->itemWidget(list->item(0)));
	HistoryEntry previewed, copied;
	QObject::connect(&view, &HistoryView::previewRequested, &view,
		[&](HistoryEntry entry) { previewed = entry; });
	QObject::connect(&view, &HistoryView::copyRequested, &view,
		[&](HistoryEntry entry, bool, bool) { copied = entry; });
	QKeyEvent space(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
	QCoreApplication::sendEvent(card, &space);
	card->copyData();
	require(previewed == file && copied == file && file->mimeData->urls() == QList<QUrl>{QUrl::fromLocalFile(path)},
		"Preview or copy replaced the file entry with decoded pixels");

	/* File-only previews resolve the source afresh, while separately supplied
	 * clipboard pixels remain self-contained after the file disappears. */
	require(QFile::remove(path), "Cannot remove preview source fixture");
	checkPreview(file, false, path);
	checkPreview(textEntry(path), false, path);
	auto suppliedBitmap = cloneEntry(*file);
	suppliedBitmap->mimeData->setImageData(pixels);
	checkPreview(suppliedBitmap, true);
	QFile ordinary(path);
	require(ordinary.open(QIODevice::WriteOnly), "Cannot create unreadable image fixture");
	ordinary.write("ordinary file contents"); ordinary.close();
	checkPreview(file, false, path);
	require(pixels.save(path), "Cannot restore image fixture");
	checkPreview(file, true);
	auto mixed = cloneEntry(*file);
	mixed->mimeData->setUrls({QUrl::fromLocalFile(path), QUrl::fromLocalFile(directory.path())});
	checkPreview(mixed, false, path+'\n'+directory.path());
	checkPreview(textEntry(directory.path()), false, directory.path());
	checkPreview(textEntry("https://example.invalid/photo.png"), false, "https://example.invalid/photo.png");
	const QString pdfPath = directory.filePath("document.pdf");
	{
		QPdfWriter pdf(pdfPath);
		QPainter painter(&pdf);
		painter.drawText(100, 100, "Ordinary document");
	}
	checkPreview(textEntry(pdfPath), false, pdfPath);

	/* Reloading history after removal must retain the path and not delete
	 * the persisted record merely because its source file is unavailable. */
	require(QFile::remove(path), "Cannot remove image fixture before reload");
	MemoryRepository reloadRepository;
	HistoryService reloadHistory(reloadRepository);
	QWidget reloadWindow;
	HistoryView reloadView(reloadHistory, &reloadWindow);
	reloadHistory.load(); reloadRepository.finishLoad({file});
	require(reloadHistory.entries().size() == 1 && reloadView.findChild<QListWidget *>()->count() == 1 &&
		reloadRepository.removals.isEmpty(), "Missing source file deleted its history record");
}

void svgFilePreviews(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath(QString::fromUtf8("矢量 preview.svg"));
	const QUrl url = QUrl::fromLocalFile(path);
	const QByteArray svg = "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"8\" viewBox=\"0 0 16 8\">"
		"<rect width=\"16\" height=\"8\" fill=\"COLOR\"/>"
		"<circle cx=\"4\" cy=\"4\" r=\"2\" fill=\"#287E68\"/>"
		"<path d=\"M10 2h4M10 4h4M10 6h2\" stroke=\"white\" stroke-width=\"0.6\"/></svg>";
	auto writeSvg = [&](const char *color) {
		QFile file(path);
		require(file.open(QIODevice::WriteOnly), "Cannot write SVG fixture");
		const QByteArray contents = QByteArray(svg).replace("COLOR", color);
		require(file.write(contents) == contents.size(), "Incomplete SVG fixture");
	};
	writeSvg("#111111");
	const QImage large = FilePreview::loadImage(url, 320);
	require(!large.isNull(), "SVG image plugin cannot render the local file");
	require(large.size() == QSize(320, 160), "Small SVG was not rasterized at the requested resolution");
	auto entry = textEntry(path);
	entry->mimeData->setUrls({url});
	QImage fileIcon(8, 8, QImage::Format_RGB32); fileIcon.fill(Qt::green);
	entry->mimeData->setImageData(fileIcon);
	entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
	const QByteArray fingerprint = entry->md5;
	PasteItem card;
	card.setAttribute(Qt::WA_DontShowOnScreen);
	card.resize(280, 260);
	require(card.setEntry(entry, true), "SVG file card did not load");
	/* The file changes after card construction: the first paint must read
	 * the visible source, not eagerly decode it during history loading. */
	writeSvg("#E06F20");
	card.show();
	card.grab();
	auto *thumbnail = card.findChild<QLabel *>("SvgFilePreview");
	require(thumbnail && !thumbnail->pixmap().isNull(), "SVG card retained a generic file icon");
	auto centerColor = [&] {
		const QImage image = thumbnail->pixmap().toImage();
		return image.pixelColor(image.width()/2, image.height()/2);
	};
	require(centerColor() == QColor("#E06F20"), "SVG card did not draw the visible source artwork");
	writeSvg("#135BDA");
	card.grab();
	require(centerColor() == QColor("#E06F20"), "Repeated SVG paints reread the source instead of the cache");
	const int oldSize = thumbnail->width();
	card.resize(280, 360);
	card.grab();
	require(thumbnail->width() != oldSize && centerColor() == QColor("#135BDA"),
		"SVG thumbnail did not rerender for a changed display size");
	HistoryEntry copied;
	QObject::connect(&card, &PasteItem::copyRequested, &card,
		[&](HistoryEntry value, bool, bool) { copied = value; });
	card.copyData();
	require(copied == entry && entry->mimeData->urls() == QList<QUrl>{url} &&
		ClipboardContent::fingerprint(*entry->mimeData) == fingerprint &&
		qvariant_cast<QImage>(entry->mimeData->imageData()) == fileIcon,
		"SVG display replaced the original file payload or persisted identity");
	PreviewDialog preview(*entry);
	require(!preview.findChild<QPlainTextEdit *>("PreviewText"), "SVG preview fell back to its file path");
	const QString renderDirectory = qApp->arguments().value(qApp->arguments().indexOf("--render-dir")+1);
	if (qApp->arguments().contains("--render-dir")) {
		require(card.grab().save(renderDirectory+"/svg-file-card.png"), "Cannot save SVG card preview");
		preview.show();
		require(preview.grab().save(renderDirectory+"/svg-file-preview.png"), "Cannot save SVG dialog preview");
		preview.hide();
	}
	require(QFile::remove(path), "Cannot remove SVG fixture");
	PreviewDialog missing(*entry);
	auto *text = missing.findChild<QPlainTextEdit *>("PreviewText");
	require(text && text->toPlainText() == path, "Missing SVG file lost its path fallback");
	QFile invalid(path);
	require(invalid.open(QIODevice::WriteOnly), "Cannot create invalid SVG fixture");
	invalid.write("<svg invalid"); invalid.close();
	require(FilePreview::loadImage(url, 320).isNull(), "Invalid SVG created a misleading image preview");
}

void svgColorPreviews(void)
{
	QFile fixture(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()+"/fixtures/pattern-hsla.svg");
	require(fixture.open(QIODevice::ReadOnly), "Cannot open the reported SVG pattern fixture");
	const QByteArray original = fixture.readAll();
	QTemporaryDir directory;
	const QString path = directory.filePath("pattern.svg");
	auto writeSvg = [&](const QByteArray &bytes) {
		QFile file(path);
		require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "Cannot write color SVG");
	};
	writeSvg(original);
	const QUrl url = QUrl::fromLocalFile(path);
	const QImage image = FilePreview::loadImage(url, 320).convertToFormat(QImage::Format_ARGB32);
	require(image.size() == QSize(320, 320), "Reported SVG did not render at the requested size");
	require(image.pixelColor(160, 160) == QColor(Qt::white), "SVG HSLA background rendered as black");
	auto containsColor = [](const QImage &pixels, const QColor &expected) {
		int count = 0;
		for (int y = 0; y < pixels.height(); ++y) {
			const auto *row = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
			for (int x = 0; x < pixels.width(); ++x)
				if (qAbs(qRed(row[x])-expected.red()) <= 2 && qAbs(qGreen(row[x])-expected.green()) <= 2 &&
					qAbs(qBlue(row[x])-expected.blue()) <= 2 && qAlpha(row[x]) == 255) ++count;
		}
		return count > 100;
	};
	for (const QColor color : {QColor(128, 90, 213), QColor(233, 30, 99), QColor(3, 169, 244), QColor(236, 201, 75)})
		require(containsColor(image, color), "SVG lost one of the four HSLA wave colors");
	auto entry = textEntry(path);
	entry->mimeData->setUrls({url});
	entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
	const QByteArray fingerprint = entry->md5;
	PasteItem card;
	card.setAttribute(Qt::WA_DontShowOnScreen);
	card.resize(280, 360);
	require(card.setEntry(entry, true), "Reported SVG card did not load");
	card.show(); card.grab();
	auto *thumbnail = card.findChild<QLabel *>("SvgFilePreview");
	require(thumbnail && thumbnail->pixmap().toImage().pixelColor(thumbnail->pixmap().width()/2,
		thumbnail->pixmap().height()/2) == QColor(Qt::white), "SVG card still shows a black tile");
	PreviewDialog preview(*entry);
	require(!preview.findChild<QPlainTextEdit *>("PreviewText"), "Reported SVG preview fell back to text");
	if (qApp->arguments().contains("--render-dir")) {
		const QString output = qApp->arguments().value(qApp->arguments().indexOf("--render-dir")+1);
		require(card.grab().save(output+"/pattern-card.png"), "Cannot save the reported SVG card");
		preview.setAttribute(Qt::WA_DontShowOnScreen);
		preview.show();
		require(preview.grab().save(output+"/pattern-preview.png"), "Cannot save the reported SVG preview");
		preview.hide();
		require(image.save(output+"/pattern-after.png"), "Cannot save the rendered pattern");
	}
	QFile file(path);
	require(file.open(QIODevice::ReadOnly) && file.readAll() == original &&
		ClipboardContent::fingerprint(*entry->mimeData) == fingerprint,
		"SVG color compatibility changed the original file or clipboard identity");
	file.close();
	writeSvg("<svg xmlns='http://www.w3.org/2000/svg' width='12' height='4'>"
		"<style><![CDATA[.green {fill: hsl(120,100%,50%)}]]></style>"
		"<rect width='4' height='4' class='green'/>"
		"<g fill-opacity='0.5'><rect x='4' width='4' height='4' fill='hsla(0,100%,50%,0.5)'/></g>"
		"<rect x='8' width='4' height='4' style='fill: hsl(240deg 100% 50% / 25%);fill-opacity:0.5'/>"
		"</svg>");
	const QImage colors = FilePreview::loadImage(url, 120);
	require(colors.pixelColor(20, 20) == QColor(Qt::green), "SVG stylesheet HSL color failed");
	const QColor red = colors.pixelColor(60, 20), blue = colors.pixelColor(100, 20);
	require(red.red() == 255 && qAbs(red.alpha()-64) <= 1,
		"HSLA alpha did not combine with inherited fill opacity");
	require(blue.blue() == 255 && qAbs(blue.alpha()-32) <= 1,
		"Inline modern HSL alpha did not combine with explicit fill opacity");
	QImage embedded(4, 4, QImage::Format_RGB32); embedded.fill(Qt::cyan);
	require(embedded.save(directory.filePath(QString::fromUtf8("图片 file.png"))), "Cannot write relative SVG image");
	writeSvg(QString::fromUtf8("<svg xmlns='http://www.w3.org/2000/svg' xmlns:s='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='12' height='4'>"
		"<s:defs><s:rect id='tile' width='4' height='4'/></s:defs>"
		"<s:g fill='hsl(-240,100%,50%)'><s:use xlink:href='#tile'/></s:g>"
		"<s:image x='4' width='4' height='4' xlink:href='图片 file.png'/>"
		"<s:g stroke-opacity='0.5'><s:path d='M8 2h4' stroke='hsla(0.5turn 100% 50% / 0.5)' stroke-width='1'/></s:g>"
		"</svg>").toUtf8());
	const QImage references = FilePreview::loadImage(url, 120);
	require(references.pixelColor(20, 20) == QColor(Qt::green) && references.pixelColor(60, 20) == QColor(Qt::cyan),
		"HSL normalization broke SVG namespaces, use references or relative image paths");
	const QColor stroke = references.pixelColor(100, 20);
	require(stroke.green() == 255 && stroke.blue() == 255 && qAbs(stroke.alpha()-64) <= 1,
		"Transparent HSL stroke lost its color or combined opacity");
}

void cardThumbnailCache(void)
{
	class CountingImage final : public QMimeData
	{
	public:
		mutable int reads = 0;
	protected:
		QVariant retrieveData(const QString &type, QMetaType preferred) const override
		{
			if (type == "application/x-qt-image") ++reads;
			return QMimeData::retrieveData(type, preferred);
		}
	};
	QImage pixels(640, 640, QImage::Format_RGB32);
	pixels.fill(Qt::blue);
	auto entry = HistoryEntry::create();
	auto *source = new CountingImage;
	entry->mimeData.reset(source);
	source->setImageData(pixels);
	QWidget parent;
	PixmapFrame first(entry, &parent);
	first.resize(524, 554); // 512 x 512 usable pixels at 1x.
	QResizeEvent resize(first.size(), QSize());
	QCoreApplication::sendEvent(&first, &resize);
	require(source->reads == 0, "Offscreen image layout decoded a thumbnail");
	auto center = [](PixmapFrame &frame) {
		const QImage image = frame.grab().toImage();
		return image.pixelColor(image.width()/2, image.height()/2);
	};
	require(center(first) == Qt::blue && source->reads == 1, "First paint did not load the thumbnail");
	require(center(first) == Qt::blue && source->reads == 1, "Repeated paint decoded the image again");

	/* Keep every frame alive while their combined display pixels exceed
	 * the cache budget. The earliest frame must redraw from its entry. */
	for (int i = 0; i < 18; ++i) {
		auto *frame = new PixmapFrame(entry, &parent);
		frame->resize(first.size());
		require(center(*frame) == Qt::blue, "Thumbnail disappeared while browsing");
	}
	const int before = source->reads;
	require(center(first) == Qt::blue && source->reads == before+1,
		"Old cards pinned their thumbnails after exceeding the cache budget");

	/* The storage completion replaces the MIME object, including while
	 * a card is offscreen. A resize must use that new encoded payload. */
	entry->mimeData = ClipboardData::withStoredImage(source, png(pixels), pixels.format());
	first.resize(220, 180);
	require(center(first) == Qt::blue && ClipboardData::imageSize(entry->mimeData.get()) == pixels.size(),
		"Regenerating a thumbnail lost the encoded original or its size");
}

void deferredThumbnails(void)
{
	QImage pixels(360, 240, QImage::Format_RGB32);
	pixels.fill(Qt::blue);
	int reads = 0, requests = 0;
	QSharedPointer<QPromise<QImage>> pending;
	ClipboardData::ImageSource source;
	source.size = pixels.size();
	source.read = [&] { ++reads; return QByteArray(); };
	source.preview = [&] {
		++requests;
		pending = QSharedPointer<QPromise<QImage>>::create();
		pending->start();
		return pending->future();
	};
	auto entry = HistoryEntry::create();
	QMimeData empty;
	entry->mimeData = ClipboardData::withImageSource(&empty, source);
	require(!ClipboardData::clipboardSnapshot(entry->mimeData.get()) && reads == 1,
		"A failed original read yielded an empty clipboard payload");
	PixmapFrame frame(entry);
	frame.setAttribute(Qt::WA_DontShowOnScreen);
	frame.resize(280, 230);
	frame.show();
	frame.grab();
	frame.grab();
	require(requests == 1 && reads == 1, "Repainting blocked on the original or queued duplicate reads");
	frame.hide();
	require(pending->isCanceled(), "A hidden thumbnail kept a decode queued");
	pending->finish();
	frame.show();
	frame.grab();
	require(requests == 2, "Showing the card did not retry its canceled thumbnail");
	pending->addResult(pixels);
	pending->finish();
	waitUntil([&] { return frame.findChild<QFutureWatcherBase *>() == nullptr; });
	const auto image = frame.grab().toImage();
	require(image.pixelColor(image.width()/2, image.height()/2) == Qt::blue &&
		requests == 2 && reads == 1, "Completed thumbnail was lost or read synchronously");
}

void mixedImageCopies(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath("temporary picture.png");
	QImage filePixels(8, 6, QImage::Format_RGB32); filePixels.fill(Qt::red);
	require(filePixels.save(path), "Cannot prepare mixed image source");
	QImage supplied(96, 64, QImage::Format_RGB32); supplied.fill(Qt::blue);
	auto entry = textEntry("");
	entry->mimeData->setUrls({QUrl::fromLocalFile(path)});
	entry->mimeData->setImageData(supplied);
	entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
	PasteItem fresh;
	require(fresh.setEntry(entry) && fresh.findChild<QWidget *>("PasteItemFrame")->property("contentKind").toString() == "image",
		"Fresh mixed clipboard pixels were displayed as a file");
	require(fresh.text().contains(QUrl::fromLocalFile(path).toString()), "Image presentation lost its searchable file reference");
	entry->mimeData = ClipboardData::withStoredImage(entry->mimeData.get(), png(supplied), supplied.format());
	MemoryRepository repository;
	HistoryService history(repository);
	QWidget window;
	HistoryView view(history, &window);
	history.load(); repository.finishLoad({entry});
	auto *list = view.findChild<QListWidget *>();
	auto *card = qobject_cast<PasteItem *>(list->itemWidget(list->item(0)));
	require(card && card->findChild<QWidget *>("PasteItemFrame")->property("contentKind").toString() == "image",
		"Reloaded mixed clipboard pixels were displayed as a file");
	HistoryEntry copied;
	QObject::connect(&view, &HistoryView::copyRequested, &view,
		[&](HistoryEntry value, bool, bool) { copied = value; });
	card->copyData();
	require(copied == entry && entry->mimeData->urls() == QList<QUrl>{QUrl::fromLocalFile(path)} &&
		qvariant_cast<QImage>(entry->mimeData->imageData()) == supplied,
		"Image presentation changed the original mixed clipboard payload");
	auto checkPreview = [&] {
		PreviewDialog dialog(*entry);
		require(!dialog.findChild<QPlainTextEdit *>("PreviewText"), "Supplied pixels fell back to the file path");
		bool dimensions = false;
		for (const QLabel *label : dialog.findChildren<QLabel *>("PreviewMeta"))
			dimensions |= label->text() == "96 × 64 px";
		require(dimensions, "Preview read the accompanying file instead of supplied pixels");
	};
	checkPreview();
	require(QFile::remove(path), "Cannot remove temporary mixed image source");
	checkPreview();
	PasteItem missing;
	require(missing.setEntry(entry, true) && missing.findChild<QWidget *>("PasteItemFrame")->property("contentKind").toString() == "image",
		"Missing file concealed persisted clipboard pixels");
	auto files = cloneEntry(*entry);
	files->mimeData->setUrls({QUrl::fromLocalFile(path), QUrl::fromLocalFile(directory.path())});
	PasteItem collection;
	require(collection.setEntry(files) && collection.findChild<QWidget *>("PasteItemFrame")->property("contentKind").toString() == "file",
		"A single supplied bitmap concealed a multiple-file copy");
	auto unavailable = textEntry("");
	unavailable->mimeData->setUrls({QUrl::fromLocalFile(path)});
	unavailable->mimeData->setImageData(QImage());
	PasteItem fallback;
	require(fallback.setEntry(unavailable) && fallback.findChild<QWidget *>("PasteItemFrame")->property("contentKind").toString() == "file",
		"Unavailable clipboard pixels discarded their path fallback");
}

void sourceIconPresentation(void)
{
	QImage tight(64, 32, QImage::Format_ARGB32_Premultiplied);
	tight.fill(Qt::green);
	QImage padded(128, 128, QImage::Format_ARGB32_Premultiplied);
	padded.fill(Qt::transparent);
	{
		QPainter painter(&padded);
		painter.drawImage(20, 70, tight); // Deliberately asymmetric source padding.
	}
	auto bounds = [](const QPixmap &pixmap) {
		const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
		QRect result;
		for (int y = 0; y < image.height(); ++y) {
			const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
			for (int x = 0; x < image.width(); ++x)
				if (qAlpha(line[x]) >= 128) result |= QRect(x, y, 1, 1);
		}
		return result;
	};
	for (int logicalSize : {20, 24}) for (qreal ratio : {1.0, 1.25, 2.0, 3.0}) {
		const QPixmap first = SourceIconView::pixmap(tight, logicalSize, ratio);
		const QPixmap second = SourceIconView::pixmap(padded, logicalSize, ratio);
		const int pixels = qRound(logicalSize*ratio);
		require(first.size() == QSize(pixels, pixels) && second.size() == first.size() &&
			first.devicePixelRatio() == ratio && second.devicePixelRatio() == ratio,
			"Source icon canvas or HiDPI scale differs between platforms");
		const QRect visible = bounds(first);
		require(visible == bounds(second), "Transparent padding changed the visible icon size or center");
		if (qAbs(visible.width()-2*visible.height()) > 1 ||
			qAbs(visible.center().x()-(pixels-1)/2) > 1 || qAbs(visible.center().y()-(pixels-1)/2) > 1)
			qWarning() << "Icon bounds" << logicalSize << ratio << pixels << visible;
		require(qAbs(visible.width()-2*visible.height()) <= 1 &&
			qAbs(visible.center().x()-(pixels-1)/2) <= 1 &&
			qAbs(visible.center().y()-(pixels-1)/2) <= 1,
			"Source icon artwork was distorted or not centered");
	}
	QImage transparent(64, 64, QImage::Format_ARGB32); transparent.fill(Qt::transparent);
	require(SourceIconView::pixmap(transparent, 20, 2).isNull(), "Empty icon created visible artwork");
	/* PNG transfer can discard DPR metadata; it must not affect geometry. */
	padded.setDevicePixelRatio(2);
	require(bounds(SourceIconView::pixmap(tight, 20, 2)) == bounds(SourceIconView::pixmap(padded, 20, 2)),
		"Source DPR metadata changed the rendered icon size");
}

void sourceIconDownsampling(void)
{
	/* Detail above the display's pixel frequency must average into gray,
	 * rather than alias into black/white speckles when the icon shrinks. */
	QImage detail(128, 128, QImage::Format_ARGB32_Premultiplied);
	for (int y = 0; y < detail.height(); ++y) {
		auto *row = reinterpret_cast<QRgb *>(detail.scanLine(y));
		for (int x = 0; x < detail.width(); ++x)
			row[x] = (x+y)%2 ? qRgb(255, 255, 255) : qRgb(0, 0, 0);
	}
	for (int size : {20, 24}) for (qreal ratio : {1.0, 1.25, 1.5, 2.0, 3.0}) {
		const QImage rendered = SourceIconView::pixmap(detail, size, ratio).toImage().convertToFormat(QImage::Format_ARGB32);
		const int pixels = qRound(size*ratio);
		require(rendered.size() == QSize(pixels, pixels), "Fine-detail source icon failed to render at its display size");
		const int margin = qCeil(rendered.width()*0.2);
		for (int y = margin; y < rendered.height()-margin; ++y) {
			const auto *row = reinterpret_cast<const QRgb *>(rendered.constScanLine(y));
			for (int x = margin; x < rendered.width()-margin; ++x)
				require(qRed(row[x]) >= 112 && qRed(row[x]) <= 144 && qAlpha(row[x]) == 255,
					"Source icon minification aliased fine detail instead of averaging its pixels");
		}
	}
}

void legacySourcePlaceholder(void)
{
	const QPixmap legacy = QPixmap(":/resources/ubuntu.png")
		.scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	require(!legacy.isNull(), "Legacy Linux placeholder fixture missing");
	const QImage stored = QImage::fromData(png(legacy.toImage()));
	Barnner banner;
	QPixmap unknown;
	banner.setIcon(unknown);
	const QImage neutral = banner.icon().toImage();
	QPixmap restored = QPixmap::fromImage(stored);
	banner.setIcon(restored);
	require(banner.icon().toImage() == neutral, "Persisted Linux placeholder did not use the shared unknown icon");
	bool unavailable = false;
	for (const QLabel *label : banner.findChildren<QLabel *>())
		unavailable |= label->toolTip() == QObject::tr("Source unavailable");
	require(unavailable, "Legacy placeholder was still identified as a real source");
	QImage native = stored.convertToFormat(QImage::Format_ARGB32);
	native.setPixelColor(native.width()/2, native.height()/2, Qt::green);
	QPixmap real = QPixmap::fromImage(native);
	banner.setIcon(real);
	require(banner.icon().toImage() == real.toImage(), "A different real application icon was replaced");
	auto entry = textEntry("Unknown source preview");
	auto previewIcon = [](PreviewDialog &dialog) {
		QWidget *header = dialog.findChild<QLabel *>("PreviewTitle")->parentWidget();
		for (const QLabel *label : header->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly))
			if (label->objectName().isEmpty()) return label->pixmap().toImage();
		return QImage();
	};
	PreviewDialog empty(*entry);
	const QImage expected = previewIcon(empty);
	require(!expected.isNull(), "Unknown source preview icon missing");
	entry->icon = stored;
	PreviewDialog old(*entry);
	require(previewIcon(old) == expected, "Preview still displayed the legacy Linux logo");
	entry->icon = native;
	PreviewDialog known(*entry);
	require(previewIcon(known) != expected, "Preview replaced a real source icon");
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	if (app.arguments().contains("--scroll-only"))
		return runTest("release velocity controls bounded inertia and stopping cancels momentum", dragReleaseInertia);
	if (app.arguments().contains("--scroll-navigation-only")) {
		int failures = runTest("keyboard navigation interrupts touchpad scrolling", interruptedScrollNavigation);
		failures += runTest("elastic scrolling follows viewport layout changes", elasticViewportRelayout);
		return failures ? 1 : 0;
	}
	if (app.arguments().contains("--sync-selection-only"))
		return runTest("sync replacement preserves selected content and input focus", syncedReplacementSelection);
	if (app.arguments().contains("--browsing-only"))
		return runTest("pointer browsing survives restored card focus", pointerBrowsingKeepsPosition);
	if (app.arguments().contains("--icons-only")) {
		int failures = runTest("source icons retain size and bounds", sourceIconPresentation);
		failures += runTest("source icon minification filters fine detail", sourceIconDownsampling);
		failures += runTest("legacy Linux placeholders use the shared unknown source icon", legacySourcePlaceholder);
		return failures ? 1 : 0;
	}
	if (app.arguments().contains("--svg-only")) {
		int failures = runTest("SVG files render lazily and preserve file copy identity", svgFilePreviews);
		failures += runTest("SVG HSL colors retain wave artwork and transparency", svgColorPreviews);
		return failures ? 1 : 0;
	}
	int failures = runTest("history view commands, filtering and ownership", viewCommands);
	failures += runTest("large histories mount only visible cards and navigation targets", virtualHistoryCards);
	failures += runTest("pointer direction, cancellation and immediate undo", pointerCommands);
	failures += runTest("favorite stars, filters, selection and quick paste", favoritesFilter);
	failures += runTest("text-only undo hover reverses without moving the footer", undoButtonHover);
	failures += runTest("history tabs follow selection across reversal and hiding", historyTabSelection);
	failures += runTest("synced items preserve selection and search", syncedSelection);
	failures += runTest("sync replacement preserves selected content and input focus", syncedReplacementSelection);
	failures += runTest("search Tab advances the selected result and cycles", searchNavigation);
	failures += runTest("search Tab keeps the card row in place", searchNavigationGeometry);
	failures += runTest("pointer browsing survives restored card focus", pointerBrowsingKeepsPosition);
	failures += runTest("keyboard navigation interrupts touchpad scrolling", interruptedScrollNavigation);
	failures += runTest("elastic scrolling follows viewport layout changes", elasticViewportRelayout);
	failures += runTest("release velocity controls bounded inertia and stopping cancels momentum", dragReleaseInertia);
	failures += runTest("type-to-search focuses before input method composition", searchInputMethod);
	failures += runTest("Space previews selection across panel focus and preserves search input", previewKeyboardRouting);
	failures += runTest("search composition keeps candidate keys", composingSearchCommands);
	failures += runTest("search filtering preserves uninterrupted input focus", searchKeepsInputFocus);
	failures += runTest("image files preview on demand and retain missing paths", imageFilePreviews);
	failures += runTest("SVG files render lazily and preserve file copy identity", svgFilePreviews);
	failures += runTest("SVG HSL colors retain wave artwork and transparency", svgColorPreviews);
	failures += runTest("card thumbnails decode on paint and expire while browsing", cardThumbnailCache);
	failures += runTest("deferred thumbnails cancel on hide and repaint on completion", deferredThumbnails);
	failures += runTest("mixed image copies retain pixels independently of file paths", mixedImageCopies);
	failures += runTest("empty search animates once without stealing focus", emptySearchReveal);
	failures += runTest("empty clipboard reveals once on first opening", emptyClipboardReveal);
	failures += runTest("empty favorites open a starred folder", emptyFavoritesReveal);
	failures += runTest("jade search matches in plain and formatted text", searchHighlights);
	failures += runTest("bounded card excerpts retain complete search, copy and preview", longTextCards);
	failures += runTest("source icons keep uniform visible bounds on HiDPI screens", sourceIconPresentation);
	failures += runTest("source icon minification filters fine detail", sourceIconDownsampling);
	failures += runTest("legacy Linux placeholders use the shared unknown source icon", legacySourcePlaceholder);
	return failures ? 1 : 0;
}
