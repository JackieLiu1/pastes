#include "ui/history/searchbar.h"

#include <QAbstractButton>
#include <QApplication>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QStyle>

namespace {

constexpr int iconWidth = 38;
constexpr int strokeTime = 200;
constexpr int crossDelay = 36;

void animate(QWidget *widget, QVariantAnimation &motion, bool on)
{
	motion.setDirection(on ? QAbstractAnimation::Forward : QAbstractAnimation::Backward);
	const int target = on ? motion.duration() : 0;
	if (!widget->isVisible() || widget->style()->styleHint(QStyle::SH_Widget_Animation_Duration) <= 0) {
		motion.stop();
		motion.setCurrentTime(target);
	} else if (motion.state() == QAbstractAnimation::Stopped && motion.currentTime() != target) {
		motion.start();
	}
}

QColor blend(const QColor &from, const QColor &to, qreal amount)
{
	return QColor::fromRgbF(from.redF() + (to.redF()-from.redF())*amount,
		from.greenF() + (to.greenF()-from.greenF())*amount,
		from.blueF() + (to.blueF()-from.blueF())*amount);
}

class SearchIcon final : public QAbstractButton
{
public:
	explicit SearchIcon(LineEdit *editor) : QAbstractButton(editor), m_editor(editor)
	{
		setObjectName("SearchClear");
		setAccessibleName(QObject::tr("Clear search"));
		setFocusPolicy(Qt::NoFocus);
		setAttribute(Qt::WA_Hover);
		setGeometry(0, 0, iconWidth, editor->height());
		m_motion.setDuration(strokeTime + crossDelay);
		m_motion.setStartValue(0.0);
		m_motion.setEndValue(qreal(m_motion.duration()));
		connect(&m_motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(editor, &QLineEdit::textChanged, this, [this] { sync(); });
		connect(this, &QAbstractButton::clicked, editor, [editor] {
			editor->setFocus(Qt::MouseFocusReason);
			editor->clearSearch();
		});
		sync();
	}

protected:
	void hideEvent(QHideEvent *event) override
	{
		m_motion.stop();
		m_motion.setCurrentTime(isEnabledTo(m_editor) ? m_motion.duration() : 0);
		QAbstractButton::hideEvent(event);
	}

	void paintEvent(QPaintEvent *) override
	{
		const bool dark = qApp->property("pastesDark").toBool();
		const bool hover = isEnabled() && underMouse();
		QColor ink(dark ? "#94C3B0" : "#447766");
		if (m_editor->hasFocus() || m_editor->underMouse())
			ink = QColor(dark ? "#84D4B6" : "#237B68");
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.translate(width()/2.0, height()/2.0);
		if (isDown()) painter.scale(.82, .82);
		if (hover) {
			ink = QColor(dark ? "#9CE7C9" : "#12654F");
			painter.setPen(Qt::NoPen);
			painter.setBrush(dark ? QColor(128, 219, 187, 31) : QColor(54, 120, 99, 25));
			painter.drawEllipse(QPointF(), 10, 10);
		}

		/* The handle becomes the first stroke of the cross as the lens recedes. */
		const qreal ms = m_motion.currentValue().toReal();
		const qreal t = qMin(1.0, ms/strokeTime);
		const qreal lens = 1 - QEasingCurve(QEasingCurve::InOutCubic).valueForProgress(t);
		const QEasingCurve ease(QEasingCurve::OutCubic);
		const qreal handle = ease.valueForProgress(t);
		const qreal cross = ease.valueForProgress(qMax(0.0, (ms-crossDelay)/strokeTime));
		painter.setPen(QPen(ink, 1.55, Qt::SolidLine, Qt::RoundCap));
		painter.setOpacity(lens);
		painter.drawArc(QRectF(-6.25, -5.75, 9.3, 9.3), -45*16, qRound(360*16*lens));
		painter.setOpacity(1);
		painter.drawLine(QLineF(1.8, 2.3, -4.4, -4.4).pointAt(handle),
			QLineF(5.3, 5.8, 4.4, 4.4).pointAt(handle));
		if (cross > 0) {
			painter.setOpacity(cross);
			painter.rotate(44*(1-cross));
			const qreal r = 4.4*cross;
			painter.drawLine(QPointF(-r, r), QPointF(r, -r));
		}
	}

private:
	void sync(void)
	{
		/* An empty field accepts clicks through the lens, including during preedit. */
		const bool clear = !m_editor->text().isEmpty();
		if (clear == isEnabledTo(m_editor)) return;
		setAttribute(Qt::WA_TransparentForMouseEvents, !clear);
		setEnabled(clear);
		setCursor(clear ? Qt::PointingHandCursor : Qt::IBeamCursor);
		animate(this, m_motion, clear);
	}

	LineEdit *m_editor;
	QVariantAnimation m_motion;
};

}

LineEdit::LineEdit(QWidget *parent, int parent_width, int parent_height) : QLineEdit(parent)
{
	this->setFocusPolicy(Qt::ClickFocus);
	this->setContextMenuPolicy(Qt::NoContextMenu);
	this->setFixedHeight(parent_height);
	this->setFixedWidth(parent_width);
	this->setFrame(false);

	/* QLineEdit adds a two-pixel inset alongside the text margins. */
	setTextMargins(iconWidth-2, 0, 13, 0);
	new SearchIcon(this);
}

void LineEdit::clearSearch(void)
{
	if (m_composing) qApp->inputMethod()->reset();
	clear();
	m_composing = false;
}

void LineEdit::changeEvent(QEvent *event)
{
	QLineEdit::changeEvent(event);
	if (event->type() == QEvent::PaletteChange) {
		QPalette colors = this->palette();
		const QColor placeholder(qApp->property("pastesDark").toBool() ? "#A1A9A5" : "#58615D");
		if (colors.color(QPalette::PlaceholderText) != placeholder) {
			colors.setColor(QPalette::PlaceholderText, placeholder);
			this->setPalette(colors);
		}
	}
}

void LineEdit::focusInEvent(QFocusEvent *event)
{
	emit this->focusIn();
	QLineEdit::focusInEvent(event);
}

void LineEdit::focusOutEvent(QFocusEvent *event)
{
	emit this->focusOut();
	QLineEdit::focusOutEvent(event);
	m_composing = false;
}

void LineEdit::inputMethodEvent(QInputMethodEvent *event)
{
	m_composing = !event->preeditString().isEmpty();
	QLineEdit::inputMethodEvent(event);
}

bool LineEdit::event(QEvent *event)
{
	/* Candidate selection belongs to the input method, including keys which
	 * otherwise paste a card, navigate the list or dismiss the panel. */
	if (m_composing && event->type() == QEvent::ShortcutOverride) {
		event->accept();
		return true;
	}
	if (m_composing && event->type() == QEvent::KeyPress) {
		QLineEdit::event(event);
		event->accept(); // Do not propagate an unhandled key to MainFrame.
		return true;
	}
	if (event->type() == QEvent::KeyPress) {
		QKeyEvent *ke = static_cast<QKeyEvent *>(event);
		switch (ke->key()) {
		case Qt::Key_Return:
		case Qt::Key_Enter:
			if (ke->modifiers() & Qt::ShiftModifier)
				emit this->selectPlainTextItem();
			else
				emit this->selectItem();
			return true;
		case Qt::Key_Escape:
			emit this->hideWindow();
			return true;
		case Qt::Key_Tab:
			emit this->moveFocusPrevNext(ke->modifiers().testFlag(Qt::ShiftModifier), true);
			return true;
		case Qt::Key_Backtab:
			emit this->moveFocusPrevNext(true, true);
			return true;
		case Qt::Key_Right:
		case Qt::Key_Down:
			emit this->moveFocusPrevNext(false, false);
			return true;
		}
	}

	return QLineEdit::event(event);
}

void LineEdit::hideEvent(QHideEvent *event)
{
	m_composing = false;
	QLineEdit::hideEvent(event);
}

SearchBar::SearchBar(QWidget *parent, int width, int height) : QWidget(parent)
{
	this->setAttribute(Qt::WA_TranslucentBackground);
	this->setAttribute(Qt::WA_StyledBackground);
	this->setObjectName("SearchBar");
	this->setFixedSize(width + 2*halo, height + 2*halo);

	this->m_search_edit = new LineEdit(this, width, height);
	m_search_edit->move(halo, halo);
	m_search_edit->setPlaceholderText(QObject::tr("Type to search"));

	for (auto *motion : {&m_hover, &m_focus}) {
		motion->setDuration(170);
		motion->setEasingCurve(QEasingCurve::OutCubic);
		motion->setStartValue(0.0);
		motion->setEndValue(1.0);
		connect(motion, &QVariantAnimation::valueChanged, this, [this] { update(); });
	}
	connect(m_search_edit, &LineEdit::focusIn, this, [this] { animate(this, m_focus, true); });
	connect(m_search_edit, &LineEdit::focusOut, this, [this] { animate(this, m_focus, false); });
	QObject::connect(m_search_edit, &LineEdit::hideWindow, this, &SearchBar::hideWindow);
	QObject::connect(m_search_edit, &LineEdit::textChanged, this, &SearchBar::textChanged);
	QObject::connect(m_search_edit, &LineEdit::selectItem, this, &SearchBar::selectItem);
	QObject::connect(m_search_edit, &LineEdit::selectPlainTextItem, this,
			 &SearchBar::selectPlainTextItem);
	QObject::connect(m_search_edit, &LineEdit::moveFocusPrevNext,
			 this, &SearchBar::moveFocusPrevNext);
}

void SearchBar::enterEvent(QEnterEvent *event)
{
	animate(this, m_hover, true);
	QWidget::enterEvent(event);
}

void SearchBar::leaveEvent(QEvent *event)
{
	animate(this, m_hover, false);
	QWidget::leaveEvent(event);
}

void SearchBar::hideEvent(QHideEvent *event)
{
	for (auto *motion : {&m_hover, &m_focus}) {
		motion->stop();
		motion->setCurrentTime(0);
	}
	QWidget::hideEvent(event);
}

void SearchBar::paintEvent(QPaintEvent *)
{
	const bool dark = qApp->property("pastesDark").toBool();
	const qreal hover = m_hover.currentValue().toReal();
	const qreal focus = m_focus.currentValue().toReal();
	QColor fill = blend(QColor(dark ? "#202623" : "#F7FBF7"), QColor(dark ? "#242E2A" : "#FCFEFA"), hover);
	QColor rim = blend(QColor(dark ? "#475851" : "#AEC6B9"), QColor(dark ? "#608475" : "#7EAA9A"), hover);
	fill = blend(fill, QColor(dark ? "#252E2A" : "#FEFFFC"), focus);
	rim = blend(rim, QColor(dark ? "#76C5AA" : "#359782"), focus);

	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(Qt::NoPen);
	const QRectF body = m_search_edit->geometry();
	constexpr qreal radius = 11;
	QColor glow = dark ? QColor(121, 217, 180, 26) : QColor(46, 158, 120, 25);
	glow.setAlpha(qRound(glow.alpha()*focus));
	painter.setBrush(glow);
	painter.drawRoundedRect(rect(), radius+halo, radius+halo);
	painter.setBrush(QColor(255, 255, 255, dark ? 19 : 237));
	painter.drawRoundedRect(body.translated(0, 1), radius, radius);

	QLinearGradient depth(body.topLeft(), body.topLeft() + QPointF(0, 6));
	depth.setColorAt(0, blend(fill, QColor(dark ? "#000000" : "#203F33"), dark ? .3 : .082));
	depth.setColorAt(1, fill);
	painter.setBrush(depth);
	painter.drawRoundedRect(body, radius, radius);
	const qreal stroke = 1 + .7*focus;
	const qreal inset = stroke/2;
	painter.setBrush(Qt::NoBrush);
	painter.setPen(QPen(rim, stroke));
	painter.drawRoundedRect(body.adjusted(inset, inset, -inset, -inset), radius-inset, radius-inset);
}
