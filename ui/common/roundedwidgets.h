#ifndef ROUNDEDWIDGETS_H
#define ROUNDEDWIDGETS_H

#include <QColor>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QWidget>

class QPainter;
class QFocusEvent;
class QMouseEvent;

enum class RoundedRole { Panel, Card, Search, HistoryBadge, Number, MenuButton, Content, Footer,
	Preview, PreviewContent };

/* Shared GUI-thread cache. The key includes size, DPI and all paint inputs. */
namespace RoundedSurface {
QPixmap tile(QWidget *widget, RoundedRole role);
void paint(QWidget *widget, RoundedRole role, QPainter &painter);
}

class RoundedWidget : public QWidget
{
public:
	RoundedWidget(RoundedRole role, QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	RoundedRole m_role;
};

class RoundedLabel : public QLabel
{
public:
	RoundedLabel(RoundedRole role, QWidget *parent = nullptr);
	RoundedLabel(const QString &text, RoundedRole role, QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;

private:
	RoundedRole m_role;
};

class RoundedButton : public QPushButton
{
public:
	explicit RoundedButton(QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;
};

class DialogCloseButton : public QPushButton
{
public:
	explicit DialogCloseButton(QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;
	void focusInEvent(QFocusEvent *event) override;
	void focusOutEvent(QFocusEvent *event) override;
	void mousePressEvent(QMouseEvent *event) override;

private:
	bool m_keyboardFocus = false;
};

#endif
