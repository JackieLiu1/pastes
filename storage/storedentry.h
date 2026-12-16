#ifndef PASTES_STOREDENTRY_H
#define PASTES_STOREDENTRY_H

#include "core/itemdata.h"
#include "core/synccontent.h"
#include <QPromise>

/* Identity of one committed PNG. Only the SQL worker accesses detached
 * while its connection is open. A surviving snapshot owns those bytes
 * after the row is removed or the worker has drained and closed. */
struct StoredImageRef {
	qint64 row = 0;
	QSize size;
	QByteArray digest;
	QByteArray detached;
};

struct StoredImageRead {
	QSharedPointer<StoredImageRef> image;
	QByteArray bytes;
	QSharedPointer<QPromise<QImage>> preview;
};
using ImageReadRequest = QSharedPointer<StoredImageRead>;
Q_DECLARE_METATYPE(ImageReadRequest)

/* Only value types cross the SQL worker boundary. Formats retain their
 * original order; image encoding stays on the database thread. */
struct StoredEntry
{
	SyncContent::Snapshot portable;
	EventState events;
	QByteArray md5;
	QString contentKey;
	QDateTime time;
	bool favorite = false;
	qint64 favoriteModified = 0;
	FavoriteDetails favoriteDetails;
	QImage icon;
	QList<QPair<QString, QByteArray>> formats;
	QByteArray encodedImage;
	QSharedPointer<StoredImageRef> imageRef;
	bool imageReadFailed = false;
	QImage image;
	bool hasImage = false;

	static StoredEntry fromPortable(const SyncContent::Snapshot &value);
	static StoredEntry snapshot(const ItemData &entry);
	HistoryEntry materialize(void) const;
};
Q_DECLARE_METATYPE(StoredEntry)
Q_DECLARE_METATYPE(QList<StoredEntry>)

#endif
