#include "tests/sync/davfixture.h"
#include "tests/core/entryfixtures.h"
#include "storage/database.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QTemporaryDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QFile>
#include <QJsonArray>

class WebDavSyncTestAccess
{
public:
	static WebDavWorker *worker(WebDavSync &service) { return service.m_worker; }
	static int nextSync(const WebDavSync &service) { return service.m_timer.remainingTime(); }
};

namespace
{
void preferences(const QString &path)
{
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, path);
}
void load(HistoryService &history)
{
	bool ready = false;
	const auto connection =
		QObject::connect(&history, &HistoryService::loaded, &history, [&] { ready = true; });
	history.load();
	waitUntil([&] { return ready; });
	QObject::disconnect(connection);
}
QList<HistoryEntry> read(Database &repository)
{
	QList<HistoryEntry> entries;
	bool ready = false;
	const auto connection = QObject::connect(&repository, &HistoryRepository::loaded, &repository,
		[&](const QList<HistoryEntry> &value) {
			entries = value;
			ready = true;
		});
	repository.load();
	waitUntil([&] { return ready; });
	QObject::disconnect(connection);
	return entries;
}
void run(WebDavSync &service)
{
	service.synchronize();
	waitUntil([&] { return !service.busy(); }, 10000);
}
void save(WebDavSync &service, const SyncSettings &settings, const QString &password = "pass")
{
	QString error;
	require(service.save(settings, password, &error), qPrintable(error));
}
qint64 sql(const QString &path, const QString &statement)
{
	// Isolated fixture connection, owned and closed on this test thread.
	const QString name = QUuid::createUuid().toString();
	qint64 result = 0;
	{
		auto database = QSqlDatabase::addDatabase("QSQLITE", name);
		database.setDatabaseName(path);
		require(database.open(), "Cannot open fault-injection fixture");
		QSqlQuery query(database);
		require(query.exec(statement), qPrintable(query.lastError().text()));
		if (query.next()) result = query.value(0).toLongLong();
	}
	QSqlDatabase::removeDatabase(name);
	return result;
}
void serviceBackoff(void)
{
	DavServer server, other;
	QTemporaryDir directory;
	preferences(directory.path()+"/preferences");
	MemorySecrets secrets;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path()+"/cache");
	load(history);
	save(service, server.settings());
	run(service);
	const auto previous = service.lastSuccess();
	const int before = server.listings;
	require(previous.isValid(), "Initial sync failed");
	server.intercept = [](const QByteArray &, const QString &, QByteArray &headers) {
		headers = "Retry-After: 180\r\n";
		return 503;
	};
	run(service);
	require(service.lastSuccess() == previous && service.status().contains("503") &&
			server.listings == before + 1 && WebDavSyncTestAccess::nextSync(service) > 175000,
		"A long Retry-After caused immediate retries or overwrote the last success");
	history.record(textEntry("copy during cooldown"));
	waitUntil([&] { return !history.hasInFlightWrites(); });
	require(WebDavSyncTestAccess::nextSync(service) > 175000 && read(repository).size() == 1,
		"A new durable copy shortened backoff or failed to commit locally");
	service.testConnection();
	run(service);
	require(!service.busy() && server.listings == before + 1 && !server.puts,
		"Manual actions ignored a server-requested cooldown");

	save(service, other.settings());
	other.intercept = [](const QByteArray &, const QString &, QByteArray &headers) {
		headers = "Date: Sun, 06 Nov 1994 08:49:37 GMT\r\n"
			"Retry-After: Sun, 06 Nov 1994 08:53:37 GMT\r\n";
		return 429;
	};
	service.testConnection();
	waitUntil([&] { return !service.busy(); });
	require(service.status().contains("429") && !service.lastSuccess().isValid() &&
			other.listings == 1 && WebDavSyncTestAccess::nextSync(service) > 235000,
		"Account change leaked a deadline or the probe ignored a server-relative HTTP date");
}

void switchDuringRetry(void)
{
	DavServer first, second;
	QTemporaryDir directory;
	preferences(directory.path()+"/preferences");
	MemorySecrets secrets;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path()+"/cache");
	load(history);
	save(service, first.settings());
	first.intercept = [](const QByteArray &, const QString &, QByteArray &) { return 503; };
	service.synchronize();
	waitUntil([&] { return first.listings == 1; });
	QElapsedTimer elapsed;
	elapsed.start();
	waitUntil([&] { return elapsed.elapsed() >= 100; });
	require(service.busy(), "Worker did not enter the short retry delay");
	save(service, second.settings());
	second.intercept = [&](const QByteArray &, const QString &, QByteArray &headers) {
		if (second.listings != 1) return 0;
		headers = "Retry-After: 2\r\n";
		return 429;
	};
	elapsed.restart();
	run(service);
	require(first.listings == 1 && second.listings == 2 && service.lastSuccess().isValid() &&
			elapsed.elapsed() >= 2000,
		"A delayed request crossed accounts or retried before the server's deadline");
}

void uncertainUpload(void)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path()+"/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path()+"/cache");
	load(history);
	save(service, server.settings());
	history.record(textEntry("stored before 503"));
	server.failAfterPut = true;
	run(service);
	require(!service.lastSuccess().isValid() && service.status().contains("503") &&
			server.puts == 1 && server.files.size() == 1 &&
			sql(path, "select count(*) from sync_sent") == 0 &&
			WebDavSyncTestAccess::nextSync(service) > 55000,
		"An uncertain upload was replayed, acknowledged or reported as successful");
	server.failAfterPut = false;
	server.intercept = [](const QByteArray &method, const QString &, QByteArray &) {
		return method == "GET" ? 503 : 0;
	};
	run(service);
	require(service.status().contains("503") && server.gets == 2 && server.puts == 1 &&
			sql(path, "select count(*) from sync_sent") == 0 &&
			WebDavSyncTestAccess::nextSync(service) > 115000,
		"Failed verification lost its HTTP error, repeated the PUT or failed to extend backoff");
	server.intercept = {};
	server.corrupt = true;
	run(service);
	require(!service.lastSuccess().isValid() && sql(path, "select count(*) from sync_sent") == 0,
		"The filename alone was trusted as an acknowledgement");
	server.corrupt = false;
	run(service);
	require(service.lastSuccess().isValid() && server.puts == 1 && server.gets == 4 &&
			sql(path, "select count(*) from sync_sent") == 1 &&
			WebDavSyncTestAccess::nextSync(service) <= 30000,
		"The verified upload did not settle without a duplicate PUT");
	service.testConnection();
	waitUntil([&] { return !service.busy(); });
	require(WebDavSyncTestAccess::nextSync(service) > 0 && server.files.size() == 1,
		"Testing the connection stopped automatic sync or left its temporary file");
}

void databaseThenWire()
{
	QTemporaryDir directory;
	const auto captured = (QDateTime::currentSecsSinceEpoch() - 10) * 1000 + 123;
	auto original = textEntry("persist then bootstrap", QDateTime::fromMSecsSinceEpoch(captured));
	QImage icon(8, 8, QImage::Format_ARGB32);
	icon.fill(Qt::green);
	original->events.copy = {captured, 3, "source-device"};
	observeIcon(original, icon, original->events.copy);
	{
		Database repository(directory.filePath("history.db"));
		repository.insert(original);
	}
	Database repository(directory.filePath("history.db"));
	const auto entries = read(repository);
	require(entries.size() == 1, "Missing saved entry");
	const auto value = SyncContent::snapshot(*entries.first());
	QString error;
	const auto bytes = SyncContent::document(value, false, {}, &error);
	const auto record = SyncContent::parse(bytes, &error);
	require(error.isEmpty() && record.copied == captured &&
			record.events.source == original->events.source && value.time == original->time &&
			value.icon == icon,
		"Database-to-wire roundtrip changed precision or provenance");
}
void accountSwitchEmptyHistory()
{
	DavServer first, second;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	auto remote = textEntry("second account remote");
	Client seed(second.settings(), directory.path() + "/seed");
	seed.capture(remote, true);
	seed.run();
	require(seed.success, "Seed failed");
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	history.record(textEntry("first account local"));
	save(service, first.settings());
	run(service);
	history.remove(history.entries().first()->id);
	save(service, second.settings());
	run(service);
	run(service);
	require(history.entries().size() == 1 && history.entries().first()->md5 == remote->md5 &&
			read(repository).size() == 1,
		"Account switch rejected unrelated remote history");
}
void localCacheWithoutProjection()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const QString database = directory.filePath("history.db");
	{
		Database repository(database);
		HistoryService history(repository);
		WebDavSync service(history, secrets, directory.path() + "/cache");
		load(history);
		history.record(textEntry("durable local cache recovery"));
		save(service, server.settings());
		run(service);
		require(!server.files.isEmpty(), "Seed upload failed");
	}
	require(QFile::remove(database), "Cannot simulate missing history database");
	server.files.clear(); // Recovery must work from the retained cache as well.
	Database repository(database);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	run(service);
	run(service);
	require(
		history.entries().size() == 1 && read(repository).size() == 1 && !server.files.isEmpty(),
		"Locally originated cache was not durably restored and republished");
}
void offlineCopyAfterObservedDelete()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	auto original = textEntry("offline explicit recopy", QDateTime::currentDateTime().addSecs(-10));
	const qint64 ahead = QDateTime::currentMSecsSinceEpoch() + 60000;
	const QJsonObject marker{{"version", 1},
		{"key", SyncContent::key(SyncContent::snapshot(*original))}, {"modified", ahead},
		{"deleted", true}};
	const auto bytes = SyncContent::bytes(marker);
	server.files["/Pastes/v1/events/" + SyncContent::digest(bytes) + ".json"] = bytes;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	history.record(original);
	save(service, server.settings());
	run(service);
	require(history.entries().isEmpty(), "Remote deletion setup failed");
	auto disabled = server.settings();
	disabled.enabled = false;
	save(service, disabled, {});
	history.record(textEntry("offline explicit recopy"));
	const auto copy = history.entries().first()->events.copy;
	require(copy > EventVersion::legacy(ahead),
		"Local operation did not advance the observed remote clock");
	save(service, server.settings(), {});
	run(service);
	run(service);
	require(history.entries().size() == 1 && read(repository).size() == 1,
		"Old deletion removed a causally later offline copy");
}
void lateIconAfterDeletion()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	Database firstDb(directory.filePath("first.db"));
	HistoryService first(firstDb);
	WebDavSync firstSync(first, secrets, directory.path() + "/first-cache");
	load(first);
	first.record(textEntry("late icon after deletion"), 10);
	save(firstSync, server.settings());
	run(firstSync);
	Database secondDb(directory.filePath("second.db"));
	HistoryService second(secondDb);
	WebDavSync secondSync(second, secrets, directory.path() + "/second-cache");
	load(second);
	run(secondSync);
	require(second.entries().size() == 1, "Second device did not receive the copy");
	second.remove(second.entries().first()->id);
	run(secondSync);
	QImage icon(8, 8, QImage::Format_ARGB32);
	icon.fill(Qt::blue);
	first.setSourceIcon(10, icon);
	first.setFavorite(first.entries().first()->id, true);
	run(firstSync);
	run(secondSync);
	Client fresh(server.settings(), directory.path() + "/observer");
	fresh.run();
	require(first.entries().isEmpty() && second.entries().isEmpty() && read(firstDb).isEmpty() &&
			fresh.success && fresh.deliveries.size() == 1 && fresh.deliveries.first().deleted,
		"Late icon metadata resurrected deleted content");
}
void databaseFailureAcknowledged()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	Client seed(server.settings(), directory.path() + "/seed");
	seed.capture(textEntry("failed remote persistence"), true);
	seed.run();
	require(seed.success, "Seed failed");
	const auto path = directory.filePath("history.db");
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	sql(path,
		"create trigger reject_item before insert on item begin select raise(ABORT,'injected "
		"write failure'); end");
	int failures = 0;
	QList<bool> results;
	QObject::connect(&service, &SyncService::syncFinished, &service,
		[&](bool success) { results.append(success); });
	QObject::connect(&repository, &HistoryRepository::commitFailed, &repository,
		[&](quint64, const QString &) { ++failures; });
	save(service, server.settings());
	run(service);
	require(failures > 0 && !service.lastSuccess().isValid() &&
			sql(path, "select count(*) from sync_applied") == 0 &&
			sql(path, "select count(*) from sync_events") == 0,
		"Failed SQL transaction was acknowledged or journaled as committed");
	const int previous = failures;
	run(service);
	require(failures > previous && !service.lastSuccess().isValid(),
		"Failed application was not retried");
	sql(path, "drop trigger reject_item");
	run(service);
	run(service);
	require(results == QList<bool>{false, false, true, true},
		"Sync feedback ignored a failed transaction or reported a retry twice");
	require(service.lastSuccess().isValid() && read(repository).size() == 1 &&
			sql(path, "select count(*) from sync_applied") > 0,
		"Successful retry did not commit history before acknowledgement");
}
void restoredAcknowledgements(void)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path()+"/preferences");
	MemorySecrets secrets;
	Client seed(server.settings(), directory.path()+"/seed");
	auto item = HistoryEntry::create();
	item->mimeData = std::make_unique<QMimeData>();
	QImage image(320, 200, QImage::Format_ARGB32);
	image.fill(Qt::green);
	item->mimeData->setImageData(image);
	item->md5 = ClipboardContent::fingerprint(*item->mimeData);
	item->time = QDateTime::currentDateTime();
	seed.capture(item);
	seed.run();
	require(seed.success, "Image seed failed");
	const auto path = directory.filePath("history.db");
	for (int session = 0; session < 2; ++session) {
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, directory.path()+"/cache");
		int deliveries = 0;
		QObject observer;
		QObject::connect(WebDavSyncTestAccess::worker(service), &WebDavWorker::delivered,
			&observer, [&](const SyncDelivery &) { ++deliveries; });
		load(history);
		if (!session) save(service, server.settings());
		for (int round = 0; round < 3; ++round) {
			deliveries = 0;
			run(service);
			require(service.lastSuccess().isValid() && history.entries().size() == 1 &&
					sql(path, "select count(*) from sync_applied") > 0,
				"Image was not durably applied");
			require(deliveries == (!session && !round ? 1 : 0),
				"Already committed image was decoded and delivered again after restart");
		}
		if (!session) continue;
		auto disabled = server.settings();
		disabled.enabled = false;
		save(service, disabled, {});
		save(service, server.settings(), {});
		deliveries = 0;
		run(service);
		require(deliveries == 0, "Re-enabling sync lost durable acknowledgements");
		seed.capture(textEntry("new content after acknowledgement restore"));
		seed.run();
		run(service);
		require(deliveries > 0 && history.entries().size() == 2 && read(repository).size() == 2,
			"Restored acknowledgements suppressed new remote content");
	}
}
void cachedOutboxOnRestart(void)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto settings = server.settings();
	const auto path = directory.filePath("history.db");
	const auto cache = directory.filePath("cache");
	const auto account = SyncContent::digest(
		settings.url.toEncoded() + QByteArray(1, '\0') + settings.username.toUtf8());
	const QDir events(cache + '/' + account + "/events");
	{
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, cache);
		load(history);
		history.record(textEntry("cached outbox entry"));
		history.record(textEntry("other outbox entry"));
		save(service, settings);
		run(service);
		require(service.lastSuccess().isValid() && server.files.size() == 2,
			"Could not seed committed cache entries");
	}
	const auto files = events.entryList({"*.json"}, QDir::Files);
	require(files.size() == 2, "Unexpected cached outbox size");
	for (bool missing : {false, true}) {
		if (missing)
			require(QFile::remove(events.filePath(files.first())), "Could not drop cached body");
		server.files.clear();
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, cache);
		QList<SyncContent::JournalRecord> rows;
		QObject observer;
		QObject::connect(&history, &HistoryService::outboxLoaded, &observer,
			[&](const QString &, quint64, const QList<SyncContent::JournalRecord> &records) {
				if (rows.isEmpty()) rows = records;
			});
		load(history);
		run(service);
		require(rows.size() == 2 && service.lastSuccess().isValid() && server.files.size() == 2,
			"Missing server history was not restored from committed entries");
		for (const auto &row : rows) {
			const bool needed = missing && row.id + ".json" == files.first();
			const bool supplied = !row.document.isEmpty();
			require(!row.pending && supplied == needed,
				"Restart failed to request exactly the missing outbox body");
			require(SyncContent::digest(server.files.value("/Pastes/v1/events/" + row.id + ".json")) == row.id,
				"Recovered outbox content changed");
		}
	}
}
void outboxBatchRetry(void)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.filePath("cache"));
	load(history);
	for (int i = 0; i < 5; ++i)
		history.record(textEntry(QString(1024 * 1024, QChar('a' + i))));
	waitUntil([&] { return !history.hasInFlightWrites(); }, 10000);
	require(sql(path, "select count(*) from sync_events") == 5, "Missing batch fixture");

	QSet<QString> bodies;
	bool repeated = false, partial = false;
	QObject observer;
	QObject::connect(&history, &HistoryService::outboxLoaded, &observer,
		[&](const QString &, quint64, const QList<SyncContent::JournalRecord> &rows, bool more) {
			partial |= more;
			for (const auto &row : rows) {
				if (row.document.isEmpty()) continue;
				repeated |= bodies.contains(row.id);
				bodies.insert(row.id);
			}
		});
	// Make the final confirmation query fail after the first cache batch.
	sql(path, "alter table sync_applied rename to held_applied");
	save(service, server.settings());
	run(service);
	require(partial && !bodies.isEmpty() && bodies.size() < 5 &&
			!service.lastSuccess().isValid() && !server.listings && !server.puts,
		"An incomplete SQL outbox reached the network");
	sql(path, "alter table held_applied rename to sync_applied");
	run(service);
	require(service.lastSuccess().isValid() && !repeated && bodies.size() == 5 &&
			server.files.size() == 5 && sql(path, "select count(*) from sync_sent") == 5,
		"Retry lost a batch or fetched bodies already accepted by the cache");
}
void freshLocalIconAfterAheadClock()
{
	QTemporaryDir directory;
	const auto path = directory.filePath("history.db");
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	EventVersion old;
	{
		Database repository(path);
		HistoryService history(repository);
		load(history);
		auto remote = textEntry("known ahead icon", QDateTime::fromMSecsSinceEpoch(now + 60000));
		remote->events.copy = {now + 60000, 0, "remote"};
		QImage icon(8, 8, QImage::Format_ARGB32);
		icon.fill(Qt::blue);
		observeIcon(remote, icon, remote->events.copy);
		history.mergeSynced(remote, {});
		old = remote->events.source;
	}
	Database repository(path);
	HistoryService history(repository);
	load(history);
	auto fresh = textEntry("known ahead icon", QDateTime::fromMSecsSinceEpoch(now));
	QImage icon(8, 8, QImage::Format_ARGB32);
	icon.fill(Qt::green);
	fresh->icon = icon;
	history.record(fresh);
	require(history.entries().first()->icon == icon && fresh->events.source > old &&
			read(repository).first()->icon == icon,
		"Older wall-clock-ahead icon overrode a later native observation after restart");
}
void localCacheWriteRetry(bool indexFailure)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto database = directory.filePath("history.db");
	Database repository(database);
	HistoryService history(repository);
	const auto cache = directory.path() + "/cache";
	WebDavSync service(history, secrets, cache);
	load(history);
	history.record(textEntry("saved before cache failure"));
	const auto settings = server.settings();
	save(service, settings);
	run(service);
	require(service.lastSuccess().isValid() && server.files.size() == 1,
		"Initial cache write fixture did not synchronize");
	const auto previousSuccess = service.lastSuccess();
	const auto account = SyncContent::digest(
		settings.url.toEncoded() + QByteArray(1, '\0') + settings.username.toUtf8());
	QDir accountDirectory(cache + '/' + account);
	const QString target = indexFailure ? QStringLiteral("index.json") : QStringLiteral("events");
	const QString held = target + ".held";
	require(accountDirectory.rename(target, held), "Could not preserve the cache failure fixture");
	if (indexFailure)
		require(accountDirectory.mkdir(target), "Could not block the temporary index target");
	else {
		QFile blocker(accountDirectory.filePath(target));
		require(blocker.open(QIODevice::WriteOnly), "Could not block the temporary record directory");
	}
	history.record(textEntry("first record during cache failure"));
	history.record(textEntry("queued behind the failed cache write"));
	waitUntil([&] { return !history.hasInFlightWrites(); });
	run(service);
	require(service.lastSuccess() == previousSuccess && server.files.size() == 1 &&
		service.status().contains(indexFailure ? "Could not save the local sync index."
			: "Could not save a sync record."),
		"A cache write failure was reported as a successful synchronization");
	const bool removed = indexFailure ? accountDirectory.rmdir(target)
		: QFile::remove(accountDirectory.filePath(target));
	require(removed && accountDirectory.rename(held, target),
		"Could not release the temporary cache write failure");
	run(service);
	require(service.lastSuccess() > previousSuccess && service.status() == "Up to date." &&
		read(repository).size() == 3 && server.files.size() == 3,
		"Cache write retry retained its old error or skipped a committed SQL record");
	Client observer(settings, directory.path() + "/observer");
	observer.run();
	require(observer.success && observer.deliveries.size() == 3,
		"A fresh device could not recover every record after cache write retry");
}
void atomicReplacementAndOfflineOutbox()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	QImage old(8, 8, QImage::Format_ARGB32);
	old.fill(Qt::blue);
	{
		Database repository(path);
		HistoryService history(repository);
		load(history);
		auto item = textEntry("atomic replacement");
		item->icon = old;
		history.record(item);
		require(read(repository).size() == 1, "Initial SQL commit failed");
		sql(path,
			"create trigger reject_item before insert on item begin select "
			"raise(ABORT,'replace failure'); end");
		QImage icon(8, 8, QImage::Format_ARGB32);
		icon.fill(Qt::green);
		auto newer = textEntry("atomic replacement");
		newer->icon = icon;
		history.record(newer);
		waitUntil([&] { return history.hasPersistenceFailures(); });
		require(read(repository).first()->icon == old &&
				sql(path, "select count(*) from sync_events") == 1,
			"Failed replacement lost its old row or published the failed new state");
		sql(path, "drop trigger reject_item");
		history.retryPersistence();
		waitUntil([&] { return !history.hasPersistenceFailures(); });
		require(read(repository).first()->icon == icon, "Retry failed to replace atomically");
	}
	// No sync service existed when those operations were committed.
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/fresh-cache");
	load(history);
	save(service, server.settings());
	run(service);
	Client observer(server.settings(), directory.path() + "/observer");
	observer.run();
	require(observer.success && observer.deliveries.size() == 1 &&
			observer.deliveries.first().content.icon.pixelColor(0, 0) == QColor(Qt::green),
		"Committed outbox did not survive restart without a worker cache");
}

void colorImageReplacementAcrossLayers(bool samePath = false)
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("color-images.db");
	const auto now = QDateTime::currentDateTime();
	auto makeImage = [&](bool srgb) {
		auto entry = textEntry("");
		entry->mimeData->setImageData(colorSpaceImage(srgb));
		entry->mimeData->setUrls({QUrl::fromLocalFile(samePath ? "/tmp/shared-source.png" :
			(srgb ? "/tmp/new-source.png" : "/tmp/old-source.png"))});
		entry->mimeData->setData("application/source-details", srgb ? "latest source" : "old source");
		entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
		entry->time = srgb ? now : now.addSecs(-1);
		entry->icon = QImage(8, 8, QImage::Format_ARGB32);
		entry->icon.fill(srgb ? Qt::red : Qt::blue);
		return entry;
	};
	QHash<QString, QByteArray> oldRemoteRecords;
	EventVersion replacementCopy;
	{
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, directory.path() + "/cache");
		load(history);
		history.record(makeImage(false));
		require(read(repository).size() == 1, "Initial color image did not commit");
		save(service, server.settings()); run(service);
		oldRemoteRecords = server.files;
		require(oldRemoteRecords.size() == 1, "Initial image did not reach the fake WebDAV server");
		auto disabled = server.settings(); disabled.enabled = false;
		save(service, disabled);
		sql(path, "create trigger reject_color before insert on item begin select raise(ABORT,'color replacement failure'); end");
		const auto latest = makeImage(true);
		history.record(latest, 77);
		replacementCopy = latest->events.copy;
		waitUntil([&] { return history.hasPersistenceFailures(); });
		const auto unchanged = read(repository);
		require(unchanged.size() == 1 &&
			qvariant_cast<QImage>(unchanged.first()->mimeData->imageData()).colorSpace() == QColorSpace(QColorSpace::DisplayP3) &&
			sql(path, "select count(*) from sync_events") == 1,
			"Failed image replacement committed an old-key tombstone or lost the previous payload");
		sql(path, "drop trigger reject_color");
		history.retryPersistence();
		waitUntil([&] { return !history.hasPersistenceFailures(); });
		const auto stored = read(repository);
		require(stored.size() == 1 && stored.first()->events.copy == replacementCopy,
			"Retry failed to commit the replacement copy");
		require(stored.first()->mimeData->data("application/source-details") == "latest source" &&
			stored.first()->icon.pixelColor(0, 0) == QColor(Qt::red),
			"Retry lost the latest image formats or source");
		require(qvariant_cast<QImage>(stored.first()->mimeData->imageData())
			.convertToFormat(QImage::Format_RGBA8888) == colorSpaceImage(true),
			"Retry changed the replacement image pixels");
		require(sql(path, "select count(*) from sync_events") == 2,
			"Retry did not retire the old image identity atomically");
	}
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/fresh-cache");
	load(history);
	require(history.entries().size() == 1 && history.entries().first()->events.copy == replacementCopy,
		"Disabled-sync restart retained the old image variant");
	save(service, server.settings()); run(service); run(service);
	Database peerRepository(directory.filePath("peer.db"));
	HistoryService peer(peerRepository);
	WebDavSync peerService(peer, secrets, directory.path() + "/peer-cache");
	load(peer); run(peerService); run(peerService);
	require(peer.entries().size() == 1 && peer.entries().first()->events.copy == replacementCopy &&
		qvariant_cast<QImage>(peer.entries().first()->mimeData->imageData())
			.convertToFormat(QImage::Format_RGBA8888) == colorSpaceImage(true) &&
		peer.entries().first()->icon.pixelColor(0, 0) == QColor(Qt::red),
		"A fresh peer received both color variants or lost the latest source");
	history.remove(history.entries().first()->id);
	run(service); run(peerService);
	for (auto it = oldRemoteRecords.cbegin(); it != oldRemoteRecords.cend(); ++it)
		server.files.insert(it.key(), it.value()); // Replay the original source after deletion.
	run(peerService); run(peerService);
	require(peer.entries().isEmpty() && read(peerRepository).isEmpty(),
		"Replaying the retired color variant revived a deleted image");
	Client observer(server.settings(), directory.path() + "/observer");
	observer.run();
	require(observer.success && observer.deliveries.size() == 2 &&
		observer.deliveries[0].deleted && observer.deliveries[1].deleted,
		"The old image identity remained live after replacement and deletion");
	const auto copiedAgain = makeImage(false);
	history.record(copiedAgain);
	run(service); run(peerService);
	require(peer.entries().size() == 1 && peer.entries().first()->events.copy == copiedAgain->events.copy,
		"Retiring an image identity blocked a genuinely new copy of that variant");
}

void staleColorReplacementRollsBack()
{
	QTemporaryDir directory;
	const auto path = directory.filePath("stale-color.db");
	Database repository(path);
	HistoryService history(repository);
	load(history);
	const auto now = QDateTime::currentMSecsSinceEpoch();
	auto newer = textEntry("");
	newer->mimeData->setImageData(colorSpaceImage());
	newer->md5 = ClipboardContent::fingerprint(*newer->mimeData);
	newer->time = QDateTime::fromMSecsSinceEpoch(now);
	newer->events.copy = {now, 2, "durable"};
	history.record(newer);
	const auto original = read(repository);
	require(original.size() == 1 && !original.first()->contentKey.isEmpty(), "Newer durable image missing");
	auto stale = textEntry("");
	stale->mimeData->setImageData(colorSpaceImage(true));
	stale->md5 = ClipboardContent::fingerprint(*stale->mimeData);
	stale->time = QDateTime::fromMSecsSinceEpoch(now);
	stale->events.copy = {now, 1, "stale"};
	bool failed = false;
	QObject::connect(&repository, &HistoryRepository::commitFailed, &repository,
		[&](quint64, const QString &) { failed = true; });
	HistoryWrite write;
	write.removed = {newer->md5};
	write.retiredImageKeys = {original.first()->contentKey};
	repository.save(stale, write);
	waitUntil([&] { return failed; });
	const auto kept = read(repository);
	require(kept.size() == 1 && kept.first()->events.copy == newer->events.copy &&
		kept.first()->contentKey == original.first()->contentKey &&
		sql(path, "select count(*) from sync_events") == 1,
		"A stale replacement removed newer durable pixels or journaled its retirement");
}
void disabledFavoriteRestart()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	{
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, directory.path() + "/cache");
		load(history);
		history.record(textEntry("offline favorite"));
		save(service, server.settings());
		run(service);
		auto disabled = server.settings();
		disabled.enabled = false;
		save(service, disabled, {});
		const auto item = history.entries().first();
		history.setFavorite(item->id, true);
		history.setFavoriteName(item->id, "offline name");
		require(read(repository).first()->favoriteDetails.name == "offline name",
			"Offline favorite did not reach SQL");
	}
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	save(service, server.settings(), {});
	run(service);
	Client observer(server.settings(), directory.path() + "/observer");
	observer.run();
	require(observer.success && observer.deliveries.size() == 1 &&
			observer.deliveries.first().content.favorite &&
			observer.deliveries.first().content.favoriteDetails.name == "offline name",
		"Disabled favorite journal did not survive restart");
}
void favoriteDeleteUndoAndRecopy()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	Database firstDb(directory.filePath("first.db"));
	HistoryService first(firstDb);
	WebDavSync firstSync(first, secrets, directory.path() + "/first-cache");
	load(first);
	first.record(textEntry("deleted favorite"));
	const auto item = first.entries().first();
	first.setFavorite(item->id, true);
	first.setFavoriteName(item->id, "saved name");
	save(firstSync, server.settings());
	run(firstSync);
	Database secondDb(directory.filePath("second.db"));
	HistoryService second(secondDb);
	WebDavSync secondSync(second, secrets, directory.path() + "/second-cache");
	load(second);
	run(secondSync);
	first.remove(item->id);
	run(firstSync);
	run(firstSync);
	run(secondSync);
	require(second.entries().isEmpty(), "Favorite deletion did not converge");
	first.undo();
	run(firstSync);
	run(secondSync);
	require(second.entries().size() == 1 && second.entries().first()->favorite &&
			second.entries().first()->favoriteDetails.name == "saved name",
		"Undo did not restore favorite metadata after deletion compaction");
	first.remove(first.entries().first()->id);
	run(firstSync);
	run(firstSync);
	run(secondSync);
	first.record(textEntry("deleted favorite"));
	run(firstSync);
	run(secondSync);
	require(second.entries().size() == 1 && !second.entries().first()->favorite &&
			second.entries().first()->favoriteDetails.name.isEmpty(),
		"A new copy inherited metadata cleared by deletion");
}
void legacyUndoAcrossLayers()
{
	for (int version : {1, 2, 3}) for (bool cachedDelete : {false, true}) {
		DavServer server;
		QTemporaryDir directory;
		preferences(directory.path() + "/preferences");
		MemorySecrets secrets;
		const auto settings = server.settings();
		const auto account = SyncContent::digest(
			settings.url.toEncoded() + QByteArray(1, '\0') + settings.username.toUtf8());
		const auto cache = directory.path() + "/cache";
		const auto path = directory.filePath("history.db");
		const qint64 copied = QDateTime::currentMSecsSinceEpoch() - 23LL * 86400000 + 123;
		const qint64 erased = copied + 86400000;
		auto original = textEntry("legacy restored history", QDateTime::fromMSecsSinceEpoch(copied));
		if (version == 2) {
			QImage image(24, 16, QImage::Format_ARGB32);
			image.fill(Qt::green);
			original->mimeData = std::make_unique<QMimeData>();
			original->mimeData->setImageData(image);
			original->md5 = ClipboardContent::fingerprint(*original->mimeData);
		}
		QString error;
		const auto portable = SyncContent::snapshot(*original);
		const auto payload = SyncContent::encode(portable, &error);
		const auto key = SyncContent::key(SyncContent::decode(payload, &error));
		require(error.isEmpty(), qPrintable(error));
		QJsonObject live{{"version", version}, {"key", key}, {"modified", copied},
			{"copied", copied}, {"deleted", false}, {"content", payload}, {"favorite", false}};
		if (version == 3) {
			live["favoriteName"] = "";
			live["favoriteNameModified"] = 0;
			live["favoritePosition"] = 0;
			live["favoritePositionModified"] = 0;
		}
		auto marker = live;
		marker["modified"] = erased;
		marker["deleted"] = true;
		marker.remove("copied");
		marker.remove("content");
		auto restored = live;
		restored["modified"] = erased + 1103;
		for (const auto &object : {live, restored}) {
			const auto bytes = SyncContent::bytes(object);
			server.files["/Pastes/v1/events/" + SyncContent::digest(bytes) + ".json"] = bytes;
		}
		const auto markerBytes = SyncContent::bytes(marker);
		const auto markerId = SyncContent::digest(markerBytes);
		if (cachedDelete) {
			const auto accountCache = cache + "/" + account;
			require(QDir().mkpath(accountCache + "/events"), "Cannot create legacy cache fixture");
			QFile record(accountCache + "/events/" + markerId + ".json");
			require(record.open(QIODevice::WriteOnly) && record.write(markerBytes) == markerBytes.size(),
				"Cannot seed cached legacy deletion");
			record.close();
			QFile index(accountCache + "/index.json");
			const auto bytes = SyncContent::bytes({{"local", QJsonArray{markerId}}});
			require(index.open(QIODevice::WriteOnly) && index.write(bytes) == bytes.size(),
				"Cannot seed legacy cache index");
		} else
			server.files["/Pastes/v1/events/" + markerId + ".json"] = markerBytes;
		EventState migrated;
		{
			Database repository(path);
			HistoryService history(repository);
			WebDavSync service(history, secrets, cache);
			load(history);
			// Reproduce a previous upgrade that already committed the wrong tombstone.
			auto hidden = portable;
			hidden.events.copy = EventVersion::legacy(copied);
			hidden.events.erase = EventVersion::legacy(erased);
			hidden.events.erasedAt = erased;
			history.applySynced({}, {}, hidden.events, key, account, "old-migration", hidden);
			require(read(repository).isEmpty() && sql(path, "select count(*) from sync_events") == 1,
				"Cannot seed the previously migrated deletion");
			save(service, settings);
			run(service);
			run(service);
			require(service.lastSuccess().isValid() && history.entries().size() == 1,
				"Legacy undo was removed while merging WebDAV, cache and SQL state");
			const auto entry = history.entries().first();
			migrated = entry->events;
			const auto stored = read(repository);
			require(stored.size() == 1 && entry->time == original->time &&
					stored.first()->time == original->time && !migrated.deleted() &&
					migrated.copy == EventVersion::legacy(copied) &&
					stored.first()->events.json() == migrated.json(),
				"Migrated presence or original copy milliseconds did not reach SQL");
			const auto content = SyncContent::decode(
				SyncContent::encode(SyncContent::snapshot(*stored.first()), &error), &error);
			require(error.isEmpty() && SyncContent::key(content) == key,
				"Legacy migration changed text or image content");
		}
		require(QDir(cache).removeRecursively(), "Cannot remove temporary transport cache");
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, cache);
		load(history);
		require(history.entries().size() == 1 &&
				history.entries().first()->events.json() == migrated.json(),
			"SQL restart lost the migrated presence");
		run(service);
		run(service);
		require(service.lastSuccess().isValid() && history.entries().size() == 1 &&
				history.entries().first()->time == original->time,
			"Restart or legacy replay removed restored history");
		history.remove(history.entries().first()->id);
		run(service);
		run(service);
		Client observer(settings, directory.path() + "/observer");
		observer.run();
		require(observer.success && observer.deliveries.size() == 1 &&
				observer.deliveries.first().deleted && history.entries().isEmpty() &&
				read(repository).isEmpty(),
			"Legacy replay revived a later native deletion");
	}
}
void staleSnapshotsRespectDurableProjection()
{
	QTemporaryDir directory;
	Database repository(directory.filePath("history.db"));
	HistoryService history(repository);
	load(history);
	const qint64 now = QDateTime::currentMSecsSinceEpoch();
	QImage pixels(24, 16, QImage::Format_ARGB32);
	pixels.fill(Qt::blue);
	auto imageEntry = [&](const QString &path, EventVersion version) {
		auto entry = HistoryEntry::create();
		entry->mimeData = std::make_unique<QMimeData>();
		entry->mimeData->setImageData(pixels);
		entry->mimeData->setUrls({QUrl::fromLocalFile(path)});
		entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
		entry->time = QDateTime::fromMSecsSinceEpoch(now);
		entry->events.copy = version;
		return entry;
	};
	auto delayed = imageEntry("/tmp/old-copy.png", {now, 0, "capture"});
	auto remote = imageEntry("/tmp/new-copy.png", {now, 1, "remote"});
	history.mergeSynced(remote, {});
	require(read(repository).size() == 1, "Initial projection missing");
	history.record(cloneEntry(*delayed));
	require(
		history.entries().first() == remote, "A delayed capture rewound a newer in-memory copy");
	// Exercise the storage boundary directly with a differently normalized MD5.
	repository.save(delayed, {{remote->md5}, false, true, {}, {}, {}});
	auto stored = read(repository);
	require(stored.size() == 1 && stored.first()->events.copy == remote->events.copy &&
			stored.first()->mimeData->urls() == remote->mimeData->urls(),
		"SQL replaced newer native formats with a stale snapshot");
	QString error;
	const auto portable = SyncContent::snapshot(*remote);
	const auto key =
		SyncContent::key(SyncContent::decode(SyncContent::encode(portable, &error), &error));
	auto tomb = portable;
	tomb.events.erase = {now, 2, "deleter"};
	tomb.events.erasedAt = now;
	tomb.events.favorite = tomb.events.name = tomb.events.position = tomb.events.erase;
	tomb.favorite = false;
	tomb.favoriteDetails = {};
	history.applySynced({}, {remote->md5}, tomb.events, key, "account", "delete-record", tomb);
	require(read(repository).isEmpty(), "Delete did not reach SQL");
	// The old read completes after the newer delete and has another local MD5.
	history.record(delayed, 77);
	waitUntil([&] { return history.entries().isEmpty(); });
	require(read(repository).isEmpty(), "A stale deferred capture revived durable deletion");
	QImage icon(8, 8, QImage::Format_ARGB32);
	icon.fill(Qt::green);
	history.setSourceIcon(77, icon);
	require(history.entries().isEmpty(), "A callback revived a rejected deferred snapshot");
}
void syncWaitsForConcurrentLocalCommit()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	history.record(textEntry("initial committed item"));
	save(service, server.settings());
	run(service);
	const QString name = QUuid::createUuid().toString();
	{
		auto locker = QSqlDatabase::addDatabase("QSQLITE", name);
		locker.setDatabaseName(path);
		require(locker.open(), "Cannot open temporary SQL lock fixture");
		QSqlQuery lock(locker);
		bool armed = true, released = false;
		server.onRequest = [&](const QByteArray &method) {
			if (!armed || method != "PROPFIND") return;
			armed = false;
			require(lock.exec("begin immediate"), "Cannot hold SQL write lock");
			history.record(textEntry("copy while network sync is finishing"));
			QTimer::singleShot(150, &service, [&] {
				require(lock.exec("commit"), "Cannot release SQL fixture lock");
				released = true;
			});
		};
		run(service);
		server.onRequest = {};
		require(released && service.lastSuccess().isValid() && server.files.size() == 2 &&
				read(repository).size() == 2,
			"Sync reported completion before a concurrent local commit was saved and uploaded");
	}
	QSqlDatabase::removeDatabase(name);
}
void journalRestoresLostCacheAndServer()
{
	DavServer server;
	QTemporaryDir directory;
	preferences(directory.path() + "/preferences");
	MemorySecrets secrets;
	const auto path = directory.filePath("history.db");
	EventVersion copy;
	{
		Database repository(path);
		HistoryService history(repository);
		WebDavSync service(history, secrets, directory.path() + "/cache");
		load(history);
		for (int i = 0; i < 8; ++i)
			history.record(textEntry("compacted durable state"));
		save(service, server.settings());
		run(service);
		copy = history.entries().first()->events.copy;
		require(sql(path, "select count(*) from sync_events") == 1,
			"Superseded local states were not compacted");
	}
	require(QDir(directory.path() + "/cache").removeRecursively(),
		"Cannot remove temporary transport cache");
	server.files.clear();
	Database repository(path);
	HistoryService history(repository);
	WebDavSync service(history, secrets, directory.path() + "/cache");
	load(history);
	run(service);
	require(service.lastSuccess().isValid() && server.files.size() == 1 &&
			history.entries().first()->events.copy == copy,
		"Already-published SQL state could not restore a lost cache and empty server");
}
void causalMergeAndClockRollback()
{
	EventClock clock;
	clock.last = {QDateTime::currentMSecsSinceEpoch() + 60000, 9, "remote"};
	const auto first = clock.tick(QDateTime::currentMSecsSinceEpoch() - 60000);
	const auto second = clock.tick(QDateTime::currentMSecsSinceEpoch() - 120000);
	require(second > first && first.logical == 10, "Wall clock rollback reversed event ordering");
	auto original = SyncContent::snapshot(*textEntry("permutation convergence"));
	original.events.copy = {first.physical, 0, "first"};
	QImage blue(8, 8, QImage::Format_ARGB32);
	blue.fill(Qt::blue);
	original.icon = blue;
	original.events.source = original.events.copy;
	auto newer = original;
	newer.events.copy = first;
	newer.events.source = first;
	QImage green(8, 8, QImage::Format_ARGB32);
	green.fill(Qt::green);
	newer.icon = green;
	auto echo = original;
	echo.events.copy = second;
	echo.time = echo.time.addSecs(2);
	const auto a = SyncContent::merge(SyncContent::merge(original, newer), echo);
	const auto b = SyncContent::merge(echo, SyncContent::merge(newer, original));
	require(a.events.copy == second && a.events.source == first && a.icon == green &&
			b.icon == green && b.events.copy == a.events.copy,
		"Delivery order changed the selected copy or observed source");
}
} // namespace
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	app.setOrganizationName("PastesTests");
	app.setApplicationName("SyncOrderingContracts");
	if (app.arguments().contains("--color-only"))
		return runTest("color image replacement across SQLite and WebDAV", [] { colorImageReplacementAcrossLayers(); }) |
			runTest("color image replacement reuses a temporary path", [] { colorImageReplacementAcrossLayers(true); }) |
			runTest("stale image replacement rolls back", staleColorReplacementRollsBack);
	int failures = 0;
	failures += runTest("server backoff protects sync and connection tests", serviceBackoff);
	failures += runTest("account switch cancels a delayed retry", switchDuringRetry);
	failures += runTest("uncertain PUT requires verified bytes before SQL acknowledgement", uncertainUpload);
	failures += runTest("database to wire preserves milliseconds and provenance", databaseThenWire);
	failures += runTest("empty-history account switch", accountSwitchEmptyHistory);
	failures += runTest("local cache recovers missing SQL history", localCacheWithoutProjection);
	failures += runTest("offline copy follows observed deletion", offlineCopyAfterObservedDelete);
	failures += runTest("late icon does not resurrect deletion", lateIconAfterDeletion);
	failures +=
		runTest("SQL failure blocks acknowledgement and retries", databaseFailureAcknowledged);
	failures += runTest("restore durable acknowledgements after restart", restoredAcknowledgements);
	failures += runTest("restart loads only missing outbox bodies", cachedOutboxOnRestart);
	failures += runTest("partial outbox waits for SQL and resumes on retry", outboxBatchRetry);
	failures += runTest(
		"fresh native icon follows ahead clock after restart", freshLocalIconAfterAheadClock);
	failures +=
		runTest("atomic replacement and durable offline outbox", atomicReplacementAndOfflineOutbox);
	failures += runTest("color image replacement, rollback and replay across SQLite and WebDAV", [] { colorImageReplacementAcrossLayers(); });
	failures += runTest("color image replacement reuses a temporary path", [] { colorImageReplacementAcrossLayers(true); });
	failures += runTest("stale image replacement preserves newer durable data", staleColorReplacementRollsBack);
	failures += runTest("local index write failure recovers without restart", [] { localCacheWriteRetry(true); });
	failures += runTest("local record write failure replays committed SQL state", [] { localCacheWriteRetry(false); });
	failures += runTest("disabled favorite changes survive SQL restart", disabledFavoriteRestart);
	failures +=
		runTest("favorite deletion, undo and new copy converge", favoriteDeleteUndoAndRecopy);
	failures += runTest("legacy undo survives WebDAV, cache and SQL restart", legacyUndoAcrossLayers);
	failures += runTest(
		"stale captures respect the durable projection", staleSnapshotsRespectDurableProjection);
	failures +=
		runTest("sync waits for a concurrent local commit", syncWaitsForConcurrentLocalCommit);
	failures +=
		runTest("SQL journal restores cache and remote state", journalRestoresLostCacheAndServer);
	failures += runTest("causal convergence and clock rollback", causalMergeAndClockRollback);
	return failures ? 1 : 0;
}
