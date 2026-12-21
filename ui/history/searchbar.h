#ifndef SEARCHBAR_H
#define SEARCHBAR_H

#include <QLineEdit>
#include <QVariantAnimation>

class LineEdit : public QLineEdit
{
	Q_OBJECT
public:
	LineEdit(QWidget *parent = nullptr, int parent_width = 0, int parent_height = 0);
	void clearSearch(void);

protected:
	void focusInEvent(QFocusEvent *event) override;
	void focusOutEvent(QFocusEvent *event) override;
	void inputMethodEvent(QInputMethodEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void changeEvent(QEvent *event) override;
	bool event(QEvent * event) override;

Q_SIGNALS:
	void focusIn(void);
	void focusOut(void);
	void hideWindow(void);
	void selectItem(void);
	void selectPlainTextItem(void);
	void moveFocusPrevNext(bool prev, bool wrap);

private:
	bool			m_composing = false;
};

class SearchBar : public QWidget
{
	Q_OBJECT
public:
	static constexpr int halo = 3;
	SearchBar(QWidget *parent = nullptr, int width = 0, int height = 0);

protected:
	void paintEvent(QPaintEvent *event) override;
	void enterEvent(QEnterEvent *event) override;
	void leaveEvent(QEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	LineEdit		*m_search_edit;
	QVariantAnimation m_hover;
	QVariantAnimation m_focus;

Q_SIGNALS:
	void moveFocusPrevNext(bool prev, bool wrap);
	void selectItem(void);
	void selectPlainTextItem(void);
	void hideWindow(void);
	void textChanged(const QString &);
};

#endif // SEARCHBAR_H
