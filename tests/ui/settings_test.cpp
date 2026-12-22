#include "tests/support/testsupport.h"
#include "ui/dialogs/settingsdialog.h"
#include "ui/dialogs/settingsswitch.h"
#include "ui/dialogs/syncsettingspage.h"
#include "application/syncservice.h"
#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QDir>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTranslator>

namespace {

void pointer(SettingsSwitch *control, QEvent::Type type, int x, int y = 14)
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
	bool save(const SyncSettings &value, const QString &secret, QString *) override { config = value; password = secret; ++saves; return true; }
	void synchronize(void) override { ++runs; }
	void testConnection(void) override { ++probes; }
	bool busy(void) const override { return running; }
	QString status(void) const override { return QCoreApplication::translate("WebDavSync", "Ready to sync."); }
	QDateTime lastSuccess(void) const override { return {}; }
	SyncSettings config;
	QString password;
	int saves = 0, runs = 0, probes = 0;
	bool running = false;
};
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
		dialog.findChild<QCheckBox *>("SyncEnabled")->setChecked(true);
		const auto buttons = dialog.findChildren<QPushButton *>("SyncAction");
		require(buttons.size() == 3, "Missing sync action buttons");
		buttons[0]->click();
		require(sync.saves == 1 && sync.password == "test-secret" && password->text().isEmpty(), "Saving did not clear the password field");
		buttons[1]->click(); require(sync.probes == 1, "Connection test was not dispatched");
		buttons[2]->click(); require(sync.runs == 1, "Manual sync was not dispatched");
		sync.running = true; emit sync.statusChanged();
		for (const auto *button : buttons) require(!button->isEnabled(), "Actions remain enabled during a run");
		sync.running = false; emit sync.statusChanged();
		if (app.arguments().contains("--render")) {
			for (const QString &theme : {QString("light"),QString("dark")}) {
				QFile file(":/resources/theme-"+theme+".qss"); require(file.open(QIODevice::ReadOnly), "Theme missing");
				app.setProperty("pastesDark", theme == "dark"); app.setStyleSheet(QString::fromUtf8(file.readAll()));
				dialog.show();
				for (int index = 0; index < tabs->count(); ++index) {
					tabs->setCurrentIndex(index);
					QEventLoop loop; QTimer::singleShot(100, &loop, &QEventLoop::quit); loop.exec();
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
