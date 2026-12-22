#include "platform/windowintegration.h"
#include "ui/dialogs/settingsdialog.h"
#include "ui/dialogs/settingsswitch.h"
#include "ui/dialogs/settingstabs.h"
#include "ui/dialogs/shortcutrow.h"
#include "ui/dialogs/themepicker.h"
#include "ui/common/roundedwidgets.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStyle>
#include "ui/dialogs/syncsettingspage.h"
#include <QTimer>
#include <QVBoxLayout>

static QVBoxLayout *section(QVBoxLayout *parent, const QString &title, QWidget *owner)
{
	auto *group = new QVBoxLayout;
	group->setSpacing(8);
	auto *heading = new QLabel(title, owner);
	heading->setObjectName("SettingsSectionTitle");
	group->addWidget(heading);
	auto *card = new RoundedWidget(RoundedRole::PreviewContent, owner);
	card->setObjectName("AppDialogCard");
	auto *rows = new QVBoxLayout(card);
	rows->setContentsMargins(16, 12, 16, 12); rows->setSpacing(10);
	group->addWidget(card); parent->addLayout(group);
	return rows;
}

static QLabel *settingRow(QVBoxLayout *parent, const QString &title, const QString &description, QWidget *control)
{
	auto *row = new QHBoxLayout;
	row->setSpacing(16);
	auto *texts = new QVBoxLayout;
	texts->setSpacing(4);
	auto *label = new QLabel(title);
	label->setObjectName("SettingsRowTitle");
	auto *detail = new QLabel(description);
	detail->setObjectName("AppDialogMuted");
	detail->setWordWrap(true);
	texts->addWidget(label); texts->addWidget(detail);
	row->addLayout(texts, 1); row->addWidget(control, 0, Qt::AlignVCenter);
	parent->addLayout(row);
	return detail;
}

static void divider(QVBoxLayout *rows)
{
	auto *line = new QFrame;
	line->setObjectName("SettingsDivider"); line->setFixedHeight(1);
	rows->addWidget(line);
}

SettingsDialog::SettingsDialog(const QString &shortcut, QWidget *parent, SyncService *sync) :
	AppDialog(QObject::tr("Settings"), 640, parent),
	m_status(new QLabel(this)), m_shortcut(nullptr)
{
	auto *tabs = new SettingsTabs(this);
	QScreen *screen = parent ? parent->screen() : QGuiApplication::primaryScreen();
	const int availableHeight = qMax(240, screen ? screen->availableGeometry().height()-230 : 430);
	tabs->setFixedHeight(qMin(430, availableHeight));
	auto page = [&](const QString &name) {
		auto *scroll = new QScrollArea(tabs);
		scroll->setObjectName("SettingsScroll");
		scroll->setFrameShape(QFrame::NoFrame); scroll->setWidgetResizable(true);
		scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		scroll->setVerticalScrollBarPolicy(Platform::dialogAppearance().scrollBar);
		auto *content = new QWidget;
		content->setObjectName("SettingsBody");
		auto *groups = new QVBoxLayout(content);
		groups->setContentsMargins(0, 18, 0, 0); groups->setSpacing(16);
		scroll->setWidget(content);
		tabs->addTab(scroll, name);
		return groups;
	};
	auto *groups = page(QObject::tr("General"));
	QWidget *content = groups->parentWidget();
	QSettings preferences;
	auto *appearance = section(groups, QObject::tr("Appearance"), content);
	auto *choices = new ThemePicker(preferences.value("theme", "light").toString() != "light", content);
	connect(choices, &ThemePicker::darkChanged, this, [this, choices](bool dark) {
		const QString theme = dark ? QStringLiteral("dark") : QStringLiteral("light");
		if (savePreference(QStringLiteral("theme"), theme)) emit themeChanged(theme);
		else choices->setDark(qApp->property("pastesDark").toBool());
	});
	settingRow(appearance, QObject::tr("Color theme"), QObject::tr("For the panel and its windows."), choices);
	divider(appearance);
	auto *hints = new SettingsSwitch(QObject::tr("Keyboard hints"), preferences.value("showKeyboardHints", true).toBool(), content);
	hints->setObjectName("KeyboardHintsSwitch");
	settingRow(appearance, QObject::tr("Keyboard hints"), QObject::tr("Show the controls below your cards."), hints);
	QObject::connect(hints, &QAbstractButton::toggled, this, [this,hints](bool checked) {
		if (savePreference(QStringLiteral("showKeyboardHints"), checked)) emit hintsChanged(checked);
		else hints->restoreChecked(!checked);
	});
	auto *general = section(groups, QObject::tr("General"), content);
	auto *startup = new SettingsSwitch(QObject::tr("Launch at sign-in"), m_startup.enabled(), content);
	m_startup_switch = startup;
	startup->setObjectName("StartupSwitch"); startup->setEnabled(m_startup.supported());
	m_startup_detail = settingRow(general, QObject::tr("Launch at sign-in"), m_startup.supported() ?
		QObject::tr("Ready in the tray when you need it.") : QObject::tr("Startup is not available on this platform yet."), startup);
	QObject::connect(startup, &QAbstractButton::toggled, this, [this](bool checked) {
		QString error;
		if (!m_startup.setEnabled(checked, &error)) {
			updateStartupState();
			showError(error);
		} else {
			updateStartupState();
			showError(QString());
		}
	});
	divider(general);
	auto *pause = new SettingsSwitch(QObject::tr("Pause clipboard recording"), preferences.value("pauseRecording", false).toBool(), content);
	pause->setObjectName("PauseRecordingSwitch");
	settingRow(general, QObject::tr("Pause clipboard recording"), QObject::tr("Keep existing history; skip new copies."), pause);
	QObject::connect(pause, &QAbstractButton::toggled, this, [this,pause](bool checked) {
		if (savePreference(QStringLiteral("pauseRecording"), checked)) emit recordingChanged(!checked);
		else pause->restoreChecked(!checked);
	});
	groups->addStretch();
	auto *keyGroups = page(QObject::tr("Shortcuts"));
	auto *keys = section(keyGroups, QObject::tr("Keyboard controls"), keyGroups->parentWidget());
	keys->setContentsMargins(16, 6, 16, 6);
	keys->setSpacing(0);
	auto shortcutRow = [&](const QString &label, const QString &key) {
		if (keys->count()) divider(keys);
		auto *row = new ShortcutRow(label, key, keys->parentWidget());
		keys->addWidget(row);
		return row;
	};
	m_shortcut = shortcutRow(QObject::tr("Open history"), shortcut);
	shortcutRow(QObject::tr("Paste selected item"), QObject::tr("Enter"))->addDoubleClick();
	shortcutRow(QObject::tr("Preview selected item"), QStringLiteral("Space"));
	/* Qt's portable Ctrl modifier can represent the Command key. */
	const QKeySequence search(QStringLiteral("Ctrl+F"));
	const bool command = search.toString(QKeySequence::NativeText).startsWith(QChar(0x2318));
	shortcutRow(QObject::tr("Search history"), command ? QStringLiteral("Cmd+F") : search.toString());
	keyGroups->addStretch();
	if (sync) {
		auto *syncGroups = page(QObject::tr("Sync"));
		syncGroups->addWidget(new SyncSettingsPage(*sync, syncGroups->parentWidget()));
	}
	bodyLayout()->addWidget(tabs);
	m_status->setObjectName("SettingsStatus"); m_status->setWordWrap(true);
	m_status->setText(QObject::tr("Changes are saved automatically."));
	auto *done = new RoundedButton(this);
	done->setObjectName("PreviewAction"); done->setProperty("primary", true);
	done->setText(QObject::tr("Done")); done->setDefault(true);
	QObject::connect(done, &QPushButton::clicked, this, &QDialog::accept);
	auto *footer = new QHBoxLayout;
	footer->setSpacing(16); footer->addWidget(m_status, 1); footer->addWidget(done);
	bodyLayout()->addLayout(footer);
	connect(tabs, &QTabWidget::currentChanged, this, [this,tabs](int index) {
		m_status->setProperty("error", false);
		m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
		m_status->setText(index == 2 && tabs->count() == 3 ?
			QObject::tr("Save the connection before syncing.") : QObject::tr("Changes are saved automatically."));
	});
	updateStartupState();
	adjustSize();
}

bool SettingsDialog::event(QEvent *event)
{
	const bool result = AppDialog::event(event);
	if (event->type() == QEvent::ActivationChange && isActiveWindow())
		QTimer::singleShot(0, this, [this](void) {
			if (isActiveWindow()) updateStartupState();
		});
	return result;
}

void SettingsDialog::updateStartupState(void)
{
	if (!m_startup_switch)
		return;
	m_startup_switch->setEnabled(m_startup.supported());
	m_startup_switch->restoreChecked(m_startup.enabled());
	const QString message = m_startup.statusMessage();
	m_startup_detail->setText(message.isEmpty() ?
		(m_startup.supported() ? QObject::tr("Ready in the tray when you need it.") :
		QObject::tr("Startup is not available on this platform yet.")) : message);
	if (!message.isEmpty())
		showError(message);
	else if (!m_startup_status.isEmpty() && m_status->text() == m_startup_status)
		showError(QString());
	m_startup_status = message;
}

void SettingsDialog::setPrimaryShortcut(const QString &shortcut)
{
	m_shortcut->setShortcut(shortcut);
}

bool SettingsDialog::savePreference(const QString &key, const QVariant &value)
{
	QSettings preferences;
	preferences.setValue(key, value); preferences.sync();
	if (preferences.status() != QSettings::NoError) {
		showError(QObject::tr("Could not save settings. Check your account permissions and try again."));
		return false;
	}
	showError(QString());
	return true;
}

void SettingsDialog::showError(const QString &error)
{
	m_status->setText(error.isEmpty() ? QObject::tr("Changes are saved automatically.") : error);
	m_status->setProperty("error", !error.isEmpty());
	m_status->style()->unpolish(m_status); m_status->style()->polish(m_status);
}
