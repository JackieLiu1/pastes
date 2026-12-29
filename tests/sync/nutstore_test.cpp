#include "tests/sync/davfixture.h"
#include "tests/core/entryfixtures.h"
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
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

namespace {
SyncSettings nutstore(void)
{
	return {QUrl("https://dav.jianguoyun.com/dav/"), "user", true};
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
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	int failures = runTest("Nutstore polls and connection tests", requestCounts);
	failures += runTest("Nutstore creates missing directories once", missingFolder);
	return failures ? 1 : 0;
}
