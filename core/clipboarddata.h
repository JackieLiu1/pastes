#ifndef CLIPBOARDDATA_H
#define CLIPBOARDDATA_H

#include <QByteArray>
#include <QImage>
#include <QFuture>
#include <QMimeData>
#include <functional>
#include <memory>

namespace ClipboardData {

/* Encoded originals are immutable. Only explicit image requests decode them;
 * cards use a bounded preview and clones share the encoded bytes. */
constexpr int previewPixels = 1024;
[[nodiscard]] std::unique_ptr<QMimeData> duplicate(const QMimeData *source, bool includeImage = true);
[[nodiscard]] std::unique_ptr<QMimeData> withStoredImage(const QMimeData *source,
	const QByteArray &encoded, int format, qreal ratio = 1);
/* A committed image can be represented by a stable, read-only source.
 * Header and identity operations never need to fetch the full PNG. */
struct ImageSource {
	QSize size;
	QByteArray digest;
	std::function<QByteArray()> read;
	std::function<QFuture<QImage>()> preview;
};
[[nodiscard]] std::unique_ptr<QMimeData> withImageSource(const QMimeData *source,
	const ImageSource &image);
[[nodiscard]] std::unique_ptr<QMimeData> clipboardSnapshot(const QMimeData *source);
QFuture<QImage> requestPreview(const QMimeData *source);
QImage decodePreview(const QByteArray &bytes, QSize *originalSize = nullptr);
QByteArray storedImage(const QMimeData *source);
QByteArray storedDigest(const QMimeData *source);
bool isDeferred(const QMimeData *source);
void shareImageSource(QMimeData *target, const QMimeData *committed);
QSize imageSize(const QMimeData *source);
QImage previewImage(const QMimeData *source, QSize *originalSize);
bool canCompressImage(const QImage &image);

}

#endif
