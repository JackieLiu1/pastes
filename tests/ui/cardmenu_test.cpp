#include "tests/core/entryfixtures.h"
#include "ui/cards/cardmenu.h"
#include "ui/cards/pasteitem.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>

namespace {

void flatHighlight(void)
{
	for (bool dark : {false, true}) {
		qApp->setProperty("pastesDark", dark);
		QWidget window;
		QFile theme(dark ? ":/resources/theme-dark.qss" : ":/resources/theme-light.qss");
		require(theme.open(QFile::ReadOnly), "Missing theme");
		window.setStyleSheet(QString::fromUtf8(theme.readAll()));
		CardMenu menu(&window);
		auto *preview = menu.addItem(CardMenu::Preview, "Preview");
		menu.addSeparator();
		auto *remove = menu.addItem(CardMenu::Delete, "Delete");
		menu.popup(QPoint(40, 40));
		for (auto *action : {preview, remove}) {
			const QRect row = menu.actionGeometry(action);
			require(row.height() >= 36 && menu.actionAt(row.center()) == action,
				"Menu row lost its hit area");
			const QPoint point = row.center();
			QMouseEvent move(QEvent::MouseMove, point, menu.mapToGlobal(point),
				Qt::NoButton, Qt::NoButton, Qt::NoModifier);
			QCoreApplication::sendEvent(&menu, &move);
			require(menu.activeAction() == action, "Hover selected the wrong menu row");
			const QColor fill = action == preview ? QColor(dark ? "#22453C" : "#DCF4E9")
							      : QColor(dark ? "#4F312B" : "#FDEAE2");
			QImage image;
			waitUntil([&] {
				image = menu.grab(row).toImage().convertToFormat(QImage::Format_RGB32);
				return !image.isNull() &&
					image.pixelColor(image.width()*3/4, image.height()/2) == fill;
			});
			/* The blank half beside the label must be flat all the way
			 * up to the inset strokes, in both axes and at any scale. */
			const int margin = qCeil(3*image.devicePixelRatio());
			for (int y = margin; y < image.height()-margin; ++y) {
				const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
				for (int x = image.width()*3/5; x < image.width()*9/10; ++x)
					require(line[x] == fill.rgb(), "Card menu gained a gradient or raised center");
			}
			require(image.pixelColor(image.width()*3/4, 0) != fill &&
				image.pixelColor(image.width()*3/4, image.height()-1) != fill &&
				image.pixelColor(0, image.height()/2) != fill &&
				image.pixelColor(image.width()-1, image.height()/2) != fill,
				"Menu highlight lost an edge");
		}
	}
}

void cardCommands(void)
{
	QWidget window;
	PasteItem card(&window);
	const auto original = textEntry("copy me");
	require(card.setEntry(original), "Could not bind menu fixture");
	window.show();
	int copies = 0, pasted = 0, previews = 0, removed = 0;
	QObject::connect(&card, &PasteItem::copyRequested, [&](HistoryEntry entry, bool plain, bool paste) {
		if (entry == original) copies += plain ? 2 : 1;
		if (paste) ++pasted;
	});
	QObject::connect(&card, &PasteItem::previewRequested, [&] { ++previews; });
	QObject::connect(&card, &PasteItem::deleteRequested, [&] { ++removed; });
	const auto open = [&](Qt::Key key, Qt::KeyboardModifiers modifiers = Qt::NoModifier,
			      bool rebind = false) {
		const QPoint edge = window.screen()->availableGeometry().bottomRight()-QPoint(1, 1);
		bool visible = false, modifiedSpaceIgnored = false, dismissed = false;
		QObject tracking;
		QTimer::singleShot(0, &tracking, [&] {
			auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
			if (!menu) return;
			visible = window.screen()->availableGeometry().contains(menu->geometry());
			menu->setActiveAction(menu->actions().first());
			QKeyEvent chord(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
			QCoreApplication::sendEvent(menu, &chord);
			modifiedSpaceIgnored = menu->isVisible() && !chord.isAccepted();
			if (rebind) card.setEntry(textEntry("replacement"));
			if (key == Qt::Key_Return) {
				QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
				QCoreApplication::sendEvent(menu, &down);
			}
			QKeyEvent press(QEvent::KeyPress, key, modifiers);
			QCoreApplication::sendEvent(menu, &press);
			dismissed = !menu->isVisible();
			if (!dismissed) menu->close();
		});
		QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(10, 10), edge);
		QCoreApplication::sendEvent(&card, &event);
		require(visible && modifiedSpaceIgnored, "Card menu clipped or consumed modified Space");
		require(dismissed, "Menu stayed open after a shortcut or Escape");
	};
	open(Qt::Key_Escape);
	require(!copies && !previews && !removed, "Escape ran a card command");
	open(Qt::Key_C, Qt::ControlModifier);
	require(copies == 1 && !pasted, "Copy shortcut pasted or missed the source");
	open(Qt::Key_Return);
	require(copies == 3 && !pasted, "Down and Return did not copy plain text");
	open(Qt::Key_Space);
	open(Qt::Key_Delete);
	require(previews == 1 && removed == 1, "Preview or delete shortcut missed or repeated");
	open(Qt::Key_Delete, Qt::NoModifier, true);
	require(removed == 1, "Menu deleted a replacement entry");
}

}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	int failures = runTest("flat card menu highlights in both themes", flatHighlight);
	failures += runTest("card menu shortcuts, cancellation and source identity", cardCommands);
	return failures ? 1 : 0;
}
