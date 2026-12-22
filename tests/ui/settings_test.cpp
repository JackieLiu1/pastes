#include "tests/support/testsupport.h"
#include "ui/dialogs/settingsdialog.h"
#include "ui/dialogs/settingsswitch.h"
#include "ui/dialogs/shortcutrow.h"
#include "ui/dialogs/syncactionbutton.h"
#include "ui/dialogs/themepicker.h"
#include "ui/dialogs/syncsettingspage.h"
#include "application/syncservice.h"
#include <QApplication>
#include <QFile>
#include <QDir>
#include <QFrame>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTranslator>

namespace {

void shortcutKeycaps(void)
{
	SettingsDialog dialog("Shift+Cmd+V");
	auto *tabs = dialog.findChild<QTabWidget *>("SettingsTabs");
	tabs->setCurrentIndex(1);
	tabs->setFixedHeight(240);
	dialog.show();
	const auto rows = tabs->currentWidget()->findChildren<ShortcutRow *>();
	require(rows.size() == 4, "Missing shortcut rows");
	auto keys = [](ShortcutRow *row) {
		QStringList result;
		for (auto *cap : row->findChildren<QLabel *>("SettingsKey"))
			result.append(cap->text());
		return result;
	};
	auto *open = rows.first();
	require(keys(open) == QStringList{"Shift", "Cmd", "V"} &&
		open->findChildren<QLabel *>("SettingsKeySeparator").size() == 2,
		"Primary shortcut was not split into individual keys");
	auto *mouse = rows[1]->findChild<QLabel *>("SettingsMouse");
	require(keys(rows[1]) == QStringList{QObject::tr("Enter")} &&
		mouse && mouse->text() == QObject::tr("Double-click"),
		"Double-click must remain separate from the Enter key");
	require(keys(rows[2]) == QStringList{"Space"}, "Preview keycap missing");
	const QString native = QKeySequence("Ctrl+F").toString(QKeySequence::NativeText);
	const QString modifier = native == QStringLiteral("\u2318F") ? "Cmd" : "Ctrl";
	require(keys(rows[3]) == QStringList{modifier, "F"},
		"Search keycaps do not match the native shortcut");
	require(rows.last()->visibleRegion().contains(rows.last()->rect().center()),
		"Last shortcut is outside the short settings page");

	auto *hover = open->findChild<QVariantAnimation *>();
	require(hover && hover->duration() == 145, "Missing shared shortcut hover");
	auto checkKeys = [&](const QColor &fill) {
		for (auto *cap : open->findChildren<QLabel *>("SettingsKey")) {
			require(cap->height() == 26 && cap->width() >= 27, "Shortcut keycap is clipped");
			const QImage image = cap->grab().toImage().convertToFormat(QImage::Format_RGB32);
			const qreal scale = image.devicePixelRatio();
			/* Sample the clear strips above and to the left of the icon and text. */
			for (int y = 3; y < 21; ++y) {
				const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(qFloor(y*scale)));
				const int end = y == 3 ? cap->width()-7 : 6;
				for (int x = y == 3 ? 7 : 4; x < end; ++x)
					require(line[qFloor(x*scale)] == fill.rgb(), "Keycap fill is not flat or out of sync");
			}
		}
	};
	for (bool dark : {false, true}) {
		qApp->setProperty("pastesDark", dark);
		QEvent leave(QEvent::Leave);
		QCoreApplication::sendEvent(open, &leave);
		hover->setCurrentTime(0);
		checkKeys(QColor(dark ? "#203D34" : "#E5F5EC"));
		const QPoint point(10, 10);
		QEnterEvent enter(point, open->mapTo(&dialog, point), open->mapToGlobal(point));
		QCoreApplication::sendEvent(open, &enter);
		require(hover->direction() == QAbstractAnimation::Forward, "Row hover did not reach its keys");
		hover->setCurrentTime(hover->duration());
		checkKeys(QColor(dark ? "#245244" : "#CFF0DF"));
	}
	qApp->setProperty("pastesDark", false);
	tabs->setCurrentIndex(0);
	require(hover->state() == QAbstractAnimation::Stopped && hover->currentTime() == 0,
		"Hidden shortcut retained its hover");
	dialog.setPrimaryShortcut("Win+V");
	require(keys(open) == QStringList{"Win", "V"}, "Windows or Linux shortcut retained stale modifiers");
	dialog.setPrimaryShortcut("Ctrl+Shift+V");
	require(keys(open) == QStringList{"Ctrl", "Shift", "V"}, "Fallback shortcut did not update");
	dialog.setPrimaryShortcut(QObject::tr("Tray icon"));
	require(keys(open).isEmpty() && open->findChildren<QLabel *>("SettingsKeySeparator").isEmpty() &&
		open->findChildren<QLabel *>().last()->text() == QObject::tr("Tray icon"),
		"Tray fallback appeared as a keyboard shortcut");
}

void themeSelection(void)
{
	QSettings preferences;
	preferences.setValue("theme", "light");
	SettingsDialog dialog("Shift+Cmd+V");
	auto *picker = dialog.findChild<ThemePicker *>();
	require(picker, "Missing theme picker");
	auto *choices = picker->findChild<QButtonGroup *>();
	auto *slide = picker->findChild<QVariantAnimation *>();
	require(choices && choices->exclusive() && choices->buttons().size() == 2 && slide,
		"Theme choices lost their shared selection or slide");
	auto *light = choices->button(0), *dark = choices->button(1);
	require(light && dark && light->isChecked() && !dark->isChecked(), "Wrong initial theme");
	QStringList changes;
	auto apply = [&](const QString &theme) {
		QFile file(":/resources/theme-"+theme+".qss");
		require(file.open(QIODevice::ReadOnly), "Theme missing");
		qApp->setProperty("pastesDark", theme == "dark");
		dialog.setStyleSheet(QString::fromUtf8(file.readAll()));
	};
	apply("light");
	QObject::connect(&dialog, &SettingsDialog::themeChanged, &dialog, [&](const QString &theme) {
		changes.append(theme);
		apply(theme);
	});
	dialog.show();
	const QRect left = light->geometry(), right = dark->geometry();
	require(left.size() == right.size() && left.right()+1 == right.left() &&
		left.height() == 30 && left.width() >= 78, "Theme choices have unequal hit areas");
	const auto checkFace = [&](const QRect &face, const QColor &color) {
		const QImage image = picker->grab().toImage().convertToFormat(QImage::Format_RGB32);
		const qreal scale = image.devicePixelRatio();
		/* Check a vertical strip beside the icon and the strip above the label. */
		for (int y = 4; y < face.height()-4; ++y) {
			const int line = qRound((face.top()+y)*scale);
			const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(line));
			const int end = y < 6 ? face.width()-12 : 9;
			for (int x = y < 6 ? 12 : 7; x < end; ++x) {
				require(pixels[qRound((face.left()+x)*scale)] == color.rgb(),
					"Theme slider gained a gradient or raised center");
			}
		}
	};
	checkFace(left, QColor("#D1F0E0"));
	light->click();
	require(changes.isEmpty(), "Re-selecting the active theme reloaded it");
	dark->click();
	require(dark->isChecked() && changes == QStringList{"dark"} &&
		preferences.value("theme") == "dark", "Dark theme was not saved and applied once");
	const bool animated = picker->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0;
	if (animated) {
		require(slide->state() == QAbstractAnimation::Running && slide->duration() == 205,
			"Switching the style sheet interrupted the theme slide");
		slide->setCurrentTime(50);
		const qreal position = slide->currentValue().toReal();
		light->click();
		require(position > 0 && position < 1 && slide->startValue().toReal() == position,
			"Reversing a theme slide jumped to an endpoint");
		dark->click();
		slide->setCurrentTime(slide->duration());
	}
	checkFace(right, QColor("#20493D"));
	require(light->geometry() == left && dark->geometry() == right, "Theme change moved a button");
	SettingsDialog reopened("Shift+Cmd+V");
	auto *restored = reopened.findChild<ThemePicker *>();
	require(restored && restored->findChild<QButtonGroup *>()->checkedId() == 1,
		"Reopening settings lost the saved selection");
	QKeyEvent arrow(QEvent::KeyPress, Qt::Key_Left, Qt::NoModifier);
	QCoreApplication::sendEvent(dark, &arrow);
	require(light->isChecked() && changes.last() == "light" && preferences.value("theme") == "light",
		"Left arrow did not switch back to light");
	auto *tabs = dialog.findChild<QTabWidget *>();
	tabs->setCurrentIndex(1);
	require(slide->state() == QAbstractAnimation::Stopped, "Hidden theme picker kept moving");
	tabs->setCurrentIndex(0);
	checkFace(left, QColor("#D1F0E0"));
	const auto count = changes.size();
	picker->setDark(true);
	picker->setDark(false);
	require(changes.size() == count && slide->state() == QAbstractAnimation::Stopped,
		"Restoring the active theme retried the settings write");
}

void pointer(QWidget *control, QEvent::Type type, int x, int y = 14)
{
	const QPoint point(x, y);
	QMouseEvent event(type, point, control->mapToGlobal(point),
		type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
	QCoreApplication::sendEvent(control, &event);
}

void switchGestures(void)
{
	SettingsDialog dialog("Shift+Cmd+V");
	auto *pause = dialog.findChild<SettingsSwitch *>("PauseRecordingSwitch");
	auto *hints = dialog.findChild<SettingsSwitch *>("KeyboardHintsSwitch");
	auto *startup = dialog.findChild<SettingsSwitch *>("StartupSwitch");
	require(pause && hints && startup && !pause->isChecked() && hints->isChecked(),
		"Missing settings switches or unexpected defaults");
	dialog.show();
	int changes = 0;
	bool recording = true;
	QObject::connect(&dialog, &SettingsDialog::recordingChanged, [&](bool enabled) {
		++changes;
		recording = enabled;
	});
	auto press = QEvent::MouseButtonPress, move = QEvent::MouseMove, release = QEvent::MouseButtonRelease;
	pointer(pause, press, 13);
	pointer(pause, move, 32);
	require(!pause->isChecked() && !changes && !QSettings().contains("pauseRecording"),
		"Dragging wrote a setting before release");
	pointer(pause, move, 14);
	pointer(pause, release, 14);
	pointer(pause, press, 13);
	pointer(pause, release, 33, 62);
	require(!pause->isDown() && !changes, "Returning or dropping outside toggled recording");
	pointer(pause, press, 13);
	pointer(pause, move, 31);
	QEvent cancel(QEvent::UngrabMouse);
	QCoreApplication::sendEvent(pause, &cancel);
	pointer(pause, release, 31);
	require(!pause->isDown() && !changes, "Interrupted drag committed a change");
	pointer(pause, press, 13);
	pointer(pause, release, 28);
	require(changes == 1 && !recording && QSettings().value("pauseRecording").toBool(),
		"A quick drag missed the final position or toggled twice");
	pointer(pause, press, 33);
	pointer(pause, move, 16);
	pointer(pause, release, 16);
	require(changes == 2 && recording && !QSettings().value("pauseRecording").toBool(),
		"Dragging back did not resume recording");
	pointer(hints, press, 20);
	pointer(hints, release, 21);
	require(!hints->isChecked() && !QSettings().value("showKeyboardHints").toBool(),
		"A click with slight movement missed the setting");
	for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
		QKeyEvent space(type, Qt::Key_Space, Qt::NoModifier);
		QCoreApplication::sendEvent(hints, &space);
	}
	require(hints->isChecked() && QSettings().value("showKeyboardHints").toBool(),
		"Space no longer operates the switch");
}

void switchAppearance(void)
{
	SettingsSwitch control("Example", false, nullptr);
	auto *motion = control.findChild<QVariantAnimation *>();
	require(motion && control.size() == QSize(46, 28), "Switch lost its size or animation");
	int changes = 0;
	QObject::connect(&control, &QAbstractButton::toggled, [&] { ++changes; });
	control.show();
	for (bool dark : {false, true}) {
		qApp->setProperty("pastesDark", dark);
		const QColor knob(dark ? "#F7FCFA" : "#FFFFFF");
		const QColor on(dark ? "#76C5AA" : "#237B68");
		auto sample = [&](int x, int y) {
			const QImage image = control.grab().toImage();
			return image.pixelColor(qRound(x*image.devicePixelRatio()), qRound(y*image.devicePixelRatio()));
		};
		pointer(&control, QEvent::MouseButtonPress, 13);
		motion->setCurrentTime(motion->duration());
		require(sample(24, 14) == knob, "Press did not extend the thumb");
		pointer(&control, QEvent::MouseMove, 23);
		require(sample(8, 14) != knob && sample(23, 14) == knob && sample(37, 14) != knob,
			"Thumb did not follow the pointer");
		pointer(&control, QEvent::MouseButtonRelease, 33);
		const auto state = motion->state();
		control.restoreChecked(true);
		require(control.isChecked() && motion->state() == state, "System confirmation interrupted the slide");
		motion->setCurrentTime(motion->duration());
		require(sample(33, 8) == knob && sample(32, 16) != knob, "Missing check mark");
		const QImage track = control.grab().toImage().convertToFormat(QImage::Format_RGB32);
		const qreal ratio = track.devicePixelRatio();
		for (int y = qCeil(6*ratio); y < qFloor(22*ratio); ++y) {
			const auto *row = reinterpret_cast<const QRgb *>(track.constScanLine(y));
			for (int x = qCeil(12*ratio); x < qFloor(21*ratio); ++x)
				require(row[x] == on.rgb(), "Switch track gained a gradient or raised center");
		}
		control.restoreChecked(false);
		require(!control.isChecked() && sample(13, 14) == knob && sample(33, 14) != knob,
			"Rejected setting left the thumb on the wrong side");
	}
	require(changes == 2, "Restoring a system value wrote the setting again");
	qApp->setProperty("pastesDark", false);
}

}

class FakeSync final : public SyncService
{
public:
	SyncSettings settings(void) const override { return config; }
	bool save(const SyncSettings &value, const QString &secret, QString *error) override
	{
		if (rejectSave) { *error = "Save failed"; return false; }
		config = value; password = secret; ++saves; return true;
	}
	void synchronize(void) override { ++runs; running = config.enabled; emit statusChanged(); }
	void testConnection(void) override { ++probes; running = true; emit statusChanged(); }
	bool busy(void) const override { return running; }
	QString status(void) const override { return QCoreApplication::translate("WebDavSync", "Ready to sync."); }
	QDateTime lastSuccess(void) const override { return {}; }
	SyncSettings config;
	QString password;
	int saves = 0, runs = 0, probes = 0;
	bool running = false, rejectSave = false;
};

static void syncFields(void)
{
	FakeSync sync;
	SyncSettingsPage page(sync);
	auto *folder = page.findChild<QLineEdit *>("SyncAddress");
	auto *account = page.findChild<QLineEdit *>("SyncUsername");
	auto *password = page.findChild<QLineEdit *>("SyncPassword");
	require(folder && account && password, "Missing connection fields");
	/* Keep the sample area clear of placeholder glyphs. */
	folder->setPlaceholderText({});
	password->setPlaceholderText({});
	for (bool dark : {false, true}) {
		QFile style(dark ? ":/resources/theme-dark.qss" : ":/resources/theme-light.qss");
		require(style.open(QIODevice::ReadOnly), "Missing settings theme");
		qApp->setProperty("pastesDark", dark);
		page.setStyleSheet(QString::fromUtf8(style.readAll()));
		page.resize(dark ? 510 : 590, 420);
		page.show();
		page.activateWindow();
		folder->setFocus();
		waitUntil([&] { return folder->hasFocus(); });
		const QRgb jade = QColor(dark ? "#76C5AA" : "#237B68").rgb();
		const QRgb fill = QColor(dark ? "#202321" : "#FFFFFF").rgb();
		for (auto *edit : {folder, account, password}) {
			auto *card = edit->parentWidget();
			const QRect bounds = edit->geometry();
			const QPoint icon(17, bounds.height()/2);
			require(edit->hasFocus() && edit->height() >= 32 &&
				card->childAt(edit->mapToParent(icon)) == edit &&
				edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center().x() > 25,
				"An icon intercepted a click, tab or input method cursor");
			QImage image;
			waitUntil([&] {
				image = card->grab(bounds).toImage().convertToFormat(QImage::Format_RGB32);
				const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(0));
				return row[image.width()/2] == jade;
			});
			const auto labels = card->findChildren<QLabel *>("SyncFieldLabel");
			require(labels.size() == 3, "Missing connection captions");
			for (auto *label : labels) {
				const bool active = label->buddy() == edit;
				require(label->property("active").toBool() == active &&
					(!active || label->palette().color(QPalette::WindowText) ==
						QColor(dark ? "#A8EED3" : "#115F4B")),
					"Sync field caption did not follow keyboard focus");
			}
			const qreal scale = image.devicePixelRatio();
			int ink = 0;
			for (int y = qCeil(5*scale); y < image.height()-qCeil(5*scale); ++y) {
				const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
				for (int x = qCeil(9*scale); x < qFloor(25*scale); ++x)
					if (line[x] != fill) ++ink;
				for (int x = image.width()/2; x < image.width()-qCeil(9*scale); ++x)
					require(line[x] == fill, "Sync field gained a gradient or raised center");
			}
			require(ink > 15 && edit->geometry() == bounds, "Missing line icon or shifting field");
			if (edit != password) {
				QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
				QCoreApplication::sendEvent(edit, &tab);
			}
		}
	}
	account->setFocus();
	QInputMethodEvent preedit("tongbu", {});
	QCoreApplication::sendEvent(account, &preedit);
	require(account->text().isEmpty(), "Preedit appeared in the saved account text");
	QInputMethodEvent commit;
	commit.setCommitString(QStringLiteral("同步"));
	QCoreApplication::sendEvent(account, &commit);
	require(account->text() == QStringLiteral("同步") && !sync.saves, "Lost the input method commit");
	password->setText("sample");
	require(password->echoMode() == QLineEdit::Password && password->displayText() != password->text(),
		"Sync password is visible");
	qApp->setProperty("pastesDark", false);
}

static void autoSyncSwitch(void)
{
	FakeSync sync;
	sync.config.enabled = true;
	SyncSettingsPage page(sync);
	page.resize(590, 420);
	page.show();
	auto *control = page.findChild<SettingsSwitch *>("SyncEnabled");
	auto *label = page.findChild<QLabel *>("SettingsSectionTitle");
	auto *divider = page.findChild<QFrame *>("SettingsDivider");
	auto *password = page.findChild<QLineEdit *>("SyncPassword");
	auto *status = page.findChild<QLabel *>("SyncStatus");
	auto *save = page.findChild<SyncActionButton *>();
	require(control && control->isChecked() && label && label->buddy() == control &&
		!label->text().isEmpty() && control->accessibleName() == label->text(),
		"Automatic sync lost its saved state or caption");
	require(password && divider && status && save && divider->height() == 1 &&
		divider->y() > password->geometry().bottom() && control->y() > divider->y() &&
		label->x() == divider->x() && label->geometry().right() < control->x() &&
		control->geometry().right() == password->geometry().right() &&
		divider->geometry().right() == password->geometry().right(),
		"Automatic sync row no longer spans the form or aligns with the fields");
	pointer(control, QEvent::MouseButtonPress, 33);
	pointer(control, QEvent::MouseMove, 13);
	require(control->isChecked(), "Dragging changed sync before release");
	pointer(control, QEvent::MouseButtonRelease, 13);
	const auto pending = status->text();
	require(!control->isChecked() && !pending.isEmpty() && pending != sync.status() &&
		!sync.saves && !sync.runs && !sync.probes && sync.config.enabled,
		"Dragging should only stage the automatic sync change");
	pointer(label, QEvent::MouseButtonPress, 8);
	pointer(label, QEvent::MouseButtonRelease, 8);
	require(control->isChecked() && !sync.saves && status->text() == sync.status(),
		"Clicking the caption did not undo the pending change");
	for (auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
		QKeyEvent space(type, Qt::Key_Space, Qt::NoModifier);
		QCoreApplication::sendEvent(control, &space);
	}
	require(status->text() == pending && !sync.saves, "Space did not stage the change");
	emit sync.statusChanged();
	require(status->text() == sync.status() && !control->isChecked() && !sync.saves,
		"The pending setting hid a new service status or changed during refresh");
	sync.rejectSave = true;
	save->click();
	require(sync.config.enabled && !control->isChecked() && status->text() == "Save failed",
		"Failed save lost the pending change or hid the error");
	sync.rejectSave = false;
	save->click();
	require(sync.saves == 1 && !sync.config.enabled && status->text() == sync.status(),
		"Save did not apply the pending automatic sync setting");
}

static void syncActions(void)
{
	using State = SyncActionButton::State;
	FakeSync sync;
	SyncSettingsPage page(sync);
	page.resize(590, 420);
	page.show();
	const auto buttons = page.findChildren<SyncActionButton *>();
	require(buttons.size() == 3, "Missing sync action buttons");
	auto *save = buttons[0], *test = buttons[1], *now = buttons[2];
	for (auto *button : buttons) {
		require(!button->autoDefault() && button->accessibleName() == button->text() &&
			button->height() == 35, "Sync button lost its label or changed default behavior");
		QEvent leave(QEvent::Leave);
		QCoreApplication::sendEvent(button, &leave);
	}
	for (bool dark : {false, true}) {
		qApp->setProperty("pastesDark", dark);
		for (auto *button : buttons) {
			const QColor fill = button == save ? QColor(dark ? "#76C5AA" : "#237B68")
						      : QColor(dark ? "#252E2B" : "#FBFEF9");
			const QImage image = button->grab().toImage().convertToFormat(QImage::Format_RGB32);
			const qreal scale = image.devicePixelRatio();
			for (int y = 5; y < 30; ++y) {
				const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(qFloor(y*scale)));
				const int end = y == 5 ? button->width()-10 : 11;
				for (int x = 8; x < end; ++x)
					require(line[qFloor(x*scale)] == fill.rgb(), "Sync action gained a raised fill");
			}
		}
	}
	qApp->setProperty("pastesDark", false);
	auto *secret = page.findChild<QLineEdit *>("SyncPassword");
	secret->setText("sample");
	sync.rejectSave = true;
	test->click();
	require(!sync.probes && test->state() == State::Idle && secret->text() == "sample" &&
		page.findChild<QLabel *>("SyncStatus")->text() == "Save failed",
		"Failed save started a probe, cleared the password or hid the error");
	sync.rejectSave = false;
	save->click();
	require(save->state() == State::Done && secret->text().isEmpty(), "Save did not confirm success");
	now->click();
	require(now->state() == State::Idle && save->state() == State::Idle,
		"Rejected manual sync left a stale confirmation or spinner");
	const QRect bounds = test->geometry();
	test->click();
	require(test->state() == State::Running && save->state() == State::Idle && !test->isEnabled(),
		"Test should only animate its own button");
	test->click();
	now->click();
	require(sync.probes == 1 && sync.runs == 1, "Busy buttons repeated work");
	emit sync.statusChanged();
	require(test->state() == State::Running, "A status update completed the test");
	sync.running = false; emit sync.connectionTestFinished(false); emit sync.statusChanged();
	require(test->state() == State::Idle && test->isEnabled(), "Failed probe showed success");
	test->click();
	sync.running = false; emit sync.connectionTestFinished(true); emit sync.statusChanged();
	require(test->state() == State::Done && test->geometry() == bounds, "Probe confirmation moved the button");
	page.findChild<SettingsSwitch *>("SyncEnabled")->click();
	now->click();
	require(now->state() == State::Running && test->state() == State::Idle, "Sync did not replace probe feedback");
	sync.running = false; emit sync.syncFinished(true); emit sync.statusChanged();
	require(now->state() == State::Done, "Manual sync did not confirm success");
	waitUntil([&] { return now->state() == State::Idle; });
	emit sync.syncFinished(true);
	require(now->state() == State::Idle, "Automatic sync confirmed a manual action");
}

static void tabNavigation(void)
{
	FakeSync sync;
	SettingsDialog dialog("Shift+Cmd+V", nullptr, &sync);
	auto *tabs = dialog.findChild<QTabWidget *>("SettingsTabs");
	auto *bar = tabs->tabBar();
	auto *slide = bar->findChild<QVariantAnimation *>();
	dialog.show();
	const QRect first = bar->tabRect(0);
	require(slide && first.width() >= 102 && first.height() == 42 &&
		bar->tabRect(1).size() == first.size() && bar->tabRect(2).size() == first.size(),
		"Settings tabs lost their equal hit areas or shared underline");
	auto checkLine = [&](qreal center, bool dark) {
		qApp->setProperty("pastesDark", dark);
		const QImage image = bar->grab().toImage().convertToFormat(QImage::Format_RGB32);
		const qreal scale = image.devicePixelRatio();
		const int y = qFloor((first.bottom()+1-1.25)*scale);
		const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
		const QRgb jade = QColor(dark ? "#76C5AA" : "#007F6C").rgb();
		for (int x = 0; x < image.width(); ++x) {
			const qreal distance = qAbs((x+.5)/scale-center);
			if (distance < 26 || distance > 29)
				require((pixels[x] == jade) == (distance < 26),
					"Jade underline moved off center, stretched or lost its solid fill");
		}
	};
	auto key = [bar](Qt::Key code) {
		QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
		QCoreApplication::sendEvent(bar, &event);
	};
	const qreal start = QRectF(first).center().x(), end = QRectF(bar->tabRect(2)).center().x();
	checkLine(start, false);
	const QPoint syncTab = bar->tabRect(2).center();
	pointer(bar, QEvent::MouseButtonPress, syncTab.x(), syncTab.y());
	pointer(bar, QEvent::MouseButtonRelease, syncTab.x(), syncTab.y());
	require(tabs->currentIndex() == 2 && tabs->currentWidget()->isVisible(),
		"Clicking Sync did not switch pages immediately");
	if (bar->style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
		require(slide->state() == QAbstractAnimation::Running && slide->duration() == 185,
			"Click did not start the settings underline");
		slide->setCurrentTime(40);
		const qreal position = slide->currentValue().toReal();
		require(position > 0 && position < 2, "Underline jumped to its destination");
		checkLine(start+(end-start)*position/2, false);
		key(Qt::Key_Home);
		require(tabs->currentIndex() == 0 && slide->startValue().toReal() == position,
			"Rapid reversal restarted the slide at a tab boundary");
		key(Qt::Key_End);
		slide->setCurrentTime(slide->duration());
	}
	require(tabs->currentIndex() == 2, "Sync lost selection at the end of the slide");
	checkLine(end, true);
	key(Qt::Key_Left);
	require(tabs->currentIndex() == 1, "Left arrow did not select Shortcuts");
	dialog.hide();
	require(slide->state() == QAbstractAnimation::Stopped, "Hidden underline kept moving");
	dialog.show();
	checkLine(QRectF(bar->tabRect(1)).center().x(), false);
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QTemporaryDir preferences;
	QCoreApplication::setOrganizationName("PastesSettingsTests");
	QCoreApplication::setApplicationName("Settings");
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, preferences.path());
	QTranslator translator;
	if (app.arguments().contains("--render") && (translator.load(QCoreApplication::applicationDirPath()+"/../Resources/Pastes_zh_CN.qm") || translator.load("Pastes_zh_CN.qm"))) app.installTranslator(&translator);
	int failures = runTest("settings switches commit once on release", switchGestures);
	failures += runTest("flat switches follow the pointer and restore system state", switchAppearance);
	failures += runTest("theme picker selection, flat fills and slide reversal", themeSelection);
	failures += runTest("settings tab navigation and flat sliding underline", tabNavigation);
	failures += runTest("shortcut keycaps, row hover and fallback updates", shortcutKeycaps);
	failures += runTest("sync fields keep native input and flat jade focus", syncFields);
	failures += runTest("automatic sync switch alignment and deferred save", autoSyncSwitch);
	failures += runTest("sync action flat fills and completion feedback", syncActions);
	failures += runTest("settings tabs and sync controls", [&] {
		FakeSync sync;
		SettingsDialog dialog("Shift+Cmd+V", nullptr, &sync);
		auto *tabs = dialog.findChild<QTabWidget *>("SettingsTabs");
		require(tabs && tabs->count() == 3, "Settings tabs are missing");
		tabs->setCurrentIndex(2);
		auto *password = dialog.findChild<QLineEdit *>("SyncPassword");
		require(password && password->echoMode() == QLineEdit::Password, "Password must be masked");
		dialog.findChild<QLineEdit *>("SyncAddress")->setText("https://dav.example.com/history/");
		dialog.findChild<QLineEdit *>("SyncUsername")->setText("user@example.com");
		password->setText("test-secret");
		dialog.findChild<SettingsSwitch *>("SyncEnabled")->click();
		const auto buttons = dialog.findChildren<QPushButton *>("SyncAction");
		require(buttons.size() == 3, "Missing sync action buttons");
		buttons[0]->click();
		require(sync.saves == 1 && sync.config.enabled && sync.password == "test-secret" &&
			password->text().isEmpty(), "Saving did not enable sync or clear the password field");
		buttons[1]->click(); require(sync.probes == 1, "Connection test was not dispatched");
		sync.running = false; emit sync.connectionTestFinished(true); emit sync.statusChanged();
		buttons[2]->click(); require(sync.runs == 1, "Manual sync was not dispatched");
		for (const auto *button : buttons) require(!button->isEnabled(), "Actions remain enabled during a run");
		sync.running = false; emit sync.syncFinished(false); emit sync.statusChanged();
		if (app.arguments().contains("--render")) {
			for (const QString &theme : {QString("light"),QString("dark")}) {
				QFile file(":/resources/theme-"+theme+".qss"); require(file.open(QIODevice::ReadOnly), "Theme missing");
				app.setProperty("pastesDark", theme == "dark"); app.setStyleSheet(QString::fromUtf8(file.readAll()));
				dialog.findChild<ThemePicker *>()->setDark(theme == "dark");
				dialog.show();
				for (int index = 0; index < tabs->count(); ++index) {
					tabs->setCurrentIndex(index);
					if (index == 2) dialog.findChild<QLineEdit *>("SyncAddress")->setFocus();
					auto *slide = tabs->tabBar()->findChild<QVariantAnimation *>();
					if (slide->state() == QAbstractAnimation::Running) {
						QEventLoop loop;
						QObject::connect(slide, &QVariantAnimation::finished, &loop, &QEventLoop::quit);
						QTimer::singleShot(1500, &loop, &QEventLoop::quit);
						loop.exec();
						require(slide->state() == QAbstractAnimation::Stopped, "Tab slide timed out");
					}
					const int directoryArg = app.arguments().indexOf("--render-dir");
					const QString directory = directoryArg < 0 ? QDir::currentPath() : app.arguments().value(directoryArg+1);
					require(dialog.grab().save(directory+"/settings-"+theme+"-"+QString::number(index)+".png"), "Screenshot failed");
				}
			}
		}
		if (app.arguments().contains("--interactive")) {
			dialog.show();
			QTimer::singleShot(180000, &app, &QCoreApplication::quit);
			app.exec();
		}
	});
	return failures ? 1 : 0;
}
