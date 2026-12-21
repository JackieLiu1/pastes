#include "platform/fileicon.h"
#include "ui/common/filepreview.h"
#include "core/clipboarddata.h"

#include <algorithm>
#include <cmath>
#include <memory>

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QtCore/qapplicationstatic.h>
#include <QCache>
#include <QResizeEvent>
#include <QFileInfo>
#include <QFileIconProvider>
#include <QDir>
#include <QPixmap>
#include <QPair>
#include <QList>
#include <QTextBlock>
#include <QGraphicsDropShadowEffect>
#include <QDebug>
#include <QtMath>

#include "ui/cards/pasteitemcontext.h"

TextFrame::TextFrame(QWidget *parent) : RoundedLabel(RoundedRole::Content, parent),
	m_mask_label(new RoundedLabel(RoundedRole::Footer, this))
{
	this->setObjectName("ContextTextFrame");
	this->setAlignment(Qt::AlignTop | Qt::AlignLeft);
	this->setWordWrap(true);

	this->m_mask_label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	this->m_mask_label->setContentsMargins(14, 3, 38, 3);
}

void TextFrame::setMaskFrameText(QString s)
{
	this->m_mask_label->setText(s);
	this->m_mask_label->show();
}

void TextFrame::resizeEvent(QResizeEvent *event)
{
	this->m_mask_label->setGeometry(0, this->height()-LABEL_HEIGHT,
					this->width(), LABEL_HEIGHT);

	QLabel::resizeEvent(event);
}

namespace {

constexpr int textPreviewLimit = 256;
constexpr int textPreviewLines = 12;
constexpr int richPreviewLimit = 4096;

QString textPreview(const QString &text)
{
	int length = int(qMin<qsizetype>(text.size(), textPreviewLimit));
	int lines = 1;
	for (int i = 0; i < length; ++i) {
		if (text.at(i) == '\n' && lines++ == textPreviewLines) {
			length = i;
			break;
		}
	}
	if (length == text.size()) return text;
	if (text.at(length-1).isHighSurrogate()) --length;
	return text.left(length) + QChar(0x2026);
}

QColor blend(const QColor &background, const QColor &foreground, qreal amount)
{
	return QColor(qRound(background.red()*(1-amount) + foreground.red()*amount),
		qRound(background.green()*(1-amount) + foreground.green()*amount),
		qRound(background.blue()*(1-amount) + foreground.blue()*amount));
}

qreal luminance(const QColor &color)
{
	/* WCAG relative luminance uses linear sRGB, not the average RGB value. */
	auto linear = [](qreal channel) {
		return channel <= 0.04045 ? channel/12.92 : std::pow((channel+0.055)/1.055, 2.4);
	};
	return 0.2126*linear(color.redF()) + 0.7152*linear(color.greenF()) +
		0.0722*linear(color.blueF());
}

QColor swatchTextColor(const QColor &background)
{
	const qreal light = luminance(background);
	const QColor endpoint = (light+0.05)/0.05 >= 1.05/(light+0.05) ? Qt::black : Qt::white;
	/* Keep a tint/shade of the swatch, strengthening it until normal text
	 * reaches 4.5:1 contrast. One of the two endpoints always satisfies it. */
	for (int percent = 45; percent < 100; ++percent) {
		const QColor foreground = blend(background, endpoint, percent/100.0);
		const qreal foregroundLight = luminance(foreground);
		if ((qMax(light, foregroundLight)+0.05)/(qMin(light, foregroundLight)+0.05) >= 4.5)
			return foreground;
	}
	return endpoint;
}

}

ColorFrame::ColorFrame(const QString &text, QWidget *parent)
	: QLabel(text.trimmed(), parent), m_color(text.trimmed())
{
	this->setObjectName("ContextColorFrame");
	this->setTextFormat(Qt::PlainText);
	this->setAlignment(Qt::AlignCenter);
	this->setProperty("swatchColor", m_color);
}

void ColorFrame::paintEvent(QPaintEvent *)
{
	/* Alpha colors are displayed over the card's themed surface. */
	QColor surface(qApp->property("pastesDark").toBool() ? "#282828" : "#FFFDF8");
	QWidget *card = this->parentWidget();
	while (card && card->objectName() != "PasteItemFrame") card = card->parentWidget();
	if (card && card->property("pressed").toBool())
		surface = qApp->property("pastesDark").toBool() ? surface.lighter(108) : surface.darker(103);
	const QColor background = blend(surface, m_color, m_color.alphaF());
	if (background != m_background) {
		m_background = background;
		m_foreground = swatchTextColor(background);
	}
	QPainter painter(this);
	RoundedSurface::paint(this, RoundedRole::Content, painter);
	painter.setPen(m_foreground);
	painter.drawText(this->contentsRect(), this->alignment(), this->text());
}

namespace {

struct Thumbnail {
	QSize available;
	QPixmap pixmap;
};

/* A frame belongs to one entry for its lifetime. Keep only the final
 * display pixels, with a shared budget independent of history length. */
using ThumbnailCache = QCache<const PixmapFrame *, Thumbnail>;
Q_APPLICATION_STATIC(ThumbnailCache, thumbnails, 16 * 1024 * 1024)

}

PixmapFrame::PixmapFrame(const HistoryEntry &entry, QWidget *parent) :
	TextFrame(parent), m_entry(entry)
{
	this->setObjectName("ContextPixmapFrame");
	this->setAlignment(Qt::AlignCenter);
}

PixmapFrame::~PixmapFrame(void)
{
	cancelPreview();
}

void PixmapFrame::cancelPreview(void)
{
	if (m_loading) {
		m_loading->cancel();
		delete m_loading;
		m_loading = nullptr;
	}
	if (thumbnails.exists()) thumbnails->remove(this);
}

void PixmapFrame::hideEvent(QHideEvent *event)
{
	cancelPreview();
	TextFrame::hideEvent(event);
}

QPixmap PixmapFrame::previewPixmap(const QSize &available)
{
	const qreal ratio = devicePixelRatioF();
	const auto *cached = thumbnails->object(this);
	if (cached && cached->available == available && cached->pixmap.devicePixelRatio() == ratio)
		return cached->pixmap;

	/* Encoding can replace the MIME object between binding and painting.
	 * Always read the current payload through the shared entry. */
	if (m_loading) return {};
	auto future = ClipboardData::requestPreview(m_entry->mimeData.get());
	if (!future.isValid())
		return cachePreview(ClipboardData::previewImage(m_entry->mimeData.get(), nullptr), available);

	/* A slow query or PNG decode must not block scrolling. A frame is
	 * bound to a single entry and cancels pending work when hidden. */
	m_loading = new QFutureWatcher<QImage>(this);
	connect(m_loading, &QFutureWatcher<QImage>::finished, this, [this] {
		auto *completed = m_loading;
		m_loading = nullptr;
		completed->deleteLater();
		if (completed->isCanceled()) return;
		const auto size = rect().adjusted(6, 6, -6, -LABEL_HEIGHT-6).size();
		if (!cachePreview(completed->result(), size).isNull()) update();
	});
	m_loading->setFuture(future);
	return {};
}

QPixmap PixmapFrame::cachePreview(const QImage &preview, const QSize &available)
{
	if (preview.isNull() || available.isEmpty()) return {};
	const qreal ratio = devicePixelRatioF();
	const QSize pixels(qRound(available.width()*ratio), qRound(available.height()*ratio));
	QPixmap pixmap = QPixmap::fromImage(preview).scaled(pixels, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	pixmap.setDevicePixelRatio(ratio);
	if (!pixmap.isNull())
		thumbnails->insert(this, new Thumbnail{available, pixmap}, qsizetype(pixmap.width()) * pixmap.height() * 4);
	return pixmap;
}

void PixmapFrame::paintEvent(QPaintEvent *)
{
	const QRectF preview = QRectF(rect()).adjusted(6, 6, -6, -LABEL_HEIGHT-6);
	if (preview.isEmpty()) return;
	const QPixmap pixmap = previewPixmap(preview.size().toSize());
	if (pixmap.isNull()) return;
	const QSizeF size = QSizeF(pixmap.size())/pixmap.devicePixelRatioF();
	QPainter painter(this);
	painter.setClipRect(preview);
	painter.drawPixmap(preview.center()-QPointF(size.width()/2, size.height()/2), pixmap);
}

FileFrame::FileFrame(QWidget *parent) : TextFrame(parent)
{}

FileFrame::~FileFrame()
{
	for (auto pair : this->m_labels) {
		QLabel *label = pair.first;
		delete label;
	}
}

bool FileFrame::setUrls(QList<QUrl> &urls)
{
	bool ret = false;

	for (int i = 0; i < urls.count() && i < 3; i++) {
		auto url = urls.at(i);
		if (!url.isLocalFile() || url.toLocalFile().isEmpty())
			continue;
		ret = true;

		/* Load file icons without decoding image contents during history
		 * binding. SVG artwork is resolved lazily by the first visible paint. */
		const QFileInfo fileinfo(url.toLocalFile());
		QIcon icon = fileinfo.exists() ? Platform::fileIcon(fileinfo.absoluteFilePath()) : QIcon();
		if (icon.isNull())
			icon = QFileIconProvider().icon(QFileIconProvider::File);
		const QPixmap pixmap = icon.pixmap(256, 256);
		QLabel *label = new QLabel(this);
		if (FilePreview::isSvg(url)) {
			label->setObjectName("SvgFilePreview");
			m_svg_sources.append({int(m_labels.size()), url, pixmap});
		}
		label->setAttribute(Qt::WA_TranslucentBackground);
		/* The shadow effect only has to be attached once, not on every resize */
		QGraphicsDropShadowEffect *shadow = new QGraphicsDropShadowEffect(label);
		shadow->setOffset(0, 0);
		shadow->setColor(QColor(0, 0, 0, 110));
		shadow->setBlurRadius(12);
		label->setGraphicsEffect(shadow);
		QPair<QLabel *, QPixmap> pair(label, pixmap);
		this->m_labels.push_back(pair);
	}

	m_last_label_size = -1;
	this->update();
	return ret;
}

void FileFrame::updateSvgPreviews(void)
{
	if (m_svg_sources.isEmpty() || m_labels.isEmpty()) return;
	const int size = m_labels.first().first->width();
	if (size <= 0) return;
	const int pixels = qBound(1, qCeil(size*devicePixelRatioF()), ClipboardData::previewPixels);
	if (pixels == m_svg_preview_pixels) return;
	m_svg_preview_pixels = pixels;
	for (const auto &source : m_svg_sources) {
		const QImage image = FilePreview::loadImage(source.url, pixels);
		m_labels[source.label].second = image.isNull() ? source.icon : QPixmap::fromImage(image);
		m_last_label_size = -1;
	}
}

void FileFrame::updatePreviewPixmaps(void)
{
	if (m_labels.isEmpty())
		return;
	const int size = m_labels.first().first->width();
	const qreal ratio = this->devicePixelRatioF();
	if (size <= 0 || (m_last_label_size == size && m_last_label_ratio == ratio))
		return;
	m_last_label_size = size;
	m_last_label_ratio = ratio;
	const int pixels = qRound(size*ratio);
	for (const auto &pair : m_labels) {
		QPixmap pixmap = pair.second.scaled(pixels, pixels,
			Qt::KeepAspectRatio, Qt::SmoothTransformation);
		pixmap.setDevicePixelRatio(ratio);
		pair.first->setPixmap(pixmap);
	}
}

void FileFrame::paintEvent(QPaintEvent *event)
{
	this->updateSvgPreviews();
	this->updatePreviewPixmaps();
	TextFrame::paintEvent(event);
}

void FileFrame::resizeEvent(QResizeEvent *event)
{
	if (!this->m_labels.isEmpty()) {
		int width = this->width() - 60;
		int height = this->height() - 80;
		int label_size = std::min(width, height);
		int start_x = (this->width() - label_size)/2;
		int start_y = (this->height() - label_size)/2;

		for (auto pair : this->m_labels) {
			QLabel *label = pair.first;
			label->setGeometry(start_x, start_y, label_size, label_size);
		}

		/* Cache the physical pixel size, including the display's scale. */
		this->updatePreviewPixmaps();

		if (this->m_labels.count() == 2) {
			this->m_labels[0].first->move(this->m_labels[0].first->pos()-QPoint(15, 10));
			this->m_labels[1].first->move(this->m_labels[1].first->pos()+QPoint(15, 10));
			this->m_labels[1].first->raise();
		} else if (this->m_labels.count() == 3) {
			this->m_labels[0].first->move(this->m_labels[1].first->pos()-QPoint(30, 20));
			this->m_labels[1].first->raise();
			this->m_labels[2].first->move(this->m_labels[1].first->pos()+QPoint(30, 20));
			this->m_labels[2].first->raise();
		}
	}

	if (!this->m_filename.isEmpty()) {
		QFontMetrics font(this->font());
		QString filename = this->m_filename;
		QFileInfo fileinfo(this->m_filename);
		QString basename = fileinfo.completeBaseName();
		QString dirname = fileinfo.absoluteDir().path() + "/";

		if (!fileinfo.suffix().isEmpty())
			basename += "." + fileinfo.suffix();
		int basename_size = font.horizontalAdvance(basename);
		if (basename_size > this->width() - 20) {
			basename = font.elidedText(basename, Qt::ElideLeft, this->width() - 20);
			this->setMaskFrameText("<span>" + basename.toHtmlEscaped() + "</span>");
		} else {
			int dirname_size = font.horizontalAdvance(dirname);
			if (dirname_size > this->width() - 20 - basename_size) {
				 dirname = font.elidedText(dirname, Qt::ElideLeft, this->width() - 20 - basename_size);
			}

			this->setMaskFrameText("<span>" + (dirname + basename).toHtmlEscaped() + "</span>");
		}
	}

	TextFrame::resizeEvent(event);
}

/* Lay out only the bounded excerpt, and only while searching. Keep the
 * original label and clipboard data intact, including any rich formatting. */
class StackedWidget::TextPreview final : public TextFrame
{
public:
	using TextFrame::TextFrame;

	void setSearchQuery(const QString &query)
	{
		if (query == m_query) return;
		m_query = query;
		if (query.isEmpty()) m_document.reset();
		update();
	}

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	QRect prepareLayout(void);
	void drawMatch(QPainter &painter, const QTextCursor &match) const;
	QString m_query;
	std::unique_ptr<QTextDocument> m_document;
};

QRect StackedWidget::TextPreview::prepareLayout(void)
{
	/* Match QLabel's indent, word wrapping and plain-text tab stops. */
	const bool rtl = text().isRightToLeft();
	const int automatic = frameWidth() ? fontMetrics().horizontalAdvance('x')/2 : 0;
	const int inset = indent() >= 0 ? indent() : automatic;
	const QRect area = contentsRect().adjusted(rtl ? 0 : inset, inset, rtl ? -inset : 0, 0);
	if (area.isEmpty()) return {};
	if (!m_document || m_document->defaultFont() != font()) {
		const bool rich = textFormat() == Qt::RichText;
		m_document = std::make_unique<QTextDocument>();
		m_document->setDocumentMargin(0);
		m_document->setDefaultFont(font());
		QTextOption option(Qt::AlignLeft);
		option.setTextDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
		option.setWrapMode(QTextOption::WordWrap);
		if (!rich)
			option.setTabStopDistance(qRound(QFontMetricsF(font()).horizontalAdvance('x')*8));
		m_document->setDefaultTextOption(option);
		if (rich) m_document->setHtml(text());
		else m_document->setPlainText(text().replace('\r', ' '));
	}
	if (m_document->textWidth() != area.width()) m_document->setTextWidth(area.width());
	return area;
}

void StackedWidget::TextPreview::drawMatch(QPainter &painter, const QTextCursor &match) const
{
	/* One match can cross several visual lines within the same block. */
	const auto block = match.block();
	const QPointF origin = m_document->documentLayout()->blockBoundingRect(block).topLeft();
	const int start = match.selectionStart() - block.position();
	const int end = match.selectionEnd() - block.position();
	const auto *lines = block.layout();
	for (int i = 0; i < lines->lineCount(); ++i) {
		const auto line = lines->lineAt(i);
		if (line.textStart() >= end) break;
		const int first = qMax(start, line.textStart());
		const int last = qMin(end, line.textStart() + line.textLength());
		if (first >= last) continue;
		const qreal x = line.cursorToX(first);
		const QRectF mark(x, line.y(), line.cursorToX(last) - x, line.height());
		painter.drawRoundedRect(mark.normalized().translated(origin).adjusted(-1, 0, 1, 0), 3, 3);
	}
}

void StackedWidget::TextPreview::paintEvent(QPaintEvent *event)
{
	if (m_query.isEmpty()) return TextFrame::paintEvent(event);
	const QRect area = prepareLayout();
	if (area.isEmpty()) return;
	QTextCursor match = m_document->find(m_query);
	if (match.isNull()) return TextFrame::paintEvent(event);

	/* Code cards have a dark surface even with the light theme. */
	const QColor normal = palette().color(foregroundRole());
	const bool dark = normal.lightness() > 127;
	QColor tint(dark ? "#57CFA4" : "#48B98D");
	tint.setAlphaF(0.29);
	QTextCharFormat ink;
	ink.setForeground(QColor(dark ? "#C5F8E1" : "#0A503E"));
	QPainter painter(this);
	painter.setClipRect(area.adjusted(-1, 0, 1, 0));
	painter.translate(area.topLeft());
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	painter.setBrush(tint);
	QAbstractTextDocumentLayout::PaintContext context;
	context.palette = palette();
	context.palette.setColor(QPalette::Text, normal);
	for (; !match.isNull(); match = m_document->find(m_query, match)) {
		context.selections.append({match, ink});
		drawMatch(painter, match);
	}
	painter.setClipRect(QRect(QPoint(), area.size()));
	m_document->documentLayout()->draw(&painter, context);
}

void StackedWidget::setSearchQuery(const QString &query)
{
	if (m_textPreview) m_textPreview->setSearchQuery(query);
}

StackedWidget::StackedWidget(QWidget *parent) : QStackedWidget(parent)
{
	this->setObjectName("Context");
}

StackedWidget::~StackedWidget()
{}

void StackedWidget::setImage(const HistoryEntry &entry, const QSize &originalSize)
{
	PixmapFrame *pixmap_frame = new PixmapFrame(entry, this);
	QString s = QString("%1x%2 ").arg(originalSize.width()).arg(originalSize.height()) + QObject::tr("px");
	pixmap_frame->setMaskFrameText(s);

	this->addWidget(pixmap_frame);
}

void StackedWidget::setText(QString &s)
{
	if (QColor(s).isValid()) {
		this->addWidget(new ColorFrame(s, this));
		return;
	}
	m_textPreview = new TextPreview(this);

	/* Cards only display a short excerpt. Keep the full value in the entry
	 * and search text, without making QLabel lay out a multi-megabyte log. */
	m_textPreview->setTextFormat(Qt::PlainText);
	m_textPreview->setText(textPreview(s));
	m_textPreview->setIndent(4);
	m_textPreview->setMaskFrameText(QString("%1 ").arg(s.size()) + QObject::tr("characters"));

	this->addWidget(m_textPreview);
}

void StackedWidget::setRichText(QString &richText, QString &plainText)
{
	if (QColor(plainText.trimmed()).isValid()) {
		this->addWidget(new ColorFrame(plainText, this));
		return;
	}
	m_textPreview = new TextPreview(this);

	/* Do not slice HTML through tags. Oversized markup uses the plain-text
	 * excerpt; ordinary rich snippets retain their original formatting. */
	const QString preview = textPreview(plainText);
	const bool excerpt = richText.size() > richPreviewLimit || preview != plainText;
	m_textPreview->setTextFormat(excerpt ? Qt::PlainText : Qt::RichText);
	m_textPreview->setText(excerpt ? preview : richText);
	m_textPreview->setMaskFrameText(QString("%1 ").arg(plainText.size()) + QObject::tr("characters"));

	this->addWidget(m_textPreview);
}

bool StackedWidget::setUrls(QList<QUrl> &urls)
{
	FileFrame *file_frame = new FileFrame(this);

	if (!file_frame->setUrls(urls)) {
		delete file_frame;
		return false;
	}

	if (urls.count() > 1)
		file_frame->setMaskFrameText(QObject::tr("MultiPath"));
	else {
		file_frame->setFilename(urls[0].toLocalFile());
	}

	this->addWidget(file_frame);

	return true;
}
