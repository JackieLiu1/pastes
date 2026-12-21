#include "ui/history/historytabs.h"
#include "ui/common/favoriteicon.h"

#include <QApplication>
#include <QButtonGroup>
#include <QHBoxLayout>
#include <QPushButton>
#include <QStyle>
#include <QVariantAnimation>
#include <QtMath>

namespace {

enum Page { Clipboard, Favorites };
constexpr int inset = 3;
constexpr int tabIconSize = 16;
constexpr int gap = 5;

/* Keep the whole face as the animation value so a reversal starts at the
 * current width as well as the current position. */
class TabSlide final : public QVariantAnimation
{
public:
	using QVariantAnimation::QVariantAnimation;

protected:
	QVariant interpolated(const QVariant &from, const QVariant &to, qreal t) const override
	{
		const QRectF start = from.toRectF(), end = to.toRectF();
		const qreal travel = end.center().x() - start.center().x();
		const qreal pulse = qSin(qDegreesToRadians(180.0*t));
		const qreal reach = qMin(18.0, qAbs(travel)*.2)*pulse*pulse;
		QRectF face = end;
		face.setWidth(start.width() + (end.width()-start.width())*t + 2*reach);
		face.moveCenter(start.center() + QPointF(travel*t, 0));
		return face;
	}
};

void drawClipboard(QPainter &painter, const QColor &color)
{
	painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	QPainterPath outline;
	outline.moveTo(5.5, 3);
	outline.lineTo(4.5, 3);
	outline.quadTo(2.8, 3, 2.8, 4.7);
	outline.lineTo(2.8, 12.7);
	outline.quadTo(2.8, 14.4, 4.5, 14.4);
	outline.lineTo(11.5, 14.4);
	outline.quadTo(13.2, 14.4, 13.2, 12.7);
	outline.lineTo(13.2, 4.7);
	outline.quadTo(13.2, 3, 11.5, 3);
	outline.lineTo(10.5, 3);
	outline.addRoundedRect(QRectF(5.5, 1.5, 5, 3), 1, 1);
	outline.moveTo(5.5, 7.7);
	outline.lineTo(10.5, 7.7);
	outline.moveTo(5.5, 10.4);
	outline.lineTo(8.7, 10.4);
	painter.drawPath(outline);
}

class TabButton final : public QPushButton
{
public:
	TabButton(Page page, const QVariantAnimation &slide, QWidget *parent)
		: QPushButton(parent), m_page(page), m_slide(slide)
	{
		setObjectName(page == Clipboard ? "HistoryTab" : "FavoritesTab");
		setText(page == Clipboard ? QObject::tr("Clipboard") : QObject::tr("Favorites"));
		setCheckable(true);
		setFlat(true);
		setCursor(Qt::PointingHandCursor);
		setAttribute(Qt::WA_LayoutUsesWidgetRect);
		setAttribute(Qt::WA_Hover);
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		const bool dark = qApp->property("pastesDark").toBool();
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		const auto label = [&](bool active) {
			QFont font = this->font();
			font.setPixelSize(13);
			font.setWeight(active ? QFont::DemiBold : QFont::Medium);
			painter.setFont(font);
			const int width = painter.fontMetrics().horizontalAdvance(text());
			const int x = (this->width() - tabIconSize - gap - width)/2;
			QColor color(dark ? "#B1BCB6" : "#52655C");
			if (underMouse()) color = QColor(dark ? "#F1F1F1" : "#20362C");
			if (active) color = QColor(dark ? "#9CE7C9" : "#12654F");
			painter.setPen(color);
			painter.drawText(QRect(x+tabIconSize+gap, 0, width, height()), Qt::AlignCenter, text());
			painter.save();
			painter.translate(x, (height()-tabIconSize)/2);
			if (m_page == Clipboard) drawClipboard(painter, color);
			else drawFavoriteStar(painter, color, active);
			painter.restore();
		};
		if (m_slide.state() == QAbstractAnimation::Running) {
			/* Change the ink exactly where the moving face crosses the label. */
			const QRectF face = m_slide.currentValue().toRectF().translated(-pos());
			QPainterPath selected;
			selected.addRoundedRect(face.adjusted(inset, inset, -inset, -inset), 8, 8);
			QPainterPath outside;
			outside.addRect(rect());
			painter.setClipPath(outside.subtracted(selected));
			label(false);
			painter.setClipPath(selected);
			label(true);
			painter.setClipping(false);
		} else {
			label(isChecked());
		}
		if (hasFocus() && !underMouse()) {
			painter.setPen(QPen(QColor(dark ? "#76C5AA" : "#359782"), 1.5));
			painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 9, 9);
		}
	}

private:
	Page m_page;
	const QVariantAnimation &m_slide;
};

}

HistoryTabs::HistoryTabs(QWidget *parent)
	: QWidget(parent), m_buttons(new QButtonGroup(this)), m_slide(new TabSlide(this))
{
	auto *layout = new QHBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	QFont label = font();
	label.setPixelSize(13);
	label.setWeight(QFont::DemiBold);
	const QFontMetrics metrics(label);
	int width = 86;
	for (Page page : {Clipboard, Favorites}) {
		auto *button = new TabButton(page, *m_slide, this);
		m_buttons->addButton(button, page);
		layout->addWidget(button);
		width = qMax(width, metrics.horizontalAdvance(button->text()) + tabIconSize + gap + 20);
	}
	for (auto *button : m_buttons->buttons()) button->setFixedSize(width, 36);
	setFixedSize(2*width, 36);
	selectClipboard();

	QEasingCurve easing(QEasingCurve::BezierSpline);
	easing.addCubicBezierSegment({1.0/3, 0}, {2.0/3, 1}, {1, 1});
	m_slide->setEasingCurve(easing);
	connect(m_slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
	connect(m_buttons, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
		if (!checked) return;
		const QRectF target = m_buttons->button(id)->geometry();
		const QRectF start = m_slide->state() == QAbstractAnimation::Running
			? m_slide->currentValue().toRectF()
			: QRectF(m_buttons->button(id == Clipboard ? Favorites : Clipboard)->geometry());
		m_slide->stop();
		if (isVisible() && start != target && style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
			const qreal distance = qAbs(target.center().x()-start.center().x())/target.width();
			m_slide->setDuration(qRound(260*(.87 + .13*distance)));
			m_slide->setStartValue(start);
			m_slide->setEndValue(target);
			m_slide->start();
		}
		update();
		emit favoritesOnlyChanged(id == Favorites);
	});
}

void HistoryTabs::selectClipboard(void)
{
	m_buttons->button(Clipboard)->setChecked(true);
}

void HistoryTabs::hideEvent(QHideEvent *event)
{
	m_slide->stop();
	QWidget::hideEvent(event);
}

void HistoryTabs::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF track = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
	painter.setBrush(QColor(dark ? "#191E1D" : "#E5EAE3"));
	painter.setPen(dark ? QColor(255, 255, 255, 32) : QColor(41, 58, 53, 40));
	painter.drawRoundedRect(track, 10, 10);
	const QColor glint = dark ? QColor(255, 255, 255, 18) : QColor(255, 255, 255, 235);
	for (auto *button : m_buttons->buttons()) {
		if (!button->underMouse() || button->isChecked()) continue;
		painter.setPen(glint);
		painter.setBrush(QColor(255, 255, 255, dark ? 13 : 128));
		painter.drawRoundedRect(button->geometry().adjusted(inset, inset, -inset, -inset), 8, 8);
	}

	auto *checked = m_buttons->checkedButton();
	const QRectF selection = m_slide->state() == QAbstractAnimation::Running
		? m_slide->currentValue().toRectF() : QRectF(checked->geometry());
	const QRectF face = selection.adjusted(inset, inset, -inset, -inset);
	const int shade = checked->isDown() ? 105 : 100;
	QLinearGradient fill(face.topLeft(), face.bottomLeft());
	fill.setColorAt(0, QColor(dark ? "#20493F" : "#DDF4E9").darker(shade));
	fill.setColorAt(1, QColor(dark ? "#1C4038" : "#CDEADC").darker(shade));
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, dark ? 52 : 18));
	painter.drawRoundedRect(face.translated(0, 1), 8, 8);
	painter.setBrush(fill);
	painter.setPen(dark ? QColor(135, 219, 184, 74) : QColor(39, 124, 93, 80));
	painter.drawRoundedRect(face.adjusted(.5, .5, -.5, -.5), 7.5, 7.5);
	painter.setBrush(Qt::NoBrush);
	painter.setPen(glint);
	painter.drawRoundedRect(face.adjusted(1.5, 1.5, -1.5, -1.5), 6.5, 6.5);
}
