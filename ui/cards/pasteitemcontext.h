#ifndef PASTEITEMCONTEXT_H
#define PASTEITEMCONTEXT_H

#include <QLabel>
#include <QFutureWatcher>
#include <QPixmap>
#include <QWidget>
#include <QUrl>
#include <QStackedWidget>
#include <QPainter>
#include <QStyleOption>
#include "core/itemdata.h"
#include "ui/common/roundedwidgets.h"

#define LABEL_HEIGHT	30

class TextFrame : public RoundedLabel
{
public:
	TextFrame(QWidget *parent = nullptr);

	void setMaskFrameText(QString);

protected:
	void resizeEvent(QResizeEvent *event) override;

private:
	QLabel	*m_mask_label;
};

class ColorFrame : public QLabel
{
public:
	ColorFrame(const QString &text, QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	QColor m_color;
	QColor m_background;
	QColor m_foreground;
};

class PixmapFrame : public TextFrame
{
public:
	PixmapFrame(const HistoryEntry &entry, QWidget *parent = nullptr);
	~PixmapFrame(void) override;

private:
	HistoryEntry m_entry;
	QFutureWatcher<QImage> *m_loading = nullptr;
	void cancelPreview(void);
	QPixmap cachePreview(const QImage &preview, const QSize &available);
	QPixmap previewPixmap(const QSize &available);

protected:
	void hideEvent(QHideEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
};

class FileFrame : public TextFrame
{
public:
	FileFrame(QWidget *parent = nullptr);
	~FileFrame();

	bool setUrls(QList<QUrl> &);

	void setFilename(QString filename)
	{
		this->m_filename = filename;
	}

protected:
	void resizeEvent(QResizeEvent *event) override;
	void paintEvent(QPaintEvent *event) override;

private:
	void updateSvgPreviews(void);
	void updatePreviewPixmaps(void);
	QList<QPair<QLabel *, QPixmap>> m_labels;
	struct SvgSource { int label; QUrl url; QPixmap icon; };
	QList<SvgSource> m_svg_sources;
	int m_svg_preview_pixels = 0;
	QString				m_filename;
	/* Cache by logical size and display scale to skip redundant resizes. */
	int				m_last_label_size = -1;
	qreal			m_last_label_ratio = 0;
};

class StackedWidget : public QStackedWidget
{
public:
	StackedWidget(QWidget *parent = nullptr);
	~StackedWidget();

	void setImage(const HistoryEntry &entry, const QSize &originalSize);
	void setText(QString &);
	void setRichText(QString &richText, QString &plainText);
	bool setUrls(QList<QUrl> &);

private:
	PixmapFrame	*m_pixmap_frame;
	TextFrame	*m_text_frame;
	TextFrame	*m_richtext_frame;
	FileFrame	*m_file_frame;
};

#endif // PASTEITEMCONTEXT_H
