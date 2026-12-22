#include "ui/dialogs/syncfield.h"
#include "ui/common/controlmotion.h"

#include <QApplication>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

namespace {

constexpr int halo = 2;
constexpr int inset = 9;
constexpr int iconSize = 16;
constexpr int gap = 8;
constexpr int radius = 9;
constexpr int fieldHeight = 32;

QPainterPath symbol(SyncField::Icon icon)
{
	QPainterPath path;
	switch (icon) {
	case SyncField::Icon::Folder:
		path.moveTo(2, 8);
		path.lineTo(2, 5);
		path.quadTo(2, 3, 4, 3);
		path.lineTo(7.2, 3);
		path.cubicTo(7.9, 3, 8.3, 3.2, 8.8, 3.8);
		path.lineTo(10, 5.1);
		path.lineTo(16, 5.1);
		path.quadTo(18, 5.1, 18, 7.1);
		path.lineTo(18, 15);
		path.quadTo(18, 17, 16, 17);
		path.lineTo(4, 17);
		path.quadTo(2, 17, 2, 15);
		path.closeSubpath();
		path.lineTo(18, 8);
		break;
	case SyncField::Icon::Account:
		path.addEllipse(QPointF(10, 6.1), 3.5, 3.5);
		path.moveTo(3.1, 17.2);
		path.cubicTo(3.4, 13.9, 5.9, 12.2, 10, 12.2);
		path.cubicTo(14.1, 12.2, 16.6, 13.9, 16.9, 17.2);
		break;
	case SyncField::Icon::Lock:
		path.addRoundedRect(QRectF(3.3, 8.4, 13.4, 9), 2.1, 2.1);
		path.moveTo(6.2, 8.4);
		path.arcTo(QRectF(6.2, 2.2, 7.6, 7.6), 180, -180);
		path.lineTo(13.8, 8.4);
		path.moveTo(10, 12);
		path.lineTo(10, 14);
		break;
	}
	return path;
}

/* Paint behind the native editor so the focus halo can extend into the
 * form spacing without changing the text, cursor or mouse hit area. */
class FieldFrame final : public QWidget
{
public:
	FieldFrame(QLineEdit *edit, QLabel *label, SyncField::Icon icon)
		: QWidget(edit->parentWidget()), m_edit(edit), m_label(label), m_icon(symbol(icon))
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
		stackUnder(edit);
		edit->installEventFilter(this);
		label->installEventFilter(this);
		QEasingCurve ease(QEasingCurve::BezierSpline);
		ease.addCubicBezierSegment({.25, .1}, {.25, 1}, {1, 1});
		for (auto *motion : {&m_hover, &m_focus}) {
			motion->setDuration(155);
			motion->setEasingCurve(ease);
			motion->setStartValue(0.0);
			motion->setEndValue(1.0);
			connect(motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
		}
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override
	{
		const auto type = event->type();
		if (type == QEvent::Enter || type == QEvent::Leave)
			ControlMotion::animate(this, m_hover, type == QEvent::Enter);
		if (object == m_label) {
			if (type == QEvent::MouseButtonPress &&
			    static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton)
				m_edit->setFocus(Qt::MouseFocusReason);
			return false;
		}
		if (type == QEvent::Resize || type == QEvent::Move || type == QEvent::Show)
			setGeometry(m_edit->geometry().adjusted(-halo, -halo, halo, halo));
		if (type == QEvent::FocusIn || type == QEvent::FocusOut) {
			const bool focused = type == QEvent::FocusIn;
			ControlMotion::animate(this, m_focus, focused);
			m_label->setProperty("active", focused);
			m_label->style()->unpolish(m_label);
			m_label->style()->polish(m_label);
			m_label->update();
		}
		return false;
	}

	void hideEvent(QHideEvent *) override
	{
		for (auto *motion : {&m_hover, &m_focus}) {
			motion->stop();
			motion->setCurrentTime(0);
		}
	}

	void paintEvent(QPaintEvent *) override
	{
		using ControlMotion::blend;
		const bool dark = qApp->property("pastesDark").toBool();
		const qreal hover = m_hover.currentValue().toReal();
		const qreal focus = m_focus.currentValue().toReal();
		const QColor jade(dark ? "#76C5AA" : "#237B68");
		const QColor rim = blend(QColor(dark ? "#52615A" : "#C0CFC5"),
			QColor(dark ? "#619981" : "#72AA95"), hover);
		const QColor ink = blend(QColor(dark ? "#A0B4AA" : "#657B70"),
			QColor(dark ? "#A8EED3" : "#115F4B"), hover);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		QColor glow = jade;
		glow.setAlpha(qRound((dark ? 28 : 24)*focus));
		painter.setBrush(glow);
		painter.drawRoundedRect(rect(), radius+halo, radius+halo);
		const QRectF body = QRectF(rect()).adjusted(halo, halo, -halo, -halo);
		painter.setBrush(QColor(dark ? "#202321" : "#FFFFFF"));
		painter.drawRoundedRect(body, radius, radius);
		const qreal stroke = 1+.7*focus;
		const qreal half = stroke/2;
		painter.setBrush(Qt::NoBrush);
		painter.setPen(QPen(blend(rim, jade, focus), stroke));
		painter.drawRoundedRect(body.adjusted(half, half, -half, -half), radius-half, radius-half);
		painter.translate(body.left()+inset, body.center().y()-iconSize/2);
		painter.scale(iconSize/20.0, iconSize/20.0);
		painter.setPen(QPen(blend(ink, jade, focus), 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
		painter.drawPath(m_icon);
	}

private:
	QLineEdit *m_edit;
	QLabel *m_label;
	QPainterPath m_icon;
	QVariantAnimation m_hover, m_focus;
};

}

QLineEdit *SyncField::add(QFormLayout *form, const QString &label, Icon icon)
{
	auto *edit = new QLineEdit(form->parentWidget());
	edit->setFrame(false);
	edit->setMinimumHeight(fieldHeight);
	edit->setAttribute(Qt::WA_LayoutUsesWidgetRect);
	edit->setAttribute(Qt::WA_MacShowFocusRect, false);
	/* QLineEdit already supplies two pixels of horizontal padding. */
	edit->setTextMargins(inset+iconSize+gap-2, 0, inset-2, 0);
	auto *caption = new QLabel(label, form->parentWidget());
	caption->setObjectName("SyncFieldLabel");
	caption->setMinimumHeight(fieldHeight);
	caption->setBuddy(edit);
	form->addRow(caption, edit);
	new FieldFrame(edit, caption, icon);
	return edit;
}
