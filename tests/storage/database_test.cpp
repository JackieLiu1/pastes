#include "tests/core/entryfixtures.h"
#include "storage/database.h"
#include "application/historyservice.h"
#include "core/clipboarddata.h"
#include "core/sourceicon.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QUrl>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

namespace {

QList<HistoryEntry> read(Database &repository)
{
	QList<HistoryEntry> entries;
	bool loaded = false;
	const auto connection = QObject::connect(&repository, &HistoryRepository::loaded, &repository,
		[&](const QList<HistoryEntry> &result) { entries = result; loaded = true; });
	repository.load();
	waitUntil([&] { return loaded; });
	QObject::disconnect(connection);
	return entries;
}

void persistenceAndShutdown(void)
{
	QTemporaryDir directory;
	require(directory.isValid(), "Temporary database directory unavailable");
	const QString path = directory.filePath("nested/PastesDatabase.db");
	QByteArray textHash;
	QImage icon(8, 8, QImage::Format_ARGB32); icon.fill(Qt::green);
	{
		Database repository(path);
		auto text = textEntry("queued at shutdown");
		textHash = text->md5;
		text->mimeData->setData("application/custom", QByteArray("a\0b", 3));
		repository.insert(text);
		/* Mutating and releasing the original must not affect queued SQL. */
		text->mimeData->setText("changed after request");
		text.clear();
		repository.updateIcon(textHash, icon);
		for (int i = 0; i < 25; ++i) repository.insert(textEntry(QString::number(i)));
		/* Deliberately destroy without running the GUI event loop. */
	}
	{
		Database repository(path);
		const auto entries = read(repository);
		require(entries.size() == 26, "Shutdown dropped pending inserts");
		HistoryEntry text;
		for (const auto &entry : entries) if (entry->md5 == textHash) text = entry;
		require(text && text->mimeData->text() == "queued at shutdown", "Worker read caller-mutated MIME data");
		require(text->mimeData->data("application/custom") == QByteArray("a\0b", 3), "Binary MIME data changed");
		require(text->icon.pixelColor(0, 0) == QColor(Qt::green), "Queued source icon update was lost");
		repository.remove(textHash);
		require(read(repository).size() == 25, "Removal was not ordered before load");
	}
}

void favoritesPersistence(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath("favorites.db");
	QByteArray savedHash;
	const auto copied = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch()).addDays(-45);
	const qint64 modified = QDateTime::currentMSecsSinceEpoch();
	{
		Database repository(path);
		auto entry = textEntry("favorite value snapshot", copied);
		entry->favorite = true; entry->favoriteModified = modified;
		entry->favoriteDetails = {"saved name", modified, 2048, modified};
		savedHash = entry->md5;
		repository.insert(entry);
		entry->favorite = false; entry->favoriteDetails.name = "caller mutation";
		repository.insert(textEntry("ordinary"));
	}
	{
		Database repository(path);
		auto entries = read(repository);
		HistoryEntry saved;
		for (const auto &entry : entries) if (entry->md5 == savedHash) saved = entry;
		require(saved && saved->favorite && saved->favoriteModified == modified && saved->time == copied &&
			saved->favoriteDetails == FavoriteDetails({"saved name", modified, 2048, modified}),
			"Favorite snapshot, original copy time or restart metadata changed");
		FavoriteDetails details{"updated", modified+1, 1024, modified+1};
		repository.updateFavorite(savedHash, false, modified+1, details);
		details.name = "changed after queueing";
	}
	{
		Database repository(path);
		const auto entries = read(repository);
		for (const auto &entry : entries) if (entry->md5 == savedHash)
			require(!entry->favorite && entry->favoriteModified == modified+1 && entry->favoriteDetails.name == "updated" &&
				entry->favoriteDetails.position == 1024,
				"Unfavorite state was lost at shutdown");
		repository.remove(savedHash);
		repository.insert(textEntry("favorite value snapshot"));
		for (const auto &entry : read(repository)) if (entry->md5 == savedHash)
			require(!entry->favorite && !entry->favoriteModified && entry->favoriteDetails == FavoriteDetails{}, "Delete left orphaned favorite metadata");
	}
}

void legacyFavoriteMigration(void)
{
	QTemporaryDir directory; const QString path = directory.filePath("legacy.db");
	auto item = textEntry("legacy favorite");
	{
		auto connection = QSqlDatabase::addDatabase("QSQLITE", "favorite-migration-fixture");
		connection.setDatabaseName(path); require(connection.open(), "Legacy fixture could not open");
		QSqlQuery query(connection);
		require(query.exec("create table favorite(md5 blob primary key, selected integer not null, modified integer not null)"), "Legacy schema failed");
		query.prepare("insert into favorite values (?, 1, 123)"); query.addBindValue(item->md5);
		require(query.exec(), "Legacy state fixture failed");
	}
	QSqlDatabase::removeDatabase("favorite-migration-fixture");
	{
		Database repository(path); repository.insert(item);
		const auto entries = read(repository);
		require(entries.size() == 1 && entries.first()->favorite && entries.first()->favoriteModified == 123 &&
			entries.first()->favoriteDetails == FavoriteDetails{}, "Upgrade lost legacy favorite state");
		repository.updateFavorite(item->md5, true, 123, {"migrated", 456, 1024, 456});
	}
	Database repository(path);
	const auto entries = read(repository);
	require(entries.size() == 1 && entries.first()->favoriteDetails.name == "migrated" &&
		entries.first()->favoriteDetails.position == 1024, "Upgraded metadata did not survive restart");
}

void legacyContentIndex(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath("legacy-content.db");
	QList<HistoryEntry> expected;
	const auto now = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch());
	{
		auto connection = QSqlDatabase::addDatabase("QSQLITE", "content-index-fixture");
		connection.setDatabaseName(path);
		require(connection.open(), "Legacy content fixture could not open");
		QSqlQuery schema(connection);
		require(schema.exec("create table item(id integer primary key autoincrement, md5 blob, imagedata blob, icondata blob, time integer)"), "Legacy item schema failed");
		require(schema.exec("create table data(id integer primary key autoincrement, md5 blob, formats text, format_data blob)"), "Legacy content schema failed");
		require(connection.transaction(), "Legacy content transaction failed");
		QSqlQuery item(connection), data(connection);
		item.prepare("insert into item(md5, time) values (?, ?)");
		data.prepare("insert into data(md5, formats, format_data) values (?, ?, ?)");
		for (int row = 0; row < 128; ++row) {
			auto entry = textEntry(QString("legacy %1").arg(row), now.addSecs(row/4));
			entry->mimeData->setHtml(QString("<b>legacy %1</b>").arg(row));
			entry->mimeData->setData("application/custom", QByteArray("a\0b", 3)+QByteArray::number(row));
			item.bindValue(0, entry->md5); item.bindValue(1, entry->time.toSecsSinceEpoch());
			require(item.exec(), "Legacy item insert failed");
			for (const QString &format : entry->mimeData->formats()) {
				data.bindValue(0, entry->md5); data.bindValue(1, format);
				data.bindValue(2, entry->mimeData->data(format));
				require(data.exec(), "Legacy content insert failed");
			}
			expected.prepend(entry);
		}
		require(connection.commit(), "Legacy content commit failed");
	}
	QSqlDatabase::removeDatabase("content-index-fixture");
	/* Index creation on an existing database and repeated opens must retain
	 * equal-time history order, MIME insertion order and binary bytes. */
	for (int pass = 0; pass < 2; ++pass) {
		Database repository(path);
		QStringList errors;
		QObject::connect(&repository, &HistoryRepository::failed, &repository,
			[&](const QString &message) { errors.append(message); });
		const auto entries = read(repository);
		require(errors.isEmpty() && entries.size() == expected.size(), "Content index upgrade failed");
		for (int row = 0; row < entries.size(); ++row) {
			const auto &entry = entries[row], &original = expected[row];
			require(entry->md5 == original->md5 && entry->time == original->time &&
				entry->mimeData->formats() == original->mimeData->formats(), "Indexed load changed history or MIME order");
			for (const QString &format : original->mimeData->formats())
				require(entry->mimeData->data(format) == original->mimeData->data(format), "Indexed load changed payload bytes");
		}
	}
	{
		auto connection = QSqlDatabase::addDatabase("QSQLITE", "content-index-inspection");
		connection.setDatabaseName(path);
		require(connection.open(), "Content index inspection failed");
		QSqlQuery query(connection);
		require(query.exec("pragma table_info(data)"), "Content schema inspection failed");
		QStringList columns;
		while (query.next()) columns.append(query.value(1).toString());
		require(columns == QStringList({"id", "md5", "formats", "format_data"}), "Content index changed the legacy table");
		query.prepare("explain query plan select formats, format_data from data where md5 = :md5 order by id asc;");
		query.bindValue(":md5", expected.first()->md5);
		require(query.exec(), "Content query plan inspection failed");
		bool indexed = false;
		while (query.next()) {
			const QString detail = query.value(3).toString();
			indexed |= detail.startsWith("SEARCH data ") && detail.contains("INDEX");
		}
		require(indexed, "Content lookup still scans the complete table");
	}
	QSqlDatabase::removeDatabase("content-index-inspection");
}

void imagesAndConnections(void)
{
	QTemporaryDir directory;
	Database first(directory.filePath("first.db"));
	Database second(directory.filePath("second.db"));
	QStringList errors;
	QObject::connect(&first, &HistoryRepository::failed, &first, [&](const QString &error) { errors.append(error); });
	auto imageEntry = HistoryEntry::create();
	imageEntry->mimeData = std::make_unique<QMimeData>();
	QImage image(72, 32, QImage::Format_ARGB32); image.fill(Qt::red);
	imageEntry->mimeData->setImageData(image);
	imageEntry->md5 = ClipboardContent::fingerprint(*imageEntry->mimeData);
	imageEntry->time = QDateTime::currentDateTime();
	bool encoded = false;
	quint64 encodedRequest = 0;
	int encodedFormat = QImage::Format_Invalid;
	QByteArray encodedBytes;
	QObject::connect(&first, &HistoryRepository::imageEncoded, &first,
		[&](quint64 request, const QByteArray &bytes, int format, qreal) {
		encodedRequest = request;
		encodedFormat = format;
		encodedBytes = bytes;
		encoded = true;
	});
	first.insert(imageEntry);
	imageEntry.clear();
	const auto entries = read(first);
	waitUntil([&] { return encoded; });
	require(encodedRequest == 1 && encodedFormat == image.format(), "Encoding completion identity changed");
	require(QImage::fromData(encodedBytes).pixelColor(0, 0) == QColor(Qt::red), "Encoded image changed");
	require(errors.isEmpty(), "SQL reported an error");
	require(entries.size() == 1 && !ClipboardData::storedImage(entries.first()->mimeData.get()).isEmpty(), "Loaded image did not stay encoded");
	QSize originalSize;
	const QImage preview = ClipboardData::previewImage(entries.first()->mimeData.get(), &originalSize);
	require(originalSize == image.size() && !preview.isNull(), "Loaded image preview changed");
	require(read(second).isEmpty(), "Independent repositories shared a connection");
}

void deferredOriginals(void)
{
	QTemporaryDir directory;
	const auto path = directory.filePath("large-images.db");
	QImage pixels(320, 200, QImage::Format_RGB32);
	quint32 seed = 17;
	for (int y = 0; y < pixels.height(); ++y) {
		auto *row = reinterpret_cast<QRgb *>(pixels.scanLine(y));
		for (int x = 0; x < pixels.width(); ++x) {
			seed = seed * 1664525u + 1013904223u;
			row[x] = (seed >> 8) | 0xff000000u;
		}
	}
	pixels.setDevicePixelRatio(2);
	auto capture = HistoryEntry::create();
	capture->mimeData = std::make_unique<QMimeData>();
	capture->mimeData->setImageData(pixels);
	capture->md5 = ClipboardContent::fingerprint(*capture->mimeData);
	capture->time = QDateTime::currentDateTime();
	QByteArray bytes;
	std::unique_ptr<QMimeData> clipboard;
	{
		Database repository(path);
		HistoryService history(repository);
		bool loaded = false;
		QObject::connect(&history, &HistoryService::loaded, &history, [&] { loaded = true; });
		history.load();
		waitUntil([&] { return loaded; });
		history.record(capture);
		auto flush = [&] {
			waitUntil([&] { return !history.hasInFlightWrites(); });
			require(!history.hasPersistenceFailures(), "Large image transaction failed");
		};
		flush();
		const auto *mime = capture->mimeData.get();
		require(ClipboardData::isDeferred(mime), "Committed original stayed in memory");
		require(ClipboardData::imageSize(mime) == pixels.size(), "Stored image size changed");
		bytes = ClipboardData::storedImage(mime);
		require(bytes.size() > 65536, "Test PNG is too small");
		clipboard = ClipboardData::clipboardSnapshot(mime);
		require(clipboard && !ClipboardData::isDeferred(clipboard.get()), "Clipboard borrowed the repository");
		const auto restored = qvariant_cast<QImage>(clipboard->imageData());
		require(restored == pixels && restored.devicePixelRatio() == 2, "Original pixels or scale changed");
		auto preview = ClipboardData::requestPreview(mime);
		require(preview.isValid() && preview.result().size() == pixels.size(), "Deferred preview failed");
		require(history.remove(capture->id), "Image deletion failed");
		flush();
		require(ClipboardData::storedImage(capture->mimeData.get()) == bytes, "Delete lost the undo image");
		const auto undo = history.undo();
		flush();
		require(undo.inserted && ClipboardData::isDeferred(undo.entry->mimeData.get()) &&
			ClipboardData::storedImage(undo.entry->mimeData.get()) == bytes, "Undo changed the original");
	}
	HistoryEntry survivor;
	QByteArray newer;
	{
		Database repository(path);
		const auto entries = read(repository);
		require(entries.size() == 1 && ClipboardData::isDeferred(entries.first()->mimeData.get()),
			"Reopening loaded the entire original");
		auto old = cloneEntry(*entries.first());
		auto replacement = HistoryEntry::create();
		replacement->md5 = old->md5;
		replacement->time = QDateTime::currentDateTime();
		replacement->mimeData = std::make_unique<QMimeData>();
		pixels.invertPixels();
		replacement->mimeData->setImageData(pixels);
		HistoryWrite write;
		write.publish = false;
		write.removed = {old->md5};
		repository.save(replacement, write);
		const auto saved = read(repository);
		require(saved.size() == 1, "Same-hash replacement created extra rows");
		survivor = saved.first();
		newer = ClipboardData::storedImage(survivor->mimeData.get());
		require(!newer.isEmpty() && newer != bytes && ClipboardData::storedImage(old->mimeData.get()) == bytes,
			"An outstanding snapshot followed a replacement with the same MD5");
	}
	require(ClipboardData::storedImage(survivor->mimeData.get()) == newer &&
		ClipboardData::storedImage(clipboard.get()) == bytes, "Repository shutdown invalidated a snapshot");
}

void sourceIconResolution(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath("icons.db");
	QHash<QByteArray, QImage> expected;
	{
		Database repository(path);
		for (int size : {16, 32, 64, 128}) {
			auto entry = textEntry(QString::number(size));
			QImage image(size, size, QImage::Format_ARGB32);
			image.fill(Qt::green); image.setPixelColor(3, 5, Qt::red);
			if (size > 16) image = SourceIcon::observed(image, entry->time.toMSecsSinceEpoch());
			entry->icon = image;
			expected.insert(entry->md5, image);
			repository.insert(entry);
		}
		/* Late source lookup must keep its high-resolution pixels too. */
		auto late = textEntry("late icon");
		repository.insert(late);
		QImage icon(128, 96, QImage::Format_ARGB32);
		icon.fill(Qt::blue); icon.setPixelColor(60, 30, Qt::white);
		icon = SourceIcon::observed(icon, late->time.toMSecsSinceEpoch());
		expected.insert(late->md5, icon);
		repository.updateIcon(late->md5, icon);
	}
	Database repository(path);
	const auto entries = read(repository);
	require(entries.size() == expected.size(), "Source icon records lost after restart");
	for (const auto &entry : entries) {
		const auto image = expected.value(entry->md5);
		require(entry->icon == image &&
				SourceIcon::captured(entry->icon) == SourceIcon::captured(image),
			"Source icon pixels or observation time changed during persistence");
	}
}

void imageDuplicateRestart(void)
{
	QTemporaryDir directory;
	const QString path = directory.filePath("duplicates.db");
	const QDateTime now = QDateTime::currentDateTime();
	QByteArray newest;
	{
		Database repository(path);
		QImage image(32, 24, QImage::Format_RGB32); image.fill(Qt::cyan);
		for (int i = 0; i < 2; ++i) {
			auto entry = textEntry("");
			entry->mimeData->setUrls({QUrl::fromLocalFile(QString("/tmp/copy-%1.png").arg(i))});
			entry->mimeData->setImageData(image);
			entry->md5 = ClipboardContent::fingerprint(*entry->mimeData);
			entry->time = now.addSecs(i);
			entry->favorite = i == 0;
			entry->favoriteModified = i == 0 ? now.toMSecsSinceEpoch() : 0;
			repository.insert(entry);
			newest = entry->md5;
		}
	}
	{
		Database repository(path);
		HistoryService history(repository);
		bool loaded = false;
		QObject::connect(&history, &HistoryService::loaded, [&] { loaded = true; });
		history.load(); waitUntil([&] { return loaded; });
		require(history.entries().size() == 1 && history.entries().first()->md5 == newest && history.entries().first()->favorite,
			"Database reload retained duplicate images with different paths");
	}
	Database repository(path);
	const auto entries = read(repository);
	require(entries.size() == 1 && entries.first()->md5 == newest && entries.first()->favorite &&
		entries.first()->mimeData->urls().first().toLocalFile() == "/tmp/copy-1.png",
		"Image duplicate removal did not persist across a second restart");
}

void canonicalJournalCompaction(void)
{
	QTemporaryDir directory;
	auto value = textEntry("canonical source tie", QDateTime::fromMSecsSinceEpoch(1900000000123));
	value->events.copy = {1900000000123, 0, "source"};
	value->favorite = true;
	value->favoriteModified = value->events.copy.physical;
	value->events.favorite = value->events.copy;
	struct Candidate {
		QImage icon;
		QByteArray key;
		QString id;
	};
	QList<Candidate> candidates;
	Candidate old, winner;
	for (int i = 0; i < 64 && winner.icon.isNull(); ++i) {
		QImage icon(8, 8, QImage::Format_ARGB32);
		icon.fill(QColor(i * 4, 255 - i * 3, i * 2));
		observeIcon(value, icon);
		QString error;
		const auto document =
			SyncContent::document(SyncContent::snapshot(*value), false, {}, &error);
		require(error.isEmpty(), "Cannot encode compaction fixture");
		Candidate candidate{icon, SourceIcon::key(icon), SyncContent::digest(document)};
		for (const auto &previous : candidates) {
			if ((candidate.key > previous.key) == (candidate.id > previous.id)) continue;
			old = candidate.key > previous.key ? previous : candidate;
			winner = candidate.key > previous.key ? candidate : previous;
			break;
		}
		candidates.append(candidate);
	}
	require(!winner.icon.isNull(), "Missing opposite source-key and digest ordering fixture");
	Database repository(directory.filePath("canonical.db"));
	observeIcon(value, old.icon);
	repository.save(value);
	observeIcon(value, winner.icon);
	repository.save(value);
	QList<SyncContent::JournalRecord> journal;
	bool loaded = false;
	QObject::connect(&repository, &HistoryRepository::outboxLoaded, &repository,
		[&](const QString &, quint64, const QList<SyncContent::JournalRecord> &records) {
			journal = records;
			loaded = true;
		});
	repository.loadOutbox("test", 1);
	waitUntil([&] { return loaded; });
	require(journal.size() == 1, "Canonical compaction retained a superseded record");
	QString error;
	const auto record = SyncContent::parse(journal.first().document, &error);
	require(error.isEmpty() && record.iconKey == winner.key,
		"Journal compaction discarded the canonical source winner");
	observeIcon(value, old.icon);
	repository.save(value);
	const auto entries = read(repository);
	require(entries.size() == 1 && entries.first()->icon == winner.icon,
		"Compacted source winner was lost on replay");
}
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	int failures = 0;
	failures += runTest("queued value snapshots and shutdown", persistenceAndShutdown);
	failures += runTest("favorite snapshots, metadata updates and shutdown", favoritesPersistence);
	failures += runTest("legacy favorite metadata table upgrades without data loss", legacyFavoriteMigration);
	failures += runTest("legacy content lookup keeps ordering and bytes with an index", legacyContentIndex);
	failures += runTest("deferred originals survive copy, undo, replacement and shutdown", deferredOriginals);
	failures += runTest("encoded images and independent connections", imagesAndConnections);
	failures += runTest("source icon pixels survive insert, update and restart", sourceIconResolution);
	failures += runTest("image duplicates collapse durably after restart", imageDuplicateRestart);
	failures +=
		runTest("journal compaction preserves canonical source ties", canonicalJournalCompaction);
	return failures ? 1 : 0;
}
