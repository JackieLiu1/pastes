#ifndef PASTES_WEBDAVWORKER_H
#define PASTES_WEBDAVWORKER_H
#include "application/syncservice.h"
#include "core/synccontent.h"
#include "sync/nutstorepolicy.h"
#include <QHash>
#include <QSet>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
struct SyncDelivery {
	QString id;
	QString key;
	EventState events;
	SyncContent::Snapshot content;
	QList<QByteArray> replaced;
	bool deleted = false;
};
Q_DECLARE_METATYPE(SyncDelivery)

class WebDavWorker final : public QObject
{
	Q_OBJECT
public:
	void configure(const SyncSettings &settings, const QString &password, const QString &directory,
		bool committedOnly = true);
	void requestCachedIds(quint64 token);
	void acceptOutbox(quint64 token, const QList<SyncContent::JournalRecord> &documents, bool more);
	void accept(QByteArray document, bool pending = true, const QString &knownId = {});
	void run(bool probe);
	void stop(void);
	void acknowledge(const QString &id) { m_delivered.insert(id); }
signals:
	void cachedIdsReady(quint64 token, QSet<QString> ids);
	void uploaded(QString id);
	void delivered(const SyncDelivery &delivery);
	// -1 means no backoff, 0 means a transient error without a server delay.
	void finished(const QString &message, bool success, bool probe, int retryAfterMs,
		qint64 retryAt, int minimumPollMs);
	void warning(const QString &message);
	void cacheWriteFailed(void);

private:
	friend class WebDavWorkerTestAccess;
	using Response = std::function<void(int, const QByteArray &)>;
	using ResponseWithReply = std::function<void(int, const QByteArray &, const QNetworkReply &)>;
	QUrl endpoint(const QString &relative) const;
	void request(const QByteArray &method, const QString &relative, const QByteArray &body, Response done);
	void send(const QByteArray &method, const QUrl &url, const QByteArray &body, ResponseWithReply done);
	void ensureDirectory(int index);
	void list(const QUrl &url, bool createIfMissing);
	void reconcile(bool incompleteListing);
	void downloadNext(void);
	void uploadNext(void);
	void verifyUpload(const QString &id);
	void confirmUpload(const QString &id);
	bool prepareRetention(qint64 now);
	void cleanupNext(void);
	void removeExpired(const QString &id, void (WebDavWorker::*next)(void));
	void deliver(void);
	void complete(const QString &error = {}, int retryAfterMs = -1, qint64 retryAt = 0);
	bool persistIndex(void);
	bool store(const QByteArray &bytes, bool pending);
	QByteArray read(const QString &id);
	void remember(SyncContent::Record record);
	void forget(const QString &id);
	QString path(const QString &id) const;

	SyncSettings m_settings;
	NutstorePolicy m_policy;
	QString m_password;
	QString m_directory;
	QString m_error;
	QString m_probeToRemove;
	QHash<QString, SyncContent::Record> m_records;
	QHash<QString, QString> m_heads;
	QHash<QByteArray, QString> m_bindings;
	QSet<QString> m_pending;
	QSet<QString> m_local;
	QSet<QString> m_delivered;
	QSet<QString> m_dirtyKeys;
	QStringList m_downloads, m_uploads, m_cleanup;
	QNetworkAccessManager *m_network = nullptr;
	QNetworkReply *m_reply = nullptr;
	quint64 m_generation = 0;
	bool m_retried = false;
	QSet<QString> m_pages;
	int m_listingCount = 0;
	bool m_running = false;
	bool m_probe = false;
	bool m_committedOnly = false;
	QSet<QString> m_durable, m_remote;
};
#endif
