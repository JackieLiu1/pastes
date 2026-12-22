#ifndef PASTES_SYNCSETTINGSPAGE_H
#define PASTES_SYNCSETTINGSPAGE_H
#include <QWidget>
class SyncService;
class QLineEdit;
class QCheckBox;
class QLabel;
class SyncActionButton;
class SyncSettingsPage final : public QWidget
{
	Q_OBJECT
public:
	explicit SyncSettingsPage(SyncService &sync, QWidget *parent = nullptr);
private:
	void execute(SyncActionButton *button);
	void refresh(void);
	SyncService &m_sync;
	QLineEdit *m_url, *m_username, *m_password;
	QCheckBox *m_enabled;
	QLabel *m_status;
	SyncActionButton *m_save, *m_test, *m_now;
};
#endif
