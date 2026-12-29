#include "sync/nutstorepolicy.h"
#include "core/synccontent.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QDateTime>
#include <QSaveFile>

namespace {
constexpr int windowMs = 30 * 60000;
constexpr int spacingMs = 300;
// Leave half of the free account's rolling allowance for a second device.
constexpr int requestBudget = 300;
static_assert(NutstorePolicy::maxListingPages + 2 <= requestBudget - 2);
}

void NutstorePolicy::configure(const SyncSettings &settings, const QString &directory)
{
	m_listingPages = 1;
	if (!matches(settings.url)) {
		m_path.clear();
		m_unsaved = false;
		return;
	}
	// The sync cache is per folder. The quota follows the login across
	// folders and password changes. Never journal the URL or credentials.
	const auto id = SyncContent::digest(settings.username.trimmed().toCaseFolded().toUtf8());
	const auto path = QFileInfo(directory).dir().filePath("nutstore-" + id + ".json");
	if (m_path != path) m_unsaved = false;
	m_path = path;
}

int NutstorePolicy::minimumPollMs(void) const
{
	// At most half the local budget should go to unchanged listings.
	return enabled() ? m_listingPages * (windowMs / (requestBudget / 2)) : 0;
}

void NutstorePolicy::load(qint64 now)
{
	// A failed journal write must not let the next request in this process
	// bypass a cooldown by reloading an older file.
	if (!m_unsaved) {
		QFile file(m_path);
		QJsonObject state;
		if (file.exists() && file.open(QIODevice::ReadOnly) && file.size() <= 64*1024)
			state = QJsonDocument::fromJson(file.readAll()).object();
		m_until = state.value("until").toInteger();
		m_status = state.value("status").toInt();
		m_limited = state.value("limited").toBool();
		m_serverDelay = state.value("serverDelay").toBool();
		m_sent.clear();
		for (const auto &value : state.value("sent").toArray())
			m_sent.append(value.toInteger());
	}
	m_sent.removeIf([now](qint64 time) { return time <= now-windowMs || time > now; });
}

NutstorePolicy::Decision NutstorePolicy::paused(bool local) const
{
	const auto time = QDateTime::fromMSecsSinceEpoch(m_until).toString("yyyy-MM-dd HH:mm:ss");
	QString message;
	if (!m_status)
		message = tr("Pastes reached its local Nutstore request limit.");
	else if (local)
		message = tr("Nutstore requests are paused after HTTP %1.").arg(m_status);
	else if (m_limited)
		message = tr("Nutstore has limited this account's request rate (HTTP %1).").arg(m_status);
	else
		message = tr("Nutstore is temporarily unavailable (HTTP %1).").arg(m_status);
	message += " " + (m_serverDelay ? tr("Server retry time: %1.").arg(time)
		: tr("Local retry time: %1.").arg(time));
	message += " " + tr("Pastes requests on this device in the last 30 minutes: %1.").arg(m_sent.size());
	return {message, m_until};
}

NutstorePolicy::Decision NutstorePolicy::begin(const QByteArray &method, bool probe)
{
	if (!enabled()) return {};
	m_lock = std::make_unique<QLockFile>(m_path + ".lock");
	m_lock->setStaleLockTime(0);
	if (!m_lock->tryLock()) {
		const bool busy = m_lock->error() == QLockFile::LockFailedError;
		m_lock.reset();
		if (busy) return {{}, 0, 100};
		return {tr("Could not lock the local Nutstore request history.")};
	}

	const auto now = QDateTime::currentMSecsSinceEpoch();
	load(now);
	if (m_until > now) {
		m_lock.reset();
		return paused(true);
	}
	// Resume with a fresh listing even if another process hit a limit
	// between two requests of this run.
	if (m_until && (method != "PROPFIND" || m_listingPages > 1)) {
		m_lock.reset();
		return {tr("Check the Nutstore folder again before continuing."), now};
	}
	// Reserve room to read and delete a connection test file. On exhaustion
	// wait for a small batch of slots, otherwise each new listing can consume
	// the only free slot before a pending transfer gets a chance to run.
	const int required = probe && method == "PUT" ? 3 : 1;
	if (m_sent.size() + required > requestBudget) {
		// A fresh listing must leave room for a transfer and its possible
		// verification GET even when the directory spans many pages.
		const int resumeSlots = qMax(8, m_listingPages + 2);
		m_until = m_sent.at(resumeSlots-1) + windowMs;
		m_status = 0;
		m_serverDelay = m_limited = false;
		release();
		return paused(true);
	}
	if (!m_sent.isEmpty()) {
		const auto delay = m_sent.last() + spacingMs - now;
		if (delay > 0) {
			m_lock.reset();
			return {{}, 0, int(delay)};
		}
	}
	m_sent.append(now);
	return {};
}

NutstorePolicy::Decision NutstorePolicy::finish(int status, const QByteArray &body, int delay)
{
	if (!m_lock) return {};
	const auto prefix = status == 503 ? body.left(4096).toLower() : QByteArray();
	const bool limited = status == 429 || prefix.contains("blockedtemporarily") ||
		prefix.contains("too many requests");
	const bool recoveryFailed = m_until && (status == 408 || status >= 500);
	Decision result;
	if (limited || status == 503 || recoveryFailed) {
		m_serverDelay = delay > 0;
		m_limited = limited;
		m_status = status;
		m_until = QDateTime::currentMSecsSinceEpoch() +
			(m_serverDelay ? delay : limited ? windowMs : 60000);
		result = paused(false);
	} else if (status == 207 || status == 404 || status == 409) {
		m_until = 0;
		m_status = 0;
		m_serverDelay = m_limited = false;
	}
	release();
	return result;
}

void NutstorePolicy::release(void)
{
	if (!m_lock) return;
	QJsonArray sent;
	for (const auto time : m_sent) sent.append(time);
	const QJsonObject state{{"sent", sent}, {"until", m_until}, {"status", m_status},
		{"limited", m_limited}, {"serverDelay", m_serverDelay}};
	const auto bytes = QJsonDocument(state).toJson(QJsonDocument::Compact);
	QSaveFile file(m_path);
	m_unsaved = !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit();
	if (m_unsaved)
		qWarning("Could not save Nutstore request history");
	m_lock.reset();
}
