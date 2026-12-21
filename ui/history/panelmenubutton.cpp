#include "ui/history/panelmenubutton.h"
#include "ui/history/controlmotion.h"
#include "platform/menuintegration.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>

namespace {
constexpr int strokeTime = 180;
constexpr int stagger = 18;
constexpr int fadeTime = 160;
}

PanelMenuButton::PanelMenuButton(QWidget *parent)
	: QPushButton(parent), m_menu(new QMenu(this)), m_motion(this)
{
	setObjectName("PanelMenu");
	setToolTip(QObject::tr("Menu"));
	setAccessibleName(toolTip());
	setFixedSize(36, 36);
	setFlat(true);
	setFocusPolicy(Qt::TabFocus);
	setAttribute(Qt::WA_LayoutUsesWidgetRect);
	setAttribute(Qt::WA_Hover);
	m_hover.setDuration(fadeTime);
	m_hover.setEasingCurve(QEasingCurve::OutCubic);
	m_hover.setStartValue(0.0);
	m_hover.setEndValue(1.0);
	m_motion.setObjectName("PanelMenuMotion");
	m_motion.setDuration(strokeTime + 2*stagger);
	m_motion.setStartValue(0.0);
	m_motion.setEndValue(qreal(m_motion.duration()));
	for (auto *motion : {&m_hover, &m_motion})
		connect(motion, &QVariantAnimation::valueChanged, this, [this] { update(); });

	/* The native menu also emits these signals, even when the QMenu itself
	 * never becomes visible. Reversing on dismissal covers cancellation. */
	connect(m_menu, &QMenu::aboutToShow, this, [this] {
		ControlMotion::animate(this, m_motion, true);
	});
	connect(m_menu, &QMenu::aboutToHide, this, [this] {
		ControlMotion::animate(this, m_motion, false);
	});
	m_menu->installEventFilter(this);
	connect(this, &QPushButton::clicked, this, [this] {
		if (!m_menu->isEmpty()) Platform::popupMenu(m_menu, this);
	});
}

bool PanelMenuButton::eventFilter(QObject *object, QEvent *event)
{
	if (object == m_menu && event->type() == QEvent::MouseButtonPress) {
		auto *mouse = static_cast<QMouseEvent *>(event);
		/* A second click on the anchor dismisses the Qt popup. Replaying
		 * that press to the button would immediately open it again. */
		if (rect().contains(mapFromGlobal(mouse->globalPosition().toPoint())))
			m_menu->setAttribute(Qt::WA_NoMouseReplay);
	}
	return QPushButton::eventFilter(object, event);
}

void PanelMenuButton::enterEvent(QEnterEvent *event)
{
	ControlMotion::animate(this, m_hover, true);
	QPushButton::enterEvent(event);
}

void PanelMenuButton::leaveEvent(QEvent *event)
{
	ControlMotion::animate(this, m_hover, false);
	QPushButton::leaveEvent(event);
}

void PanelMenuButton::hideEvent(QHideEvent *event)
{
	for (auto *motion : {&m_hover, &m_motion}) {
		motion->stop();
		motion->setCurrentTime(0);
	}
	QPushButton::hideEvent(event);
}

void PanelMenuButton::keyPressEvent(QKeyEvent *event)
{
	if (event->modifiers() == Qt::NoModifier && (event->key() == Qt::Key_Return ||
	    event->key() == Qt::Key_Enter || event->key() == Qt::Key_Down)) {
		if (!event->isAutoRepeat()) click();
		event->accept();
		return;
	}
	QPushButton::keyPressEvent(event);
}

void PanelMenuButton::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	const qreal ms = m_motion.currentValue().toReal();
	const QEasingCurve ease(QEasingCurve::OutCubic);
	const qreal open = ease.valueForProgress(qMin(1.0, ms/fadeTime));
	const qreal hover = m_hover.currentValue().toReal();
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF frame(rect());
	const auto surface = [&](const QBrush &fill, const QColor &rim, qreal opacity) {
		if (opacity <= 0) return;
		painter.setOpacity(opacity);
		painter.setPen(QPen(rim, 1));
		painter.setBrush(fill);
		painter.drawRoundedRect(frame.adjusted(.5, .5, -.5, -.5), 9.5, 9.5);
		painter.setPen(QColor(255, 255, 255, dark ? 21 : 236));
		painter.setBrush(Qt::NoBrush);
		painter.drawRoundedRect(frame.adjusted(1.5, 1.5, -1.5, -1.5), 8.5, 8.5);
	};
	const QColor hot(dark ? "#373B39" : "#FFFEFA");
	const QColor pressed(dark ? "#3D3D3D" : "#D7E1D3");
	surface(isDown() ? pressed : hot, dark ? QColor(255, 255, 255, 31) : QColor(41, 58, 53, 42),
		isDown() ? 1 : hover*(1-open));
	QLinearGradient jade(frame.topLeft(), frame.bottomLeft());
	jade.setColorAt(0, QColor(dark ? "#20493F" : "#DDF4E9"));
	jade.setColorAt(1, QColor(dark ? "#1C4038" : "#CDEADC"));
	surface(jade, dark ? QColor(135, 219, 184, 74) : QColor(39, 124, 93, 82), open);
	painter.setOpacity(1);
	if (hasFocus() && !underMouse()) {
		painter.setPen(QPen(QColor(dark ? "#76C5AA" : "#359782"), 1.5));
		painter.drawRoundedRect(frame.adjusted(1, 1, -1, -1), 9, 9);
	}

	painter.translate(frame.center());
	if (isDown()) painter.scale(.87, .87);
	painter.setPen(Qt::NoPen);
	painter.setBrush(ControlMotion::blend(QColor(dark ? "#B2C6BD" : "#465E53"),
		QColor(dark ? "#9CE7C9" : "#12654F"), qMax(hover, open)));
	for (int i = 0; i < 3; ++i) {
		const qreal amount = ease.valueForProgress(qBound(0.0, (ms-i*stagger)/strokeTime, 1.0));
		const qreal w = 3 + 11*amount;
		const qreal h = 3 - amount;
		const qreal y = (i-1)*(5.25-.25*amount);
		painter.drawRoundedRect(QRectF(-w/2, y-h/2, w, h), h/2, h/2);
	}
}
