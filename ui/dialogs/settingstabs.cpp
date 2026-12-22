#include "ui/dialogs/settingstabs.h"
#include "ui/common/controlmotion.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTabBar>

namespace {

enum Page { General, Shortcuts, Sync, PageCount };
constexpr int glyphSize = 17;
constexpr int gap = 6;

void drawIcon(QPainter &painter, int page)
{
	painter.scale(glyphSize/20.0, glyphSize/20.0);
	painter.setPen(QPen(painter.pen().color(), 1.55, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	switch (page) {
	case General:
		painter.drawLine(QLineF(2, 6, 5, 6));
		painter.drawLine(QLineF(9.5, 6, 18, 6));
		painter.drawLine(QLineF(2, 14, 10.5, 14));
		painter.drawLine(QLineF(15, 14, 18, 14));
		painter.drawEllipse(QPointF(7.25, 6), 2.25, 2.25);
		painter.drawEllipse(QPointF(12.75, 14), 2.25, 2.25);
		break;
	case Shortcuts:
		painter.drawRoundedRect(QRectF(1.35, 4, 17.3, 12), 2.5, 2.5);
		for (int row = 0; row < 2; ++row)
			for (int key = 0; key < 4; ++key)
				painter.drawPoint(QPointF(4.75+key*3.5, 7.4+row*2.7));
		painter.drawLine(QLineF(7, 12.9, 13, 12.9));
		break;
	case Sync: {
		const QRectF circle(2.6, 2.6, 14.8, 14.8);
		QPainterPath arrow;
		arrow.arcMoveTo(circle, 170);
		arrow.arcTo(circle, 170, -129);
		arrow.lineTo(17.3, 7);
		arrow.moveTo(17.3, 2.8);
		arrow.lineTo(17.3, 7);
		arrow.lineTo(13.1, 7);
		painter.drawPath(arrow);
		painter.translate(20, 20);
		painter.rotate(180);
		painter.drawPath(arrow);
		break;
	}
	}
}

class SettingsTabBar final : public QTabBar
{
public:
	explicit SettingsTabBar(QWidget *parent) : QTabBar(parent), m_slide(this)
	{
		setMouseTracking(true);
		setExpanding(false);
		QEasingCurve fade(QEasingCurve::BezierSpline);
		fade.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
		for (auto &ink : m_ink) {
			ink.setStartValue(0.0);
			ink.setEndValue(1.0);
			ink.setDuration(145);
			ink.setEasingCurve(fade);
			connect(&ink, &QVariantAnimation::valueChanged, this, [this] { update(); });
		}
		QEasingCurve easing(QEasingCurve::BezierSpline);
		easing.addCubicBezierSegment({.22, .78}, {.21, 1}, {1, 1});
		m_slide.setEasingCurve(easing);
		m_slide.setDuration(185);
		connect(&m_slide, &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(this, &QTabBar::currentChanged, this, [this](int index) {
			const qreal start = m_slide.state() == QAbstractAnimation::Running ?
				m_slide.currentValue().toReal() : m_selected;
			m_slide.stop();
			m_selected = index;
			if (isVisible() && start >= 0 && index >= 0 && start != index &&
			    style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0) {
				m_slide.setStartValue(start);
				m_slide.setEndValue(qreal(index));
				m_slide.start();
			}
			updateInk();
		});
	}

protected:
	QSize tabSizeHint(int) const override
	{
		const QFontMetrics metrics(labelFont());
		int width = 102;
		for (int i = 0; i < count(); ++i)
			width = qMax(width, metrics.horizontalAdvance(tabText(i))+glyphSize+gap+18);
		return QSize(width, 42);
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		QTabBar::mouseMoveEvent(event);
		const int hover = tabAt(event->position().toPoint());
		if (hover == m_hover) return;
		m_hover = hover;
		updateInk();
	}

	void leaveEvent(QEvent *event) override
	{
		m_hover = -1;
		updateInk();
		QTabBar::leaveEvent(event);
	}

	void hideEvent(QHideEvent *event) override
	{
		m_slide.stop();
		m_hover = -1;
		updateInk();
		QTabBar::hideEvent(event);
	}

	void keyPressEvent(QKeyEvent *event) override
	{
		if (event->modifiers() == Qt::NoModifier &&
		    (event->key() == Qt::Key_Home || event->key() == Qt::Key_End)) {
			setCurrentIndex(event->key() == Qt::Key_Home ? 0 : count()-1);
			return;
		}
		QTabBar::keyPressEvent(event);
	}

	void paintEvent(QPaintEvent *) override
	{
		if (currentIndex() < 0) return;
		const bool dark = qApp->property("pastesDark").toBool();
		const QColor active(dark ? "#A8EED3" : "#115F4B");
		const QColor muted(dark ? "#B8C6BF" : "#475A50");
		const QColor jade(dark ? "#76C5AA" : "#007F6C");
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setFont(labelFont());
		for (int i = 0; i < count(); ++i) {
			const QRect bounds = tabRect(i).adjusted(0, 0, 0, -2);
			const int width = painter.fontMetrics().horizontalAdvance(tabText(i));
			const int x = bounds.left()+(bounds.width()-glyphSize-gap-width)/2;
			const qreal ink = i < PageCount ? m_ink[i].currentValue().toReal() : qreal(i == currentIndex());
			painter.setPen(ControlMotion::blend(muted, active, ink));
			painter.drawText(QRect(x+glyphSize+gap, bounds.top(), width, bounds.height()),
				Qt::AlignCenter, tabText(i));
			painter.save();
			painter.translate(x, QRectF(bounds).center().y()-glyphSize*.5);
			drawIcon(painter, i);
			painter.restore();
			if (i == currentIndex() && hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
				painter.setPen(QPen(jade, 1.5));
				painter.drawRoundedRect(bounds.adjusted(2, 3, -2, -4), 8, 8);
			}
		}

		/* Interpolate tab positions, keeping the underline the same size throughout. */
		const QRectF target = tabRect(currentIndex());
		qreal center = target.center().x();
		if (m_slide.state() == QAbstractAnimation::Running) {
			const qreal offset = m_slide.currentValue().toReal()-currentIndex();
			center += offset*target.width()*(isRightToLeft() ? -1 : 1);
		}
		painter.setPen(Qt::NoPen);
		painter.setBrush(jade);
		painter.drawRoundedRect(QRectF(center-28, target.bottom()-2.5, 56, 2.5), 1.25, 1.25);
	}

private:
	QFont labelFont(void) const
	{
		QFont label = font();
		label.setPixelSize(13);
		label.setWeight(QFont::DemiBold);
		return label;
	}

	void updateInk(void)
	{
		for (int i = 0; i < PageCount; ++i)
			ControlMotion::animate(this, m_ink[i], i == currentIndex() || i == m_hover);
	}

	QVariantAnimation m_slide;
	QVariantAnimation m_ink[PageCount];
	int m_selected = -1;
	int m_hover = -1;
};

}

SettingsTabs::SettingsTabs(QWidget *parent) : QTabWidget(parent)
{
	setObjectName("SettingsTabs");
	setTabBar(new SettingsTabBar(this));
	setDocumentMode(true);
	tabBar()->setDrawBase(false);
}
