#include "ui/dialogs/syncsettingspage.h"
#include "ui/dialogs/syncactionbutton.h"
#include "ui/common/roundedwidgets.h"
#include "application/syncservice.h"
#include <QCheckBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QVBoxLayout>
#include <QLocale>

SyncSettingsPage::SyncSettingsPage(SyncService &sync, QWidget *parent) : QWidget(parent), m_sync(sync)
{
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(12);
	auto *intro = new QLabel(tr("Your history, across devices"), this);
	intro->setObjectName("SettingsRowTitle"); layout->addWidget(intro);
	auto *description = new QLabel(tr("Sync text, links and images through your own WebDAV server. Files and folders stay on this device."), this);
	description->setObjectName("AppDialogMuted"); description->setWordWrap(true); layout->addWidget(description);
	auto *card = new RoundedWidget(RoundedRole::PreviewContent, this);
	card->setObjectName("AppDialogCard");
	auto *form = new QFormLayout(card);
	form->setContentsMargins(16, 12, 16, 12); form->setSpacing(10);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
	form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
	form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	const auto settings = sync.settings();
	m_url = new QLineEdit(settings.url.toDisplayString(), card);
	m_url->setPlaceholderText("https://dav.example.com/folder/"); m_url->setObjectName("SyncAddress");
	m_username = new QLineEdit(settings.username, card); m_username->setObjectName("SyncUsername");
	m_password = new QLineEdit(card); m_password->setObjectName("SyncPassword");
	m_password->setEchoMode(QLineEdit::Password);
	m_password->setPlaceholderText(QString(8, QChar(0x2022)));
	m_password->setToolTip(tr("Leave blank to keep the saved password"));
	for (auto *edit : {m_url, m_username, m_password}) { edit->setMinimumHeight(30); edit->setProperty("syncField", true); }
	form->addRow(tr("Server folder"), m_url);
	form->addRow(tr("Account"), m_username);
	form->addRow(tr("Password / app password"), m_password);
	m_enabled = new QCheckBox(tr("Enable automatic sync"), card);
	m_enabled->setObjectName("SyncEnabled"); m_enabled->setChecked(settings.enabled);
	form->addRow(QString(), m_enabled); layout->addWidget(card);
	auto *actions = new QHBoxLayout;
	actions->setSpacing(10);
	using Action = SyncActionButton::Action;
	m_save = new SyncActionButton(Action::Save, tr("Save connection"), this);
	m_test = new SyncActionButton(Action::Test, tr("Test connection"), this);
	m_now = new SyncActionButton(Action::Sync, tr("Sync now"), this);
	for (auto *button : {m_save, m_test, m_now}) {
		actions->addWidget(button);
		connect(button, &QPushButton::clicked, this, [this, button] { execute(button); });
	}
	actions->addStretch(); layout->addLayout(actions);
	m_status = new QLabel(this); m_status->setObjectName("SyncStatus"); m_status->setWordWrap(true);
	m_status->setTextInteractionFlags(Qt::TextSelectableByMouse); layout->addWidget(m_status);
	auto *note = new QLabel(tr("Each item keeps its copy time. History is retained for 30 days. Items over 20 MB or images over 20 megapixels are skipped. The server can read the synced content; use a private account."), this);
	note->setObjectName("AppDialogMuted"); note->setWordWrap(true); layout->addWidget(note);
	layout->addStretch();
	connect(&sync, &SyncService::connectionTestFinished, m_test, &SyncActionButton::finish);
	connect(&sync, &SyncService::syncFinished, m_now, &SyncActionButton::finish);
	connect(&sync, &SyncService::statusChanged, this, &SyncSettingsPage::refresh);
	refresh();
}
void SyncSettingsPage::execute(SyncActionButton *button)
{
	using State = SyncActionButton::State;
	for (auto *action : {m_save, m_test, m_now}) action->setState(State::Idle);
	SyncSettings settings;
	settings.url = QUrl(m_url->text().trimmed()); settings.username = m_username->text().trimmed();
	settings.enabled = m_enabled->isChecked();
	QString error;
	if (!m_sync.save(settings, m_password->text(), &error)) { m_status->setText(error); return; }
	m_password->clear();
	if (button == m_save) {
		button->setState(State::Done);
	} else {
		button->setState(State::Running);
		if (button == m_test) m_sync.testConnection();
		else m_sync.synchronize();
		/* Validation can reject a request before any asynchronous work starts. */
		if (!m_sync.busy()) button->finish(false);
	}
	refresh();
}
void SyncSettingsPage::refresh(void)
{
	QString status = m_sync.status();
	if (m_sync.lastSuccess().isValid()) status += "\n"+tr("Last sync: %1").arg(QLocale().toString(m_sync.lastSuccess().toLocalTime(), QLocale::ShortFormat));
	m_status->setText(status);
	for (auto *button : {m_save, m_test, m_now}) {
		if (m_sync.busy() && button->state() == SyncActionButton::State::Done)
			button->setState(SyncActionButton::State::Idle);
		button->setEnabled(!m_sync.busy());
	}
}
