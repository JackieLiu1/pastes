#ifndef PASTES_NUTSTOREPOLICY_H
#define PASTES_NUTSTOREPOLICY_H

#include "application/syncservice.h"
#include <QCoreApplication>
#include <QLockFile>
#include <memory>

// Owned by the WebDAV worker. A request holds the account lock from admission
// through the response so another process cannot miss a new retry deadline.
class NutstorePolicy final
{
	Q_DECLARE_TR_FUNCTIONS(NutstorePolicy)
public:
	struct Decision {
		QString error;
		qint64 retryAt = 0;
		int waitMs = 0;
	};

	static bool matches(const QUrl &url) { return url.host() == "dav.jianguoyun.com"; }
	void configure(const SyncSettings &settings, const QString &directory);
	bool enabled(void) const { return !m_path.isEmpty(); }
	static constexpr int maxListingPages = 64;
	void setListingPages(int pages) { m_listingPages = qBound(1, pages, maxListingPages); }
	int minimumPollMs(void) const;
	Decision begin(const QByteArray &method, bool probe);
	Decision finish(int status, const QByteArray &body, int delay);
	void release(void);

private:
	void load(qint64 now);
	Decision paused(bool local) const;
	QString m_path;
	std::unique_ptr<QLockFile> m_lock;
	QList<qint64> m_sent;
	int m_listingPages = 1;
	qint64 m_until = 0;
	int m_status = 0;
	bool m_limited = false;
	bool m_serverDelay = false;
	bool m_unsaved = false;
};
#endif
