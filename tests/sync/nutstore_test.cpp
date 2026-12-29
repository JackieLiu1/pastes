#include "tests/sync/davfixture.h"
#include "tests/core/entryfixtures.h"
#include "storage/database.h"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>

// Exercise provider selection with the real hostname, but send every request
// to the loopback fixture. No DNS, credentials or remote accounts are needed.
class LoopbackNetwork final : public QNetworkAccessManager
{
public:
	LoopbackNetwork(QObject *parent, const QUrl &local)
		: QNetworkAccessManager(parent), m_local(local) {}

protected:
	QNetworkReply *createRequest(Operation operation, const QNetworkRequest &request,
		QIODevice *data) override
	{
		auto url = m_local;
		url.setPath(request.url().path());
		if (request.url().hasQuery())
			url.setQuery(request.url().query(QUrl::FullyEncoded), QUrl::StrictMode);
		auto local = request;
		local.setUrl(url);
		return QNetworkAccessManager::createRequest(operation, local, data);
	}

private:
	QUrl m_local;
};

class WebDavWorkerTestAccess
{
public:
	static void loopback(WebDavWorker *worker, const DavServer &server)
	{
		QMetaObject::invokeMethod(worker, [worker, local = server.settings().url] {
			delete worker->m_network;
			worker->m_network = new LoopbackNetwork(worker, local);
		}, Qt::BlockingQueuedConnection);
	}
};

class WebDavSyncTestAccess
{
public:
	static WebDavWorker *worker(WebDavSync &sync) { return sync.m_worker; }
	static int remaining(WebDavSync &sync) { return sync.m_timer.remainingTime(); }
};

namespace {
SyncSettings nutstore(void)
{
	return {QUrl("https://dav.jianguoyun.com/dav/"), "user", true};
}

QString journalPath(const QString &root)
{
	return QDir(root).filePath("nutstore-" + SyncContent::digest("user") + ".json");
}

QJsonObject journal(const QString &root)
{
	QFile file(journalPath(root));
	require(file.open(QIODevice::ReadOnly), "Cannot read request history");
	const auto data = file.readAll();
	require(!data.contains("user") && !data.contains("pass") && !data.contains("dav") &&
		!data.contains("private") && !data.contains("blocked"), "Journal contains private data");
	return QJsonDocument::fromJson(data).object();
}

void updateJournal(const QString &root, const QJsonObject &state)
{
	QFile file(journalPath(root));
	const auto data = QJsonDocument(state).toJson();
	require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(),
		"Cannot update request history fixture");
}

void requestCounts(void)
{
	QTemporaryDir directory;
	DavServer server;
	QList<QByteArray> methods;
	server.onRequest = [&](const QByteArray &method) { methods.append(method); };
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	for (int i = 0; i < 3; ++i) client.run();
	const auto polls = methods;
	methods.clear();
	client.run(true);
	qInfo() << "Three idle polls" << polls << "Probe" << methods;
	require(client.success && server.files.isEmpty(), "Connection probe failed or left a file");
	require(polls == QList<QByteArray>{"PROPFIND", "PROPFIND", "PROPFIND"},
		"Idle polls made unnecessary requests");
	require(methods == QList<QByteArray>{"PROPFIND", "PUT", "GET", "DELETE"},
		"The probe must check live read/write/delete without redundant MKCOL");
	const auto sent = journal(directory.path())["sent"].toArray();
	require(sent.size() == 7, "The probe and sync did not share the same counter");
	for (int i = 1; i < sent.size(); ++i)
		require(sent.at(i).toInteger() - sent.at(i-1).toInteger() >= 300,
			"Requests were sent less than 300 ms apart");

	methods.clear();
	auto settings = nutstore();
	settings.url.setHost("dav.jianguoyun.com.example.org");
	Client other(settings, directory.filePath("other"));
	WebDavWorkerTestAccess::loopback(other.worker, server);
	other.run();
	require(other.success && methods == QList<QByteArray>{"PROPFIND"},
		"An existing collection should only need one listing");
	methods.clear();
	server.responseStatus = 409;
	other.run();
	require(!other.success && methods == QList<QByteArray>{"PROPFIND"},
		"A different provider used the Nutstore conflict handling");
	server.responseStatus = 429;
	other.run();
	server.responseStatus = 0;
	other.run();
	require(other.success && journal(directory.path())["sent"].toArray().size() == 7,
		"A different provider inherited Nutstore throttling");
}

void missingFolder(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	QList<QByteArray> methods;
	server.onRequest = [&](const QByteArray &method) {
		methods.append(method);
		server.responseStatus = methods.size() == 1 ? 409 : 0;
	};
	client.capture(textEntry("new folder"));
	client.run();
	require(client.success && server.files.size() == 1 &&
			methods == QList<QByteArray>{"PROPFIND", "MKCOL", "MKCOL", "MKCOL", "PROPFIND", "PUT"},
		"Cannot bootstrap a missing folder");
	methods.clear();
	server.onRequest = [&](const QByteArray &method) {
		methods.append(method);
		server.responseStatus = method == "PROPFIND" ? 404 : 0;
	};
	client.run();
	require(!client.success && methods.size() == 5 && methods.last() == "PROPFIND",
		"Folder creation must be attempted at most once per run");
}

void restarted(const QString &root)
{
	DavServer server;
	auto settings = nutstore();
	settings.url.setPath("/dav/another-folder/");
	Client client(settings, root+"/other", "changed-password");
	WebDavWorkerTestAccess::loopback(client.worker, server);
	int requests = 0;
	server.onRequest = [&](const QByteArray &) { ++requests; };
	client.run(true);
	require(!client.success && !requests && client.error.contains("paused"),
		"New process, folder or password bypassed a blocked login");
	settings.username = "different";
	Client other(settings, root+"/separate");
	WebDavWorkerTestAccess::loopback(other.worker, server);
	other.run();
	require(requests == 1 && other.error.contains("Access denied"),
		"An unrelated login inherited another account's wait");
}

void serverCooldown(void)
{
	QTemporaryDir directory;
	DavServer server;
	const auto root = directory.path();
	QList<QByteArray> methods;
	server.onRequest = [&](const QByteArray &method) {
		methods.append(method);
		if (method == "PUT" && server.puts == 1) {
			server.responseStatus = 503;
			server.responseBody = "<s:blockedTemporarily/> private";
		}
	};
	Client client(nutstore(), root+"/cache");
	WebDavWorkerTestAccess::loopback(client.worker, server);
	client.capture(textEntry("private one"));
	client.capture(textEntry("private two"));
	const auto start = QDateTime::currentMSecsSinceEpoch();
	client.run();
	auto state = journal(root);
	require(!client.success && server.files.size() == 1 && methods.size() == 3 &&
			client.error.contains("503") && client.error.contains("Local retry time") &&
			state["until"].toInteger() >= start + 30*60000 &&
			state["until"].toInteger() <= QDateTime::currentMSecsSinceEpoch() + 30*60000,
		"An explicit limit without Retry-After did not stop the batch for 30 minutes");
	client.run(true);
	client.run();
	require(!client.success && client.error.contains("paused") && methods.size() == 3 &&
			journal(root)["sent"].toArray().size() == 3, "Local waits counted as sends");
	QProcess child;
	child.start(QCoreApplication::applicationFilePath(), {"--restart", root});
	require(child.waitForFinished(5000) && child.exitStatus() == QProcess::NormalExit &&
			child.exitCode() == 0, "Restart lost the cooldown or mixed up accounts");

	// Advance only the local deadline. The first request after expiry must
	// be read-only, including when a partial batch is waiting for upload.
	methods.clear();
	server.onRequest = [&](const QByteArray &method) { methods.append(method); };
	state["until"] = QDateTime::currentMSecsSinceEpoch()-1;
	updateJournal(root, state);
	server.responseBody = "temporary outage";
	const auto before = QDateTime::currentMSecsSinceEpoch();
	client.run();
	state = journal(root);
	require(!client.success && methods == QList<QByteArray>{"PROPFIND"} &&
			client.error.contains("temporarily unavailable") && !state["limited"].toBool() &&
			state["until"].toInteger() >= before+60000 &&
			state["until"].toInteger() <= QDateTime::currentMSecsSinceEpoch()+60000,
		"Plain 503 incorrectly restarted the full quota wait");
	state["until"] = QDateTime::currentMSecsSinceEpoch()-1;
	updateJournal(root, state);
	server.responseStatus = 0;
	client.run();
	require(client.success && server.files.size() == 2 && server.puts == 3 &&
			methods == QList<QByteArray>{"PROPFIND", "PROPFIND", "PUT"} &&
			!journal(root)["until"].toInteger(),
		"Recovery lost progress or wrote before a successful read");
}

void serverDates(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	server.responseStatus = 503;
	server.responseBody = "Too Many Requests";
	server.responseHeaders = "Date: Wed, 21 Oct 2015 07:28:00 GMT\r\n"
		"Retry-After: Wed, 21 Oct 2015 07:29:30 GMT\r\n";
	const auto start = QDateTime::currentMSecsSinceEpoch();
	client.run(true);
	const auto state = journal(directory.path());
	require(!client.success && client.error.contains("Server retry time") &&
			state["limited"].toBool() && state["until"].toInteger() >= start+90000 &&
			state["until"].toInteger() <= QDateTime::currentMSecsSinceEpoch()+90000,
		"Absolute Retry-After ignored the server clock");
}

void automaticRecovery(void)
{
	QTemporaryDir directory;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("settings"));
	DavServer server;
	MemorySecrets secrets;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.filePath("sync"));
	WebDavWorkerTestAccess::loopback(WebDavSyncTestAccess::worker(service), server);
	bool ready = false;
	QObject::connect(&history, &HistoryService::loaded, &service, [&] { ready = true; });
	history.load();
	waitUntil([&] { return ready; });
	QString error;
	require(service.save(nutstore(), "pass", &error), qPrintable(error));
	QList<QByteArray> methods;
	server.onRequest = [&](const QByteArray &method) { methods.append(method); };
	server.responseStatus = 429;
	server.responseHeaders = "Retry-After: 3\r\n";
	service.testConnection();
	waitUntil([&] { return !service.busy(); });
	const auto until = journal(directory.filePath("sync"))["until"].toInteger();
	require(service.status().contains("429") && WebDavSyncTestAccess::remaining(service) > 2000,
		"A limited probe lost the automatic retry");
	history.record(textEntry("copy during cooldown"));
	waitUntil([&] { return !history.hasInFlightWrites(); });
	require(WebDavSyncTestAccess::remaining(service) > 1800,
		"A local copy shortened the server wait");
	service.synchronize();
	waitUntil([&] { return !service.busy(); });
	require(!service.lastSuccess().isValid() && methods.size() == 1,
		"Manual sync bypassed the server wait or acknowledged a pending write");
	server.responseStatus = 0;
	server.responseHeaders.clear();
	qint64 resumed = 0;
	server.onRequest = [&](const QByteArray &method) {
		if (!resumed) resumed = QDateTime::currentMSecsSinceEpoch();
		methods.append(method);
	};
	waitUntil([&] { return service.lastSuccess().isValid() && !service.busy(); }, 8000);
	require(resumed >= until && methods.at(1) == "PROPFIND" && server.files.size() == 1 &&
			service.status() == "Up to date." && WebDavSyncTestAccess::remaining(service) > 20000,
		"Scheduled recovery skipped committed history or retained a stale error");
	service.testConnection();
	waitUntil([&] { return !service.busy(); });
	require(WebDavSyncTestAccess::remaining(service) > 0, "Testing stopped automatic sync");
}

void requestBudget(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	client.run();
	const auto root = directory.path();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	QJsonArray sent;
	for (int i = 0; i < 299; ++i) sent.append(now-100000+i*300);
	updateJournal(root, {{"sent", sent}});
	client.capture(textEntry("save for next window"));
	client.run();
	auto state = journal(root);
	require(!client.success && !server.puts && state["sent"].toArray().size() == 300 &&
			client.error.contains("local Nutstore request limit") &&
			state["until"].toInteger() > now, "Local budget overrun or silent success");
	client.run(true);
	require(!client.success && server.listings == 2, "Probe exceeded the same rolling budget");
	QJsonArray old;
	for (const auto &time : state["sent"].toArray()) old.append(time.toInteger()-31*60000);
	updateJournal(root, {{"sent", old}, {"until", now-1}});
	client.run();
	require(client.success && server.files.size() == 1 && journal(root)["sent"].toArray().size() == 2,
		"Expired request timestamps prevented the backlog from draining");
}

void serializedRequests(void)
{
	QTemporaryDir directory;
	DavServer server;
	const auto root = directory.path();
	Client first(nutstore(), root+"/first"), second(nutstore(), root+"/second");
	WebDavWorkerTestAccess::loopback(first.worker, server);
	WebDavWorkerTestAccess::loopback(second.worker, server);
	int requests = 0;
	server.onRequest = [&](const QByteArray &) { ++requests; };
	QLockFile lock(journalPath(root)+".lock");
	require(lock.tryLock(), "Cannot reserve the account for cancellation test");
	QMetaObject::invokeMethod(first.worker, [&] {
		first.worker->run(true);
		first.worker->stop();
	}, Qt::BlockingQueuedConnection);
	lock.unlock();
	server.responseStatus = 429;
	QMetaObject::invokeMethod(first.worker, [&] { first.worker->run(false); });
	QMetaObject::invokeMethod(second.worker, [&] { second.worker->run(true); });
	waitUntil([&] { return first.finished && second.finished; });
	require(!first.success && !second.success && requests == 1 &&
			journal(root)["sent"].toArray().size() == 1 &&
			first.error.contains("paused") != second.error.contains("paused"),
		"Cancelled or competing work leaked a second request through the account lock");
}

void cappedListing(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	client.capture(textEntry("already published"));
	client.run();
	require(client.success && server.files.size() == 1, "Cannot seed a published item");
	server.responseBody = "<d:multistatus xmlns:d=\"DAV:\">";
	for (int i = 0; i < 750; ++i)
		server.responseBody += "<d:response><d:href>/dav/Pastes/v1/events/" +
			QByteArray::number(i) + ".tmp</d:href></d:response>";
	server.responseBody += "</d:multistatus>";
	QList<QByteArray> methods;
	server.onRequest = [&](const QByteArray &method) {
		methods.append(method);
		server.responseStatus = method == "PROPFIND" ? 207 : 0;
	};
	bool warned = false;
	QObject::connect(client.worker, &WebDavWorker::warning, &client,
		[&](const QString &) { warned = true; });
	client.capture(textEntry("genuinely pending"));
	client.run();
	client.run();
	qInfo() << "Capped listing with one pending item, then idle" << methods;
	require(client.success && warned && server.files.size() == 2 &&
			methods == QList<QByteArray>{"PROPFIND", "PUT", "PROPFIND"},
		"A partial listing caused redundant uploads or dropped pending work");
	server.responseStatus = 0;
	server.onRequest = {};
	server.files.clear();
	warned = false;
	client.run();
	require(client.success && !warned && server.files.size() == 2,
		"A later complete listing did not restore missing files");
}

const QByteArray events = "/dav/Pastes/v1/events/";

QByteArray addRemote(DavServer &server, const QString &text)
{
	QString error;
	const auto data = SyncContent::document(SyncContent::snapshot(*textEntry(text)), false, {}, &error);
	require(error.isEmpty(), qPrintable(error));
	const auto name = SyncContent::digest(data).toLatin1()+".json";
	server.files[QString::fromLatin1(events+name)] = data;
	return name;
}

QByteArray page(const QList<QByteArray> &names)
{
	QByteArray body = "<d:multistatus xmlns:d=\"DAV:\">";
	auto add = [&](const QByteArray &name) {
		body += "<d:response><d:href>"+events+name+"</d:href></d:response>";
	};
	add({});
	for (const auto &name : names) add(name);
	return body+"</d:multistatus>";
}

void pagedListing(void)
{
	QTemporaryDir directory;
	DavServer server;
	const auto cache = directory.filePath("cache");
	require(QDir().mkpath(cache+"/events"), "Cannot create cache fixture");
	QList<QByteArray> names;
	for (int i = 0; i < 752; ++i) {
		const auto name = addRemote(server, QString("remote %1").arg(i));
		names.append(name);
		if (i == 748 || i == 749 || i == 751) continue;
		const auto data = server.files.value(QString::fromLatin1(events+name));
		QFile file(cache+"/events/"+QString::fromLatin1(name));
		require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(),
			"Cannot seed cached remote record");
	}
	Client client(nutstore(), cache);
	WebDavWorkerTestAccess::loopback(client.worker, server);
	bool warned = false;
	QObject::connect(client.worker, &WebDavWorker::warning, &client,
		[&](const QString &) { warned = true; });
	const auto second = events+"?cursor=private%2Fvalue%2B%3D&n=2";
	const auto third = events.chopped(1)+"?marker=a,b";
	QList<QByteArray> requests;
	server.onRequest = [&](const QByteArray &method) {
		server.responseHeaders.clear();
		server.responseStatus = 0;
		requests.append(method == "PROPFIND" ? server.requestTarget : method);
		if (method != "PROPFIND") return;
		server.responseStatus = 207;
		if (server.requestTarget == events) {
			server.responseBody = page(names.mid(0, 749));
			server.responseHeaders = "Link: <?cursor=private%2Fvalue%2B%3D&n=2>; rel=\"next\"\r\n";
		} else if (server.requestTarget == second) {
			server.responseBody = page({names[748], names[749]});
			server.responseHeaders = "link: <?page=1>; rel=\"prev\", <https://dav.jianguoyun.com:443"+
				third+">; title=\"a,b\"; REL = next\r\n";
		} else if (server.requestTarget == third) {
			server.responseBody = page({names[750], names[751]});
			server.responseHeaders = "Link: <?page=2>; rel=prev\r\n";
		} else server.responseStatus = 400;
	};
	client.capture(textEntry("pending during listing"));
	client.run();
	qInfo() << "Paged listing of 752 events:" << server.gets << "downloads," << server.puts << "uploads";
	require(client.success && !warned && server.gets == 3 && server.puts == 1 &&
			requests == QList<QByteArray>{events, second, third, "GET", "GET", "GET", "PUT"},
		"Page traversal missed, duplicated or prematurely repaired an event");
	require(journal(directory.path())["sent"].toArray().size() == 7,
		"A page was excluded from the shared budget");
	requests.clear();
	client.run(true);
	require(client.success && requests == QList<QByteArray>{events, "PUT", "GET", "DELETE"},
		"Testing permissions should not enumerate additional pages");
}

void invalidPage(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	client.capture(textEntry("do not upload on a partial result"));
	server.responseBody = page({addRemote(server, "do not apply a partial result")});
	server.responseStatus = 207;
	QList<QByteArray> requests;
	server.onRequest = [&](const QByteArray &method) { requests.append(method); };
	for (const auto &link : {"https://other.example/dav/Pastes/v1/events/?page=2",
			"http://dav.jianguoyun.com/dav/Pastes/v1/events/?page=2",
			"https://dav.jianguoyun.com:8443/dav/Pastes/v1/events/?page=2",
			"https://other@dav.jianguoyun.com/dav/Pastes/v1/events/?page=2",
			"/dav/other/?page=2", "?page=2#fragment", "?broken=%xx"}) {
		server.responseHeaders = QByteArray("Link: <")+link+">; rel=\"next\"\r\n";
		requests.clear();
		client.run();
		require(!client.success && requests == QList<QByteArray>{"PROPFIND"} &&
				client.deliveries.isEmpty(), "Followed an invalid next link");
	}
	server.responseHeaders = "Link: <?page=2>; rel=next\r\n";
	requests.clear();
	client.run();
	require(!client.success && requests == QList<QByteArray>{"PROPFIND", "PROPFIND"},
		"A repeated link did not stop pagination");
	for (int status : {404, 409, 207}) {
		requests.clear();
		server.onRequest = [&](const QByteArray &method) {
			requests.append(method);
			server.responseStatus = requests.size() == 1 ? 207 : status;
			server.responseBody = requests.size() == 1 ? page({}) : QByteArray("<html/>");
		};
		client.run();
		require(!client.success && requests == QList<QByteArray>{"PROPFIND", "PROPFIND"},
			"A failed next page started folder creation or used partial contents");
	}
}

void limitedPage(void)
{
	QTemporaryDir directory;
	DavServer server;
	const auto root = directory.path();
	Client client(nutstore(), root+"/cache");
	WebDavWorkerTestAccess::loopback(client.worker, server);
	const auto oldName = addRemote(server, "removed before retry");
	const auto newName = addRemote(server, "available on the last page");
	client.capture(textEntry("pending before interruption"));
	bool limited = true;
	QList<QByteArray> requests;
	server.onRequest = [&](const QByteArray &method) {
		server.responseStatus = 0;
		server.responseHeaders.clear();
		requests.append(method == "PROPFIND" ? server.requestTarget : method);
		if (method != "PROPFIND") return;
		server.responseStatus = 207;
		if (server.requestTarget == events) {
			server.responseBody = limited ? page({oldName}) : page({});
			server.responseHeaders = "Link: <?page=2>; rel=\"next\"\r\n";
		} else if (limited) {
			server.responseStatus = 429;
			server.responseHeaders = "Retry-After: 90\r\n";
		} else server.responseBody = page({newName});
	};
	client.run();
	client.run();
	auto state = journal(root);
	require(!client.success && client.deliveries.isEmpty() && state["status"].toInt() == 429 &&
			requests == QList<QByteArray>{events, events+"?page=2"},
		"Later page bypassed the shared cooldown or published a partial result");
	state["until"] = QDateTime::currentMSecsSinceEpoch()-1;
	updateJournal(root, state);
	requests.clear();
	limited = false;
	client.run();
	require(client.success && requests == QList<QByteArray>{events, events+"?page=2", "GET", "PUT"} &&
			QFile::exists(root+"/cache/events/"+QString::fromLatin1(newName)) &&
			!QFile::exists(root+"/cache/events/"+QString::fromLatin1(oldName)),
		"Recovery mixed a stale first page into the fresh listing");
}

void pagedSchedule(void)
{
	QTemporaryDir directory;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("settings"));
	DavServer server;
	MemorySecrets secrets;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	const auto root = directory.filePath("sync");
	WebDavSync service(history, secrets, root);
	WebDavWorkerTestAccess::loopback(WebDavSyncTestAccess::worker(service), server);
	bool ready = false;
	QObject::connect(&history, &HistoryService::loaded, &service, [&] { ready = true; });
	history.load();
	waitUntil([&] { return ready; });
	QString error;
	require(service.save(nutstore(), "pass", &error), qPrintable(error));
	addRemote(server, "visible only on the last page");
	int total = 9;
	int pages = 0;
	server.onRequest = [&](const QByteArray &method) {
		server.responseHeaders.clear();
		server.responseStatus = 0;
		if (method != "PROPFIND") return;
		const int number = server.requestTarget == events ? 1 : server.requestTarget.split('=').last().toInt();
		++pages;
		if (number < total) {
			server.responseStatus = 207;
			server.responseBody = page({});
			server.responseHeaders = "Link: <?page="+QByteArray::number(number+1)+">; rel=next\r\n";
		}
	};
	QJsonArray sent;
	const auto now = QDateTime::currentMSecsSinceEpoch();
	for (int i = 0; i < 292; ++i) sent.append(now-300000+i*1000);
	require(QDir().mkpath(root), "Cannot create request history fixture");
	updateJournal(root, {{"sent", sent}});
	service.synchronize();
	waitUntil([&] { return !service.busy(); }, 8000);
	require(pages == 8 && history.entries().isEmpty() && !service.lastSuccess().isValid() &&
			journal(root)["until"].toInteger() == sent.at(10).toInteger()+30*60000,
		"Budget recovery must allow a full new listing and transfer");

	// Simulate a new window and a smaller listing. The only real event is
	// on page three, so the check spans the transport and SQLite commit.
	updateJournal(root, {});
	total = 3;
	service.synchronize();
	waitUntil([&] { return !service.busy(); }, 12000);
	const auto idle = WebDavSyncTestAccess::remaining(service);
	require(service.lastSuccess().isValid() && history.entries().size() == 1 &&
			history.entries().first()->mimeData->text() == "visible only on the last page" &&
			idle > 33000 && idle < 39000, "Later page was not committed or idle polling was too frequent");
	service.testConnection();
	waitUntil([&] { return !service.busy(); });
	require(WebDavSyncTestAccess::remaining(service) > 33000,
		"A one-page connection test shortened the idle interval for a paged directory");
	history.record(textEntry("local copy after a paged sync"));
	waitUntil([&] { return !history.hasInFlightWrites(); });
	const auto local = WebDavSyncTestAccess::remaining(service);
	require(local > 0 && local < 2000, "Page count delayed a new local copy");
	qInfo() << "Three-page idle delay (ms)" << idle << "Local edit delay (ms)" << local;
}

void expiredBacklog(void)
{
	QTemporaryDir directory;
	DavServer server;
	Client client(nutstore(), directory.filePath("cache"));
	WebDavWorkerTestAccess::loopback(client.worker, server);
	client.run();
	for (int i = 0; i < 3; ++i) {
		const auto entry = textEntry(QString("expired %1").arg(i),
			QDateTime::currentDateTime().addDays(-31));
		entry->events.copy = {entry->time.toMSecsSinceEpoch(), 0, "source"};
		QString error;
		const auto bytes = SyncContent::document(SyncContent::snapshot(*entry), false, {}, &error);
		require(error.isEmpty(), qPrintable(error));
		server.files["/dav/Pastes/v1/events/"+SyncContent::digest(bytes)+".json"] = bytes;
	}
	QJsonArray sent;
	const auto now = QDateTime::currentMSecsSinceEpoch();
	for (int i = 0; i < 297; ++i) sent.append(now-100000+i*300);
	updateJournal(directory.path(), {{"sent", sent}});
	client.run();
	require(!client.success && server.files.size() == 2 && server.gets == 1,
		"Expired downloads consumed the entire budget without making progress");
	updateJournal(directory.path(), {});
	client.run();
	require(client.success && server.files.isEmpty() && server.gets == 3 &&
			client.deliveries.isEmpty(), "Expired backlog did not drain on retry");
}
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	app.setOrganizationName("PastesTests");
	app.setApplicationName("NutstoreContracts");
	if (argc == 3 && app.arguments()[1] == "--restart")
		return runTest("restart", [&] { restarted(app.arguments()[2]); });
	int failures = runTest("Nutstore polls and connection tests", requestCounts);
	failures += runTest("Nutstore creates missing directories once", missingFolder);
	failures += runTest("shared cooldown and partial batch recovery", serverCooldown);
	failures += runTest("Retry-After with a skewed server clock", serverDates);
	failures += runTest("automatic recovery with SQLite and a limited probe", automaticRecovery);
	failures += runTest("rolling local budget and backlog retry", requestBudget);
	failures += runTest("cancelled and competing requests", serializedRequests);
	failures += runTest("capped directory listings", cappedListing);
	failures += runTest("follow opaque Nutstore links and merge all pages", pagedListing);
	failures += runTest("reject invalid and cyclic Nutstore pages", invalidPage);
	failures += runTest("discard partial listings on throttling", limitedPage);
	failures += runTest("paged SQLite sync and request budget", pagedSchedule);
	failures += runTest("progress across large expired backlogs", expiredBacklog);
	return failures ? 1 : 0;
}
