#include "ui/common/roundedwidgets.h"
#include "platform/windowintegration.h"

#include <QApplication>
#include <QtCore/qapplicationstatic.h>
#include <QCache>
#include <QtWidgets/qdrawutil.h>
#include <QFocusEvent>
#include <QImage>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>

namespace {

struct SurfaceKey
{
	QSize size;
	qreal ratio;
	QColor fill;
	QColor border;
	qreal radius = 0;
	qreal borderWidth = 0;
	int corners = 0; // 0: all, 1: top only, 2: bottom only
	bool gradient = false;

	bool operator==(const SurfaceKey &other) const
	{
		return size == other.size && ratio == other.ratio && fill == other.fill &&
			border == other.border && radius == other.radius && borderWidth == other.borderWidth &&
			corners == other.corners && gradient == other.gradient;
	}

	friend size_t qHash(const SurfaceKey &key, size_t seed = 0) noexcept
	{
		return qHashMulti(seed, key.size.width(), key.size.height(), key.ratio, key.fill.rgba(),
			key.border.rgba(), key.radius, key.borderWidth, key.corners, key.gradient);
	}
};

/* A single Retina card background costs over 1 MiB. Keep the rendered
 * surfaces here only, so scrolling past a card cannot pin its pixels. */
using SurfaceCache = QCache<SurfaceKey, QPixmap>;
Q_APPLICATION_STATIC(SurfaceCache, surfaces, 2 * 1024 * 1024)

/* The largest radius is 18 DIP. Leave room for antialiasing on each
 * side of the corner, and stretch only the uniform part of each edge. */
constexpr int cornerMargin = 24;
constexpr int tileSize = 64;

SurfaceKey surfaceStyle(QWidget *widget, RoundedRole role)
{
	const bool dark = qApp->property("pastesDark").toBool();
	QWidget *card = widget;
	while (card && card->objectName() != "PasteItemFrame")
		card = card->parentWidget();
	const QString kind = card ? card->property("contentKind").toString() : QString();
	SurfaceKey style;
	style.size = widget->size();
	style.ratio = widget->devicePixelRatioF();
	style.fill = Qt::transparent;
	style.border = Qt::transparent;
	switch (role) {
	case RoundedRole::Panel:
		if (Platform::panelAppearance().nativeBackdrop) {
			style.fill = QColor(dark ? "#181818" : "#F4F4EF");
			const bool active = widget->window()->property("pastesPanelBackdrop").toBool();
			if (active)
				/* Leave the blurred background visible; the light theme uses darker ink. */
				style.fill.setAlpha(dark ? 72 : 168);
			style.border = dark ? QColor(255, 255, 255, 76) : QColor(0, 0, 0, 64);
			/* Keep the glass outline one physical pixel wide on HiDPI displays. */
			style.borderWidth = 1/widget->devicePixelRatioF();
		} else {
			style.fill = dark ? QColor("#181818") : QColor(244, 244, 239, 245);
			style.border = dark ? QColor(190, 190, 190, 38) : QColor(66, 88, 75, 32);
			style.borderWidth = 1;
		}
		style.radius = Platform::panelAppearance().cornerRadius;
		style.corners = 1;
		break;
	case RoundedRole::Card:
		style.fill = QColor(dark ? "#282828" : "#FFFDF8");
		style.border = QColor(dark ? "#414141" : "#DADFD4");
		if (kind == "link") style.fill = QColor(dark ? "#282828" : "#F5FAF5");
		if (kind == "image") style.fill = QColor(dark ? "#282828" : "#F0F5F1");
		if (kind == "code") {
			style.fill = QColor(dark ? "#202020" : "#203B34");
			style.border = QColor(dark ? "#393939" : "#315148");
		}
		style.radius = 14; style.borderWidth = 1;
		if (widget->property("selected").toBool()) {
			style.border = QColor(dark ? "#76C5AA" : "#359782");
			style.borderWidth = 2;
		}
		if (widget->property("pressed").toBool())
			style.fill = dark ? style.fill.lighter(108) : style.fill.darker(103);
		break;
	case RoundedRole::Search:
		style.fill = QColor(dark ? "#242424" : "#FCFCF8");
		style.border = QColor(dark ? "#434343" : "#D8DED2");
		if (widget->underMouse()) style.border = QColor(dark ? "#5A5A5A" : "#AEBFB0");
		if (widget->hasFocus()) {
			style.fill = QColor(dark ? "#2A2A2A" : "#FFFDF8");
			style.border = QColor(dark ? "#76C5AA" : "#359782");
		}
		style.radius = 11; style.borderWidth = 1;
		break;
	case RoundedRole::HistoryBadge:
		style.fill = QColor(dark ? "#2A2A2A" : "#E0EDE4"); style.radius = 10;
		break;
	case RoundedRole::Number:
		style.fill = dark ? QColor(42, 42, 42, 230) : QColor(255, 253, 248, 220);
		style.border = QColor(dark ? "#525252" : "#D8E0D5");
		style.radius = 6; style.borderWidth = 1;
		break;
	case RoundedRole::MenuButton:
		if (widget->property("primary").toBool()) {
			style.fill = QColor(dark ? "#76C5AA" : "#237B68");
			if (widget->underMouse()) style.fill = QColor(dark ? "#8BD3BA" : "#2A8B76");
			if (static_cast<QPushButton *>(widget)->isDown())
				style.fill = QColor(dark ? "#65B59A" : "#1C6958");
			style.radius = 10;
			break;
		}
		/* The panel menu's background lasts only for the button press. */
		if (widget->objectName() != "PanelMenu" && widget->underMouse())
			style.fill = QColor(dark ? "#333333" : "#E3EAE0");
		if (static_cast<QPushButton *>(widget)->isDown())
			style.fill = QColor(dark ? "#3D3D3D" : "#D7E1D3");
		if (widget->property("destructive").toBool() && widget->underMouse())
			style.fill = QColor(dark ? "#563B34" : "#F6E7DF");
		if (widget->hasFocus()) {
			style.border = QColor(dark ? "#76C5AA" : "#359782");
			style.borderWidth = 1;
		}
		style.radius = 10;
		break;
	case RoundedRole::Preview:
		style.fill = QColor(dark ? "#1F1F1F" : "#F4F4EF");
		if (widget->window()->property("pastesDialogBackdrop").toBool())
			style.fill.setAlpha(dark ? 184 : 168);
		style.border = QColor(dark ? "#414141" : "#DADFD4");
		if (!dark && Platform::dialogAppearance().nativeControls)
			style.border = QColor(0, 0, 0, 64);
		style.radius = 18; style.borderWidth = 1;
		break;
	case RoundedRole::PreviewContent:
		style.fill = QColor(dark ? "#282828" : "#FFFDF8");
		style.border = QColor(dark ? "#3D3D3D" : "#E1E5DA");
		style.radius = 12; style.borderWidth = 1;
		break;
	case RoundedRole::Content:
		if (widget->property("swatchColor").isValid()) {
			style.fill = widget->property("swatchColor").value<QColor>();
			style.radius = 12; style.corners = 2;
		}
		break;
	case RoundedRole::Footer: {
		style.radius = 12; style.corners = 2;
		QWidget *content = widget->parentWidget();
		if (content->objectName() == "ContextPixmapFrame") {
			style.fill = QColor(dark ? "#282828" : "#F0F5F1");
		} else {
			style.gradient = true;
			style.fill = QColor(dark ? "#282828" : "#FFFDF8");
			if (kind == "code") style.fill = QColor(dark ? "#202020" : "#203B34");
		}
		break;
	}
	}
	return style;
}

}

QPixmap RoundedSurface::tile(QWidget *widget, RoundedRole role)
{
	SurfaceKey style = surfaceStyle(widget, role);
	style.size.setWidth(qMin(tileSize, style.size.width()));
	if (!style.gradient) style.size.setHeight(qMin(tileSize, style.size.height()));
	if ((style.fill.alpha() == 0 && style.border.alpha() == 0) || style.size.isEmpty())
		return {};
	if (const auto *cached = surfaces->object(style)) return *cached;

	const QSize pixels(qCeil(style.size.width()*style.ratio), qCeil(style.size.height()*style.ratio));
	QImage image(pixels*2, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	QPainter render(&image);
	render.setRenderHint(QPainter::Antialiasing);
	render.scale(qreal(image.width())/style.size.width(), qreal(image.height())/style.size.height());
	const qreal inset = style.borderWidth/2;
	const QRectF rect(inset, inset, style.size.width()-2*inset, style.size.height()-2*inset);
	const qreal radius = qMax(qreal(0), qMin(style.radius-inset, qMin(rect.width(), rect.height())/2));
	QPainterPath path;
	const qreal arc = radius*0.5522847498;
	if (style.corners == 0) {
		path.addRoundedRect(rect, radius, radius);
	} else if (style.corners == 1) {
		path.moveTo(rect.left(), rect.bottom());
		path.lineTo(rect.left(), rect.top()+radius);
		path.cubicTo(rect.left(), rect.top()+radius-arc, rect.left()+radius-arc, rect.top(),
			rect.left()+radius, rect.top());
		path.lineTo(rect.right()-radius, rect.top());
		path.cubicTo(rect.right()-radius+arc, rect.top(), rect.right(), rect.top()+radius-arc,
			rect.right(), rect.top()+radius);
		path.lineTo(rect.bottomRight()); path.closeSubpath();
	} else {
		path.moveTo(rect.topLeft()); path.lineTo(rect.topRight());
		path.lineTo(rect.right(), rect.bottom()-radius);
		path.cubicTo(rect.right(), rect.bottom()-radius+arc, rect.right()-radius+arc, rect.bottom(),
			rect.right()-radius, rect.bottom());
		path.lineTo(rect.left()+radius, rect.bottom());
		path.cubicTo(rect.left()+radius-arc, rect.bottom(), rect.left(), rect.bottom()-radius+arc,
			rect.left(), rect.bottom()-radius);
		path.closeSubpath();
	}
	QBrush fill(style.fill);
	if (style.gradient) {
		QLinearGradient gradient(0, 0, 0, style.size.height());
		QColor transparent = style.fill; transparent.setAlpha(0);
		QColor middle = style.fill; middle.setAlpha(qMin(235, style.fill.alpha()));
		gradient.setColorAt(0, transparent); gradient.setColorAt(0.4, middle);
		gradient.setColorAt(1, style.fill); fill = QBrush(gradient);
	}
	render.setBrush(fill);
	render.setPen(style.borderWidth > 0 ? QPen(style.border, style.borderWidth) : QPen(Qt::NoPen));
	render.drawPath(path); render.end();
	QPixmap result = QPixmap::fromImage(image.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
	result.setDevicePixelRatio(style.ratio);
	if (!result.isNull())
		surfaces->insert(style, new QPixmap(result), qsizetype(pixels.width()) * pixels.height() * 4);
	return result;
}

void RoundedSurface::paint(QWidget *widget, RoundedRole role, QPainter &painter)
{
	const QPixmap surface = tile(widget, role);
	if (surface.isNull()) return;
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	const qreal ratio = surface.devicePixelRatio();
	const int x = widget->width() > tileSize ? cornerMargin : 0;
	const int y = widget->height() > tileSize && surface.height() <= qCeil(tileSize*ratio) ? cornerMargin : 0;
	if (!x && !y) {
		painter.drawPixmap(QRectF(widget->rect()), surface, QRectF(surface.rect()));
		return;
	}
	const int px = qRound(x*ratio), py = qRound(y*ratio);
	qDrawBorderPixmap(&painter, widget->rect(), QMargins(x, y, x, y), surface,
		surface.rect(), QMargins(px, py, px, py));
}

RoundedWidget::RoundedWidget(RoundedRole role, QWidget *parent) : QWidget(parent), m_role(role) {}
void RoundedWidget::paintEvent(QPaintEvent *)
{
	QPainter painter(this); RoundedSurface::paint(this, m_role, painter);
}

RoundedLabel::RoundedLabel(RoundedRole role, QWidget *parent) : QLabel(parent), m_role(role) {}
RoundedLabel::RoundedLabel(const QString &text, RoundedRole role, QWidget *parent) : QLabel(text, parent), m_role(role) {}
void RoundedLabel::paintEvent(QPaintEvent *event)
{
	{ QPainter painter(this); RoundedSurface::paint(this, m_role, painter); }
	QLabel::paintEvent(event);
}

RoundedButton::RoundedButton(QWidget *parent) : QPushButton(parent) {}
void RoundedButton::paintEvent(QPaintEvent *event)
{
	{ QPainter painter(this); RoundedSurface::paint(this, RoundedRole::MenuButton, painter); }
	QPushButton::paintEvent(event);
}

DialogCloseButton::DialogCloseButton(QWidget *parent) : QPushButton(parent)
{
	setObjectName("PreviewClose");
	setFixedSize(32, 32);
	setToolTip(QObject::tr("Close (Esc)"));
	setAccessibleName(QObject::tr("Close"));
	setAutoDefault(false);
	setAttribute(Qt::WA_Hover);
}

void DialogCloseButton::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF bounds = QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75);
	QColor fill(Qt::transparent);
	if (underMouse()) fill = QColor("#E81123");
	if (isDown()) fill = QColor("#C50F1F");
	painter.setBrush(fill);
	painter.setPen(hasFocus() && m_keyboardFocus ?
		QPen(QColor(dark ? "#76C5AA" : "#359782"), 1.5) : QPen(Qt::NoPen));
	painter.drawRoundedRect(bounds, 8, 8);
	const QColor ink(underMouse() || isDown() ? "#FFFFFF" : (dark ? "#B5B5B5" : "#43514B"));
	painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
	const QPointF center(width()/2.0, height()/2.0);
	painter.drawLine(center+QPointF(-4.5, -4.5), center+QPointF(4.5, 4.5));
	painter.drawLine(center+QPointF(4.5, -4.5), center+QPointF(-4.5, 4.5));
}

void DialogCloseButton::focusInEvent(QFocusEvent *event)
{
	m_keyboardFocus = event->reason() == Qt::TabFocusReason ||
		event->reason() == Qt::BacktabFocusReason || event->reason() == Qt::ShortcutFocusReason;
	QPushButton::focusInEvent(event);
	update();
}

void DialogCloseButton::focusOutEvent(QFocusEvent *event)
{
	m_keyboardFocus = false;
	QPushButton::focusOutEvent(event);
	update();
}

void DialogCloseButton::mousePressEvent(QMouseEvent *event)
{
	m_keyboardFocus = false;
	QPushButton::mousePressEvent(event);
	update();
}
