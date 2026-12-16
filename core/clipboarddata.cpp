#include "core/clipboarddata.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QImageReader>

namespace {

const QString imageType = QStringLiteral("application/x-qt-image");

class StoredImageMimeData final : public QMimeData
{
public:
	StoredImageMimeData(const QByteArray &encoded, int format, qreal ratio) :
		m_encoded(encoded), m_format(format), m_ratio(ratio)
	{
		setData(imageType, QByteArray());
	}

	QByteArray encoded(void) const { return m_source.read ? m_source.read() : m_encoded; }
	const ClipboardData::ImageSource &source(void) const { return m_source; }
	void setSource(const ClipboardData::ImageSource &source)
	{
		m_source = source;
		m_encoded.clear();
	}
	int imageFormat(void) const { return m_format; }
	qreal imageRatio(void) const { return m_ratio; }

protected:
	QVariant retrieveData(const QString &type, QMetaType preferred) const override
	{
		if (type != imageType || preferred == QMetaType::fromType<QByteArray>())
			return QMimeData::retrieveData(type, preferred);
		QImage image = QImage::fromData(encoded());
		if (!image.isNull() && m_format != QImage::Format_Invalid)
			image = image.convertToFormat(QImage::Format(m_format));
		image.setDevicePixelRatio(m_ratio);
		return image.isNull() ? QVariant() : QVariant::fromValue(image);
	}

private:
	ClipboardData::ImageSource m_source;
	QByteArray m_encoded;
	int m_format;
	qreal m_ratio;
};

void copyFormats(const QMimeData *source, QMimeData *target, bool includeImage = true)
{
	for (const QString &format : source->formats())
		if (includeImage || format != imageType)
			target->setData(format, source->data(format));
}

}

std::unique_ptr<QMimeData> ClipboardData::duplicate(const QMimeData *source, bool includeImage)
{
	if (includeImage)
		if (const auto *stored = dynamic_cast<const StoredImageMimeData *>(source)) {
			if (stored->source().read) return withImageSource(source, stored->source());
			return withStoredImage(source, stored->encoded(), stored->imageFormat(), stored->imageRatio());
		}
	auto mime = std::make_unique<QMimeData>();
	copyFormats(source, mime.get(), includeImage);
	if (includeImage && source->hasImage())
		mime->setImageData(source->imageData());
	return mime;
}

std::unique_ptr<QMimeData> ClipboardData::withStoredImage(const QMimeData *source,
	const QByteArray &encoded, int format, qreal ratio)
{
	auto mime = std::make_unique<StoredImageMimeData>(encoded, format, ratio);
	mime->clear();
	copyFormats(source, mime.get());
	if (!mime->hasFormat(imageType)) mime->setData(imageType, QByteArray());
	return mime;
}

std::unique_ptr<QMimeData> ClipboardData::withImageSource(const QMimeData *source,
	const ImageSource &image)
{
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	auto mime = std::make_unique<StoredImageMimeData>(QByteArray(),
		stored ? stored->imageFormat() : QImage::Format_Invalid, stored ? stored->imageRatio() : 1);
	mime->setSource(image);
	mime->clear();
	copyFormats(source, mime.get());
	if (!mime->hasFormat(imageType)) mime->setData(imageType, QByteArray());
	return mime;
}

std::unique_ptr<QMimeData> ClipboardData::clipboardSnapshot(const QMimeData *source)
{
	/* The native clipboard can ask for data after the repository is gone. */
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	if (!stored || !stored->source().read) return duplicate(source);
	const auto bytes = stored->encoded();
	if (bytes.isEmpty()) return {};
	return withStoredImage(source, bytes, stored->imageFormat(), stored->imageRatio());
}

QFuture<QImage> ClipboardData::requestPreview(const QMimeData *source)
{
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	if (stored && stored->source().preview) return stored->source().preview();
	return {};
}

bool ClipboardData::isDeferred(const QMimeData *source)
{
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	return stored && stored->source().read;
}

QByteArray ClipboardData::storedDigest(const QMimeData *source)
{
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	if (!stored) return {};
	if (stored->source().read) return stored->source().digest;
	const auto bytes = stored->encoded();
	return bytes.isEmpty() ? QByteArray() : QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}

void ClipboardData::shareImageSource(QMimeData *target, const QMimeData *committed)
{
	auto *stored = dynamic_cast<StoredImageMimeData *>(target);
	const auto *other = dynamic_cast<const StoredImageMimeData *>(committed);
	if (stored && other && other->source().read && storedDigest(target) == other->source().digest)
		stored->setSource(other->source());
}

QByteArray ClipboardData::storedImage(const QMimeData *source)
{
	const auto *stored = dynamic_cast<const StoredImageMimeData *>(source);
	return stored ? stored->encoded() : QByteArray();
}

QSize ClipboardData::imageSize(const QMimeData *source)
{
	if (const auto *stored = dynamic_cast<const StoredImageMimeData *>(source)) {
		if (stored->source().read) return stored->source().size;
		QBuffer buffer;
		buffer.setData(stored->encoded());
		buffer.open(QIODevice::ReadOnly);
		return QImageReader(&buffer).size();
	}
	return qvariant_cast<QImage>(source->imageData()).size();
}

QImage ClipboardData::decodePreview(const QByteArray &bytes, QSize *originalSize)
{
	QBuffer buffer;
	buffer.setData(bytes);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer);
	const QSize size = reader.size();
	if (originalSize) *originalSize = size;
	if (!size.isValid()) return QImage();
	if (size.width() > previewPixels || size.height() > previewPixels)
		reader.setScaledSize(size.scaled(previewPixels, previewPixels, Qt::KeepAspectRatio));
	return reader.read();
}

QImage ClipboardData::previewImage(const QMimeData *source, QSize *originalSize)
{
	if (const auto *stored = dynamic_cast<const StoredImageMimeData *>(source))
		return decodePreview(stored->encoded(), originalSize);
	const QImage image = qvariant_cast<QImage>(source->imageData());
	if (originalSize) *originalSize = image.size();
	return image.width() > previewPixels || image.height() > previewPixels ?
		image.scaled(previewPixels, previewPixels, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image;
}

bool ClipboardData::canCompressImage(const QImage &image)
{
	const int limit = QImageReader::allocationLimit();
	/* PNG decoding can expand RGB input to four bytes per pixel. Keep
	 * oversized images live if a later decode would exceed Qt's limit. */
	if (image.isNull() || (limit > 0 && quint64(image.width())*image.height()*4 > quint64(limit)*1024*1024))
		return false;
	/* PNG preserves these RGB formats. Keep grayscale and uncommon/HDR
	 * formats in memory: PNG can discard incompatible color profiles. */
	switch (image.format()) {
	case QImage::Format_RGB32:
	case QImage::Format_ARGB32:
	case QImage::Format_ARGB32_Premultiplied:
	case QImage::Format_RGB888:
	case QImage::Format_RGBX8888:
	case QImage::Format_RGBA8888:
	case QImage::Format_RGBA8888_Premultiplied:
		return true;
	default:
		return false;
	}
}
