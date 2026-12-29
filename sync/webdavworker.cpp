#include "sync/webdavworker.h"
#include "core/historypolicy.h"
#include "core/sourceicon.h"
#include <QDir>
#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimer>
#include <QXmlStreamReader>
#include <algorithm>
#include <limits>

namespace {
// Bump this whenever full content validation or identity rules change. The
// local index records successful validation of immutable document hashes;
// new or changed documents still go through the full parser.
constexpr int cacheValidationVersion = 1;
const QString eventsPath = QStringLiteral("Pastes/v1/events/");

QDateTime httpDate(QByteArray value)
{
	value = value.trimmed();
	if (value.endsWith(" GMT")) value = value.chopped(3) + "+0000";
	return QDateTime::fromString(QString::fromLatin1(value), Qt::RFC2822Date);
}

int retryAfterMs(const QNetworkReply &reply)
{
	const auto value = reply.rawHeader("Retry-After").trimmed();
	if (value.isEmpty()) return 0;
	constexpr qint64 maximum = std::numeric_limits<int>::max();
	bool numeric = false;
	const auto seconds = value.toLongLong(&numeric);
	if (numeric) return int(std::clamp<qint64>(seconds, 0, maximum / 1000) * 1000);
	const auto deadline = httpDate(value);
	if (!deadline.isValid()) return 0;
	auto now = httpDate(reply.rawHeader("Date"));
	if (!now.isValid()) now = QDateTime::currentDateTimeUtc();
	return int(std::clamp<qint64>(now.msecsTo(deadline), 0, maximum));
}

bool nextPage(const QNetworkReply &reply, const QUrl &page, QUrl *next)
{
	// RFC 8288 permits several links per field, quoted parameters and
	// commas inside both a target URI and a quoted parameter.
	static const QRegularExpression target(QStringLiteral(R"(\G\s*<([^<>]+)>\s*)"));
	static const QRegularExpression parameter(QStringLiteral(
		R"link(\G;\s*([^\s=;,]+)\s*(?:=\s*(?:"((?:[^"\\]|\\.)*)"|([^;,\s"]+))\s*)?)link"));
	next->clear();
	const int defaultPort = page.scheme() == "https" ? 443 : 80;
	for (const auto &field : reply.rawHeaderPairs()) {
		if (field.first.compare("Link", Qt::CaseInsensitive) != 0) continue;
		const auto links = QString::fromLatin1(field.second).trimmed();
		qsizetype pos = 0;
		while (pos < links.size()) {
			const auto link = target.match(links, pos);
			if (!link.hasMatch()) return false;
			pos = link.capturedEnd();
			bool follow = false;
			while (pos < links.size() && links[pos] == ';') {
				const auto param = parameter.match(links, pos);
				if (!param.hasMatch()) return false;
				pos = param.capturedEnd();
				if (param.captured(1).compare("rel", Qt::CaseInsensitive) != 0) continue;
				const auto rel = param.captured(2) + param.captured(3);
				if (rel.isEmpty()) return false;
				follow |= rel.simplified().split(' ').contains("next", Qt::CaseInsensitive);
			}
			if (pos < links.size() && links[pos++] != ',') return false;
			if (!follow) continue;

			// Never send the account's Authorization header to a different
			// origin or collection. Keep the server's query opaque.
			const auto reference = QUrl::fromEncoded(link.captured(1).toLatin1(), QUrl::StrictMode);
			if (!reference.isValid()) return false;
			auto url = page.resolved(reference);
			if (!url.isValid() || url.port(defaultPort) != page.port(defaultPort)) return false;
			url.setPort(page.port());
			const auto options = QUrl::RemoveQuery | QUrl::StripTrailingSlash;
			if (url.adjusted(options) != page.adjusted(options) || url.query().isEmpty() ||
				!next->isEmpty())
				return false;
			*next = url;
		}
	}
	return true;
}

bool validId(const QString &id)
{
	const auto bytes = id.toLatin1();
	return id.size() == 64 && QByteArray::fromHex(bytes).toHex() == bytes;
}
bool writeFile(const QString &path, const QByteArray &bytes, QString &error)
{
	QSaveFile file(path);
	auto failed = [&](const char *operation) {
		error = file.errorString();
		qWarning() << "Pastes sync cache:" << operation << file.error() << error
			<< "bytes:" << bytes.size();
		return false;
	};
	if (!file.open(QIODevice::WriteOnly)) return failed("open");
	file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	if (file.write(bytes) != bytes.size()) return failed("write");
	if (!file.commit()) return failed("commit");
	return true;
}
}

void WebDavWorker::stop(void)
{
	++m_generation;
	m_running = false;
	if (m_reply) { m_reply->disconnect(this); m_reply->abort(); m_reply->deleteLater(); m_reply = nullptr; }
	m_policy.release();
}
QString WebDavWorker::path(const QString &id) const { return m_directory+"/events/"+id+".json"; }
QByteArray WebDavWorker::read(const QString &id)
{
	QFile file(path(id));
	if (!file.open(QIODevice::ReadOnly) || file.size() > SyncContent::maxDocumentBytes) return {};
	return file.readAll();
}
void WebDavWorker::remember(SyncContent::Record record)
{
	if (!m_records.contains(record.id)) m_dirtyKeys.insert(record.key);
	record.document = {}; // Payloads stay on disk; the index contains metadata only.
	const QString previous = m_heads.value(record.key);
	const auto version = qMax(record.events.presence(), record.events.erase);
	const auto oldVersion =
		qMax(m_records.value(previous).events.presence(), m_records.value(previous).events.erase);
	if (previous.isEmpty() || version > oldVersion ||
		(version == oldVersion &&
			(record.modified > m_records[previous].modified ||
				(record.modified == m_records[previous].modified && previous < record.id))))
		m_heads[record.key] = record.id;
	m_records.insert(record.id, std::move(record));
}
void WebDavWorker::forget(const QString &id)
{
	const auto record = m_records.constFind(id);
	if (record != m_records.cend()) {
		m_dirtyKeys.insert(record->key);
		if (m_heads.value(record->key) == id) m_heads.remove(record->key);
		m_records.erase(record);
	}
	m_pending.remove(id);
	m_local.remove(id);
	m_delivered.remove(id);
	m_durable.remove(id);
	m_remote.remove(id);
	QFile::remove(path(id));
}
void WebDavWorker::configure(const SyncSettings &settings, const QString &password,
	const QString &directory, bool committedOnly)
{
	stop();
	if (m_settings.url != settings.url || m_settings.username != settings.username)
		m_probeToRemove.clear();
	m_settings = settings; m_password = password; m_directory = directory;
	m_policy.configure(settings, directory);
	m_records.clear(); m_heads.clear(); m_bindings.clear(); m_pending.clear(); m_local.clear(); m_delivered.clear(); m_error.clear();
	m_committedOnly = committedOnly;
	m_durable.clear();
	m_remote.clear();
	m_dirtyKeys.clear();
	QSet<QString> validated;
	if (!m_network) m_network = new QNetworkAccessManager(this);
	if (!QDir().mkpath(m_directory+"/events")) { m_error = tr("Could not create the local sync cache."); return; }
	QFile index(m_directory+"/index.json");
	if (index.exists()) {
		if (!index.open(QIODevice::ReadOnly) || index.size() > 8*1024*1024) { m_error = tr("Could not read the local sync index."); return; }
		QJsonParseError error;
		const auto json = QJsonDocument::fromJson(index.readAll(), &error);
		index.close(); // Windows cannot atomically replace an open cache index.
		if (error.error != QJsonParseError::NoError || !json.isObject()) { m_error = tr("The local sync index is damaged."); return; }
		const auto object = json.object();
		if (object.value("validationVersion").toInt() == cacheValidationVersion)
			for (const auto &id : object.value("validated").toArray())
				if (validId(id.toString())) validated.insert(id.toString());
		const auto mappings = object.value("bindings").toObject();
		for (auto it = mappings.begin(); it != mappings.end(); ++it)
			if (validId(it.value().toString())) m_bindings.insert(QByteArray::fromHex(it.key().toLatin1()), it.value().toString());
		for (const auto &id : object.value("pending").toArray()) if (validId(id.toString())) m_pending.insert(id.toString());
		for (const auto &id : object.value("local").toArray()) if (validId(id.toString())) m_local.insert(id.toString());
	}
	const auto files = QDir(m_directory+"/events").entryList({"*.json"}, QDir::Files);
	if (files.size() > 20000) { m_error = tr("The sync history exceeds the record limit."); return; }
	for (const auto &file : files) {
		const QString id = file.chopped(5);
		if (!validId(id)) continue;
		QString error;
		const auto data = read(id);
		// Inspect still checks metadata and hashes the entire document. An
		// unchanged, previously validated image needs no pixel decode here.
		auto record = validated.contains(id) ? SyncContent::inspect(data, &error)
			: SyncContent::parse(data, &error);
		if (!error.isEmpty() || record.id != id) { m_error = tr("The local sync cache is damaged."); return; }
		if (!record.favoriteModified && SyncContent::expired(record, QDateTime::currentMSecsSinceEpoch())) {
			QFile::remove(path(id)); m_pending.remove(id); m_local.remove(id); continue;
		}
		remember(std::move(record));
	}
	persistIndex();
}
void WebDavWorker::requestCachedIds(quint64 token)
{
	// Only records verified against the actual files can supply a body.
	// Index entries alone can outlive a partially cleared cache.
	emit cachedIdsReady(token, QSet<QString>(m_records.keyBegin(), m_records.keyEnd()));
}
void WebDavWorker::acceptOutbox(
	quint64 token, const QList<SyncContent::JournalRecord> &documents, bool more)
{
	for (const auto &record : documents)
		accept(record.document, record.pending, record.id);
	// Drain the previous batch before asking SQLite for more. On cache
	// failure run() reports the error without starting any network I/O.
	if (more && m_error.isEmpty())
		requestCachedIds(token);
	else
		run(false);
}
bool WebDavWorker::persistIndex(void)
{
	QJsonObject bindings;
	for (auto it = m_bindings.begin(); it != m_bindings.end(); ++it) bindings[QString::fromLatin1(it.key().toHex())] = it.value();
	QJsonObject object{{"bindings", bindings}, {"pending", QJsonArray::fromStringList(m_pending.values())},
		{"local", QJsonArray::fromStringList(m_local.values())},
		{"validationVersion", cacheValidationVersion},
		{"validated", QJsonArray::fromStringList(m_records.keys())}};
	QString error;
	const QString index = m_directory+"/index.json";
	if (writeFile(index, SyncContent::bytes(object), error)) return true;
	m_error = tr("Could not save the local sync index.")+'\n'+index+'\n'+error;
	emit cacheWriteFailed();
	return false;
}
bool WebDavWorker::store(const QByteArray &bytes, bool pending)
{
	QString error;
	auto record = SyncContent::parse(bytes, &error);
	if (!error.isEmpty()) { m_error = error; return false; }
	if (!writeFile(path(record.id), bytes, error)) {
		m_error = tr("Could not save a sync record.")+'\n'+path(record.id)+'\n'+error;
		emit cacheWriteFailed();
		return false;
	}
	if (pending) { m_pending.insert(record.id); m_local.insert(record.id); }
	remember(std::move(record));
	return persistIndex();
}
void WebDavWorker::accept(QByteArray document, bool pending, const QString &knownId)
{
	if (!m_error.isEmpty()) return;
	const auto id = knownId.isEmpty() ? SyncContent::digest(document) : knownId;
	if (m_records.contains(id)) {
		m_durable.insert(id);
		if (pending)
			m_pending.insert(id);
		else
			m_pending.remove(id);
		return;
	}
	if (document.isEmpty() || SyncContent::digest(document) != id) {
		m_error = tr("Could not read a committed sync record.");
		emit warning(m_error);
		return;
	}
	if (store(document, pending))
		m_durable.insert(id);
	else
		emit warning(m_error);
}

QUrl WebDavWorker::endpoint(const QString &relative) const
{
	QUrl url = m_settings.url;
	url.setPath(url.path()+relative);
	return url;
}

void WebDavWorker::request(const QByteArray &method, const QString &relative, const QByteArray &body, Response done)
{
	send(method, endpoint(relative), body, [done](int status, const QByteArray &data, const QNetworkReply &) {
		done(status, data);
	});
}

void WebDavWorker::send(const QByteArray &method, const QUrl &url, const QByteArray &body, ResponseWithReply done)
{
	const auto decision = m_policy.begin(method, m_probe);
	if (!decision.error.isEmpty()) {
		complete(decision.error, -1, decision.retryAt);
		return;
	}
	if (decision.waitMs) {
		QTimer::singleShot(decision.waitMs, Qt::PreciseTimer, this,
			[this, generation = m_generation, method, url, body, done] {
				if (generation == m_generation && m_running)
					send(method, url, body, done);
			});
		return;
	}
	QNetworkRequest request(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
	request.setTransferTimeout(15000);
	request.setRawHeader("Authorization", "Basic "+(m_settings.username+":"+m_password).toUtf8().toBase64());
	request.setRawHeader("Content-Type", method == "PROPFIND" ? "application/xml; charset=utf-8" : "application/json");
	if (method == "PROPFIND") request.setRawHeader("Depth", "1");
	if (method == "PUT") request.setRawHeader("If-None-Match", "*");
	m_reply = m_network->sendCustomRequest(request, method, body);
	m_reply->setReadBufferSize(256*1024);
	auto data = std::make_shared<QByteArray>();
	QNetworkReply *reply = m_reply;
	// Inactivity and total timeouts are separate: slow trickles cannot pin a run.
	QTimer::singleShot(30000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
	connect(reply, &QIODevice::readyRead, this, [reply,data] {
		data->append(reply->readAll());
		if (data->size() > SyncContent::maxDocumentBytes) reply->abort();
	});
	connect(reply, &QNetworkReply::finished, this, [this,reply,data,done,method,url,body] {
		data->append(reply->readAll());
		const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		m_reply = nullptr; reply->deleteLater();
		if (!m_running) return;
		const int delay = retryAfterMs(*reply);
		const auto result = m_policy.finish(status, *data, delay);
		if (!result.error.isEmpty()) {
			const QString message = method == "PUT" && !m_probe
				? tr("WebDAV upload not confirmed (HTTP %1).").arg(status) + " " + result.error
				: result.error;
			complete(message, -1, result.retryAt);
			return;
		}
		if (data->size() > SyncContent::maxDocumentBytes) { complete(tr("The server response exceeds the size limit.")); return; }
		if (!status) { complete(tr("Connection failed. Check the address, certificate and network.")); return; }
		if (status >= 300 && status < 400) { complete(tr("The server redirected the request. Enter its final WebDAV address.")); return; }
		if (status == 401 || status == 403) { complete(tr("Access denied. Check the account, password and folder permissions.")); return; }
		if (status == 408 || status == 429 || status == 500 || status == 502 ||
			status == 503 || status == 504) {
			// One short retry per run. MKCOL is idempotent and a 405 is
			// checked by listing the folder. Never replay PUT or DELETE here.
			if (!m_retried && (method == "GET" || method == "PROPFIND" || method == "MKCOL") &&
				delay <= 5000 && (status != 429 || delay > 0)) {
				m_retried = true;
				QTimer::singleShot(qMax(1000, delay), Qt::PreciseTimer, this,
					[this, generation = m_generation, method, url, body, done] {
						if (generation == m_generation && m_running) send(method, url, body, done);
					});
				return;
			}
			const QString message = method == "PUT" && !m_probe
				? tr("WebDAV upload not confirmed (HTTP %1).").arg(status)
				: tr("WebDAV is temporarily unavailable (%1, HTTP %2).")
					.arg(QString::fromLatin1(method)).arg(status);
			complete(message, delay);
			return;
		}
		done(status, *data, *reply);
	});
}
void WebDavWorker::run(bool probe)
{
	if (m_running) return;
	m_running = true; m_probe = probe;
	if (!m_error.isEmpty()) { complete(m_error); return; }
	m_retried = false;
	m_remote.clear();
	m_pages.clear();
	m_listingCount = 0;
	list(endpoint(eventsPath), true);
}
void WebDavWorker::ensureDirectory(int index)
{
	static const QStringList directories{"Pastes/", "Pastes/v1/", eventsPath};
	if (index == directories.size()) { list(endpoint(eventsPath), false); return; }
	request("MKCOL", directories[index], {}, [this,index](int status, const QByteArray &) {
		if (status != 201 && status != 405) { complete(tr("Could not create the sync folder (HTTP %1).").arg(status)); return; }
		ensureDirectory(index+1);
	});
}
void WebDavWorker::list(const QUrl &url, bool createIfMissing)
{
	m_policy.setListingPages(int(m_pages.size()) + 1);
	send("PROPFIND", url,
		"<?xml version=\"1.0\"?><d:propfind xmlns:d=\"DAV:\"><d:prop><d:resourcetype/></d:prop></d:propfind>",
		[this,url,createIfMissing](int status, const QByteArray &bytes, const QNetworkReply &reply) {
		if (createIfMissing && (status == 404 ||
			(status == 409 && m_policy.enabled()))) {
			ensureDirectory(0);
			return;
		}
		if (status != 207) { complete(tr("The address is not a readable WebDAV folder (HTTP %1).").arg(status)); return; }
		QXmlStreamReader xml(bytes);
		const QUrl collection = endpoint(eventsPath);
		int pageEntries = 0;
		const bool multistatus = xml.readNextStartElement() && xml.name() == u"multistatus" &&
			xml.namespaceUri() == u"DAV:";
		while (!xml.atEnd()) {
			xml.readNext();
			if (xml.isStartElement() && xml.name() == u"href" && xml.namespaceUri() == u"DAV:") {
				if (++pageEntries > 20001) { complete(tr("The sync history exceeds the record limit.")); return; }
				const QUrl href = collection.resolved(QUrl(xml.readElementText()));
				const QString prefix = collection.path();
				if (href.scheme() != collection.scheme() || href.authority() != collection.authority() || !href.path().startsWith(prefix)) continue;
				const QString name = href.path().mid(prefix.size());
				if (name.isEmpty()) continue; // Each page may include the collection itself.
				if (name.endsWith(".json") && validId(name.chopped(5))) {
					const auto id = name.chopped(5);
					if (m_remote.contains(id)) continue;
					m_remote.insert(id);
				}
				if (++m_listingCount > 20000) { complete(tr("The sync history exceeds the record limit.")); return; }
			}
		}
		if (xml.hasError() || !multistatus || reply.error() != QNetworkReply::NoError) {
			complete(tr("The server returned an invalid WebDAV listing."));
			return;
		}
		if (m_probe && m_policy.enabled()) {
			reconcile(false);
			return;
		}
		QUrl next;
		const int maxContinuations = m_policy.enabled() ? NutstorePolicy::maxListingPages - 1 : 100;
		if (!nextPage(reply, url, &next) || (!next.isEmpty() &&
			(m_pages.size() >= maxContinuations || m_pages.contains(next.query(QUrl::FullyEncoded))))) {
			complete(m_policy.enabled() ? tr("The Nutstore folder returned an invalid pagination link.")
				: tr("The server returned an invalid WebDAV listing."));
			return;
		}
		if (!next.isEmpty()) {
			m_pages.insert(next.query(QUrl::FullyEncoded));
			list(next, false);
			return;
		}
		reconcile(m_policy.enabled() && m_pages.isEmpty() && pageEntries >= 750);
	});
}
void WebDavWorker::reconcile(bool incompleteListing)
{
	// A failed probe read can impose a cooldown. Defer removal of our own
	// test file until the next successful listing of this same account.
	if (!m_probeToRemove.isEmpty()) {
		const QString probe = m_probeToRemove;
		m_probeToRemove.clear();
		request("DELETE", probe, {}, [this, incompleteListing](int, const QByteArray &) {
			reconcile(incompleteListing);
		});
		return;
	}
	if (m_probe) {
		// A connection test verifies write/read/delete, not only a successful login.
		const QString probe = eventsPath+"probe-"+QString::number(QDateTime::currentMSecsSinceEpoch())+".tmp";
		request("PUT", probe, "pastes-webdav-test", [this,probe](int code, const QByteArray &) {
			if (code != 201 && code != 204 && code != 200) { complete(tr("The WebDAV folder is not writable (HTTP %1).").arg(code)); return; }
			m_probeToRemove = probe;
			request("GET", probe, {}, [this,probe](int code, const QByteArray &data) {
				const bool valid = code == 200 && data == "pastes-webdav-test";
				request("DELETE", probe, {}, [this,valid](int code, const QByteArray &) {
					m_probeToRemove.clear();
					complete(valid && (code == 204 || code == 200) ? QString() : tr("The WebDAV read/delete check failed."));
				});
			});
		});
		return;
	}
	m_downloads.clear(); m_cleanup.clear();
	for (const auto &id : m_remote) {
		if (!m_records.contains(id)) m_downloads.append(id);
		else if (SyncContent::expired(m_records[id], QDateTime::currentMSecsSinceEpoch())) m_cleanup.append(id);
	}
	// An omitted name on a full page without a continuation does not
	// establish that a published file was lost. Keep real outbox entries.
	if (incompleteListing)
		emit warning(tr("The Nutstore folder listing may be incomplete. Missing files were not re-uploaded."));
	else
		for (const auto &id : m_heads) if (!m_remote.contains(id)) m_pending.insert(id);
	downloadNext();
}
void WebDavWorker::downloadNext(void)
{
	if (m_downloads.isEmpty()) {
		if (!prepareRetention(QDateTime::currentMSecsSinceEpoch())) { complete(m_error); return; }
		m_uploads = m_pending.values(); uploadNext(); return;
	}
	const QString id = m_downloads.takeLast();
	request("GET", eventsPath+id+".json", {}, [this,id](int status, const QByteArray &data) {
		if (status == 404) { downloadNext(); return; } // Another device expired this record.
		if (status != 200) { complete(tr("Could not download a sync record (HTTP %1).").arg(status)); return; }
		if (SyncContent::digest(data) != id) { complete(tr("The downloaded record failed its integrity check.")); return; }
		QString error;
		const auto record = SyncContent::parse(data, &error);
		if (!error.isEmpty()) { complete(error); return; }
		const bool expired = SyncContent::expired(record, QDateTime::currentMSecsSinceEpoch());
		// These records are never cached. Leaving all deletes until after
		// all GETs can spend every window re-reading the same expired set.
		// Favorite changes still go through reduction and retention first.
		if (m_policy.enabled() && expired && !record.favoriteModified) {
			removeExpired(id, &WebDavWorker::downloadNext);
			return;
		}
		if (expired) m_cleanup.append(id);
		if ((!expired || record.favoriteModified) && !store(data, false)) { complete(m_error); return; }
		downloadNext();
	});
}
bool WebDavWorker::prepareRetention(qint64 now)
{
	// Expiration is time-dependent even when no new events have arrived.
	// Ordinary expired records are removed below; an unstar needs a durable
	// tombstone so an offline favorite cannot revive it.
	for (auto head = m_heads.cbegin(); head != m_heads.cend(); ++head) {
		const auto record = m_records.constFind(head.value());
		if (record != m_records.cend() && !record->deleted && !record->favorite &&
			record->favoriteModified && SyncContent::expired(*record, now))
			m_dirtyKeys.insert(head.key());
	}
	QHash<QString, QList<SyncContent::Record>> groups;
	for (auto record = m_records.cbegin(); record != m_records.cend(); ++record)
		if (m_dirtyKeys.contains(record->key)) groups[record->key].append(*record);
	for (auto group = groups.cbegin(); group != groups.cend(); ++group) {
		QString error;
		auto document = SyncContent::reduce(
			group.value(), [this](const QString &id) { return read(id); }, &error);
		document = SyncContent::expire(document, now, &error);
		if (!error.isEmpty()) {
			m_error = error;
			return false;
		}
		const auto id = SyncContent::digest(document);
		if (!m_records.contains(id) && !store(document, !m_committedOnly)) return false;
		m_heads[group.key()] = id;
		m_local.remove(id);
		if (!m_committedOnly) m_durable.insert(id);
		m_dirtyKeys.remove(group.key());
	}
	m_dirtyKeys.clear(); // Also drop keys whose last record was removed.
	for (auto it = m_records.cbegin(); it != m_records.cend(); ++it)
		if (SyncContent::expired(it.value(), now) &&
			!m_cleanup.contains(it.key()))
			m_cleanup.append(it.key());
	return true;
}

void WebDavWorker::uploadNext(void)
{
	if (m_uploads.isEmpty()) {
		for (auto it = m_records.cbegin(); it != m_records.cend(); ++it) {
			const auto id = m_heads.value(it->key);
			const auto head = m_records.value(id);
			const bool covered = head.events.copy >= it->events.copy &&
				head.events.legacyPresence >= it->events.legacyPresence &&
				head.events.erase >= it->events.erase && head.events.source >= it->events.source &&
				head.events.favorite >= it->events.favorite &&
				head.events.name >= it->events.name && head.events.position >= it->events.position;
			if (it->favoriteModified && id != it.key() && covered && m_remote.contains(id) &&
				(!m_committedOnly || m_durable.contains(id)) && !m_cleanup.contains(it.key()))
				m_cleanup.append(it.key());
		}
		cleanupNext();
		return;
	}
	const QString id = m_uploads.takeLast();
	if (!m_records.contains(id) ||
		SyncContent::expired(m_records[id], QDateTime::currentMSecsSinceEpoch())) {
		m_pending.remove(id);
		m_remote.insert(id);
		emit uploaded(id);
		uploadNext();
		return;
	}
	if (m_committedOnly && !m_durable.contains(id)) {
		uploadNext();
		return;
	}
	const QByteArray data = read(id);
	if (SyncContent::digest(data) != id) { complete(tr("Could not read an outgoing sync record.")); return; }
	// A previous PUT may have committed despite an error response. Verify
	// listed records directly instead of retransmitting the whole body.
	if (m_remote.contains(id)) { verifyUpload(id); return; }
	request("PUT", eventsPath+id+".json", data, [this,id](int status, const QByteArray &) {
		if (status != 201 && status != 204 && status != 200 && status != 412) {
			complete(tr("Could not upload a sync record (HTTP %1).").arg(status)); return;
		}
		if (status == 412) { verifyUpload(id); return; }
		confirmUpload(id);
	});
}
void WebDavWorker::verifyUpload(const QString &id)
{
	request("GET", eventsPath+id+".json", {}, [this,id](int status, const QByteArray &data) {
		if (status != 200) { complete(tr("Could not download a sync record (HTTP %1).").arg(status)); return; }
		if (SyncContent::digest(data) != id) {
			complete(tr("The downloaded record failed its integrity check.")); return;
		}
		confirmUpload(id);
	});
}
void WebDavWorker::confirmUpload(const QString &id)
{
	m_pending.remove(id);
	m_remote.insert(id);
	emit uploaded(id);
	uploadNext();
}
void WebDavWorker::cleanupNext(void)
{
	if (m_cleanup.isEmpty()) { deliver(); return; }
	removeExpired(m_cleanup.takeLast(), &WebDavWorker::cleanupNext);
}
void WebDavWorker::removeExpired(const QString &id, void (WebDavWorker::*next)(void))
{
	request("DELETE", eventsPath + id + ".json", {},
		[this, id, next](int status, const QByteArray &) {
			if (status != 200 && status != 204 && status != 404) {
				complete(tr("Could not remove expired sync data (HTTP %1).").arg(status));
				return;
			}
			forget(id);
			(this->*next)();
		});
}
void WebDavWorker::deliver(void)
{
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	for (const auto &id : m_heads) {
		const auto &record = m_records[id];
		if (SyncContent::expired(record, now) || (!m_committedOnly && m_local.contains(id)) ||
			m_delivered.contains(id))
			continue;
		SyncDelivery delivery;
		delivery.id = id;
		delivery.key = record.key;
		delivery.events = record.events;
		delivery.deleted = record.deleted;
		delivery.content.favoriteModified = record.favoriteModified;
		delivery.content.favorite = record.favorite;
		delivery.content.favoriteDetails = record.favoriteDetails;
		delivery.content.events = record.events;
		for (auto it = m_bindings.begin(); it != m_bindings.end(); ++it)
			if (it.value() == record.key) delivery.replaced.append(it.key());
		if (!record.deleted) {
			QString error;
			const auto object = QJsonDocument::fromJson(read(id)).object();
			delivery.content = SyncContent::decode(object.value("content").toObject(), &error);
			if (!error.isEmpty()) { complete(error); return; }
			delivery.content.events = record.events;
			delivery.content.time = QDateTime::fromMSecsSinceEpoch(record.copied).toUTC();
			delivery.content.favorite = record.favorite;
			delivery.content.favoriteModified = record.favoriteModified;
			delivery.content.favoriteDetails = record.favoriteDetails;
			m_bindings[delivery.content.md5] = record.key;
			delivery.content.image = {}; // Only the original encoded bytes cross back.
		}
		emit delivered(delivery);
	}
	// Local cache follows the same retention policy, including deletion markers.
	QStringList expired;
	for (auto it = m_records.cbegin(); it != m_records.cend(); ++it)
		if (SyncContent::expired(it.value(), now)) expired.append(it.key());
	for (const auto &id : expired) forget(id);
	for (auto it = m_bindings.begin(); it != m_bindings.end(); )
		it = m_heads.contains(it.value()) ? ++it : m_bindings.erase(it);
	complete();
}
void WebDavWorker::complete(const QString &error, int retryAfterMs, qint64 retryAt)
{
	// Persist upload progress once per run, including partial failures. If
	// interrupted before this write, old pending IDs are safe to retry with
	// If-None-Match and hash verification; SQL remains the durable authority.
	QString result = error;
	if (!m_probe && m_error.isEmpty() && !persistIndex()) result = m_error;
	m_running = false;
	emit finished(result, result.isEmpty(), m_probe, retryAfterMs, retryAt, m_policy.minimumPollMs());
}
