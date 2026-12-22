#include "ui/cards/cardmenu.h"
#include "ui/common/controlmotion.h"
#include "ui/common/favoriteicon.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QWidgetAction>

namespace {

void drawIcon(QPainter &painter, CardMenu::Icon icon, const QColor &ink)
{
	if (icon == CardMenu::Favorite || icon == CardMenu::Unfavorite) {
		drawFavoriteStar(painter, ink, icon == CardMenu::Unfavorite);
		return;
	}
	painter.setPen(QPen(ink, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	painter.setBrush(Qt::NoBrush);
	QPainterPath path;
	switch (icon) {
	case CardMenu::Copy:
		path.addRoundedRect(QRectF(5.5, 5.5, 8.5, 9), 1.6, 1.6);
		path.moveTo(3, 10.5);
		path.quadTo(1.8, 10.5, 1.8, 9);
		path.lineTo(1.8, 3);
		path.quadTo(1.8, 1.5, 3.4, 1.5);
		path.lineTo(9, 1.5);
		path.quadTo(10.5, 1.5, 10.5, 3);
		break;
	case CardMenu::PlainText:
		path.moveTo(2.5, 5); path.lineTo(2.5, 3);
		path.lineTo(13.5, 3); path.lineTo(13.5, 5);
		path.moveTo(8, 3); path.lineTo(8, 13.5);
		path.moveTo(5.5, 13.5); path.lineTo(10.5, 13.5);
		break;
	case CardMenu::Preview:
		path.moveTo(1, 8); path.cubicTo(4.5, 1.6, 11.5, 1.6, 15, 8);
		path.cubicTo(11.5, 14.4, 4.5, 14.4, 1, 8);
		path.addEllipse(QPointF(8, 8), 2.2, 2.2);
		break;
	case CardMenu::Rename:
		path.moveTo(2, 14); path.lineTo(2.8, 10.5); path.lineTo(11.6, 1.7);
		path.lineTo(14.3, 4.4); path.lineTo(5.5, 13.2); path.closeSubpath();
		path.moveTo(9.5, 3.8); path.lineTo(12.2, 6.5);
		break;
	case CardMenu::Left:
	case CardMenu::Right:
		if (icon == CardMenu::Right) {
			painter.translate(16, 0);
			painter.scale(-1, 1);
		}
		path.moveTo(13.5, 8); path.lineTo(2.5, 8);
		path.moveTo(7, 3.5); path.lineTo(2.5, 8); path.lineTo(7, 12.5);
		break;
	case CardMenu::Delete:
		path.moveTo(2, 4); path.lineTo(14, 4);
		path.moveTo(5.5, 4); path.lineTo(5.5, 1.7);
		path.lineTo(10.5, 1.7); path.lineTo(10.5, 4);
		path.moveTo(3.5, 4); path.lineTo(4.2, 13);
		path.quadTo(4.3, 14.5, 5.7, 14.5); path.lineTo(10.3, 14.5);
		path.quadTo(11.7, 14.5, 11.8, 13); path.lineTo(12.5, 4);
		path.moveTo(6.5, 7); path.lineTo(6.7, 11.5);
		path.moveTo(9.5, 7); path.lineTo(9.3, 11.5);
		break;
	default:
		return;
	}
	painter.drawPath(path);
}

/* Leave hit testing, keyboard selection and dismissal to QMenu. The row
 * only supplies its dimensions and paints the active action. */
class MenuRow final : public QWidget
{
public:
	MenuRow(CardMenu *menu, QAction *action, CardMenu::Icon icon)
		: m_menu(menu), m_action(action), m_icon(icon),
		  m_hint(action->shortcut().toString(QKeySequence::NativeText))
	{
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAccessibleName(action->text());
		setAccessibleDescription(m_hint);
		m_hover.setDuration(105);
		m_hover.setEasingCurve(QEasingCurve::OutCubic);
		m_hover.setStartValue(0.0);
		m_hover.setEndValue(1.0);
		connect(&m_hover, &QVariantAnimation::valueChanged, this, [this] { update(); });
	}

	QSize sizeHint(void) const override
	{
		const auto metrics = fontMetrics();
		const int hint = m_hint.isEmpty() ? 0 : 18 + metrics.horizontalAdvance(m_hint);
		return {qMax(210, 38 + metrics.horizontalAdvance(m_action->text()) + hint + 11),
			qMax(36, metrics.height() + 12)};
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		const bool active = m_action->isEnabled() && m_menu->activeAction() == m_action;
		ControlMotion::animate(this, m_hover, active);
		const qreal amount = m_hover.currentValue().toReal();
		const bool dark = qApp->property("pastesDark").toBool();
		const bool danger = m_icon == CardMenu::Delete;
		const QColor accent = danger ? QColor(dark ? "#FFC0AC" : "#983324")
					     : QColor(dark ? "#A9F0D4" : "#09634E");
		const QColor muted(dark ? "#AABAB2" : "#59695F");
		const QColor ink = danger ? QColor(dark ? "#FFA297" : "#A84037")
					  : QColor(dark ? "#E6EEE9" : "#293A35");
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (amount > 0) {
			/* A solid face throughout the fade. Only the two fine outlines
			 * change the edge pixels, with no raised center or drop shadow. */
			const QColor fill = danger ? QColor(dark ? "#4F312B" : "#FDEAE2")
						   : QColor(dark ? "#22453C" : "#DCF4E9");
			QColor rim = danger ? QColor(dark ? "#B16D5B" : "#E8A28C")
					    : QColor(dark ? "#4E967E" : "#75B89F");
			rim.setAlphaF(.68);
			const QRectF face(rect());
			painter.setOpacity(amount);
			painter.setBrush(fill);
			painter.setPen(QPen(rim, 1));
			painter.drawRoundedRect(face.adjusted(.5, .5, -.5, -.5), 7.5, 7.5);
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(QColor(255, 255, 255, dark ? 25 : 237), 1));
			painter.drawRoundedRect(face.adjusted(1.5, 1.5, -1.5, -1.5), 6.5, 6.5);
		}
		painter.setOpacity(m_action->isEnabled() ? 1 : .45);
		painter.save();
		painter.translate(11, (height()-16)/2);
		const QColor icon = danger ? ink : m_icon == CardMenu::Unfavorite ?
			QColor(dark ? "#76C5AA" : "#237B68") : muted;
		drawIcon(painter, m_icon, ControlMotion::blend(icon, accent, amount));
		painter.restore();
		const QRect label = rect().adjusted(38, 0, -11, 0);
		painter.setPen(ControlMotion::blend(ink, accent, amount));
		painter.drawText(label, Qt::AlignVCenter | Qt::AlignLeft, m_action->text());
		if (!m_hint.isEmpty()) {
			QFont hint = font();
			hint.setPixelSize(12);
			painter.setFont(hint);
			painter.setPen(ControlMotion::blend(muted, accent, amount));
			painter.drawText(label, Qt::AlignVCenter | Qt::AlignRight, m_hint);
		}
	}

private:
	CardMenu *m_menu;
	QAction *m_action;
	CardMenu::Icon m_icon;
	QString m_hint;
	QVariantAnimation m_hover;
};

}

CardMenu::CardMenu(QWidget *parent) : QMenu(parent)
{
	setAttribute(Qt::WA_TranslucentBackground);
	setWindowFlag(Qt::FramelessWindowHint);
	const bool dark = qApp->property("pastesDark").toBool();
	setStyleSheet(QStringLiteral(
		"QMenu { background: %1; border: 1px solid %2; border-radius: 14px; padding: 6px; }"
		"QMenu, QMenu > QWidget { font-size: 13px; }"
		"QMenu::item:selected { background: transparent; }"
		"QMenu::separator { height: 1px; margin: 5px 9px; background: %3; }")
		.arg(dark ? "#292C2B" : "#FFFEFA", dark ? "#4D5450" : "#CDD6D0",
			dark ? "#424B46" : "#DFE6E0"));
	connect(this, &QMenu::triggered, this, [this](QAction *action) {
		m_chosen = action;
		close();
	});
}

QAction *CardMenu::addItem(Icon icon, const QString &text, const QKeySequence &shortcut)
{
	auto *action = new QWidgetAction(this);
	action->setText(text);
	action->setShortcutContext(Qt::WidgetShortcut);
	action->setAutoRepeat(false);
	action->setShortcut(shortcut);
	action->setDefaultWidget(new MenuRow(this, action, icon));
	addAction(action);
	return action;
}

QAction *CardMenu::choose(const QPoint &position)
{
	QPoint anchor = position;
	if (auto *screen = QGuiApplication::screenAt(position)) {
		const QRect area = screen->availableGeometry().adjusted(8, 8, -8, -8);
		const QSize size = sizeHint();
		anchor.setX(qMax(area.left(), qMin(position.x(), area.right()+1-size.width())));
		anchor.setY(qMax(area.top(), qMin(position.y(), area.bottom()+1-size.height())));
	}
	m_chosen = nullptr;
	exec(anchor);
	return m_chosen;
}

void CardMenu::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Space && event->modifiers() != Qt::NoModifier) {
		event->ignore();
		return;
	}
	for (QAction *action : actions()) {
		if (action->isEnabled() && !action->shortcut().isEmpty() &&
		    action->shortcut() == QKeySequence(event->keyCombination())) {
			if (!event->isAutoRepeat()) action->trigger();
			return;
		}
	}
	QMenu::keyPressEvent(event);
}
