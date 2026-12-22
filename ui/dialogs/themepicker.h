#ifndef PASTES_THEMEPICKER_H
#define PASTES_THEMEPICKER_H

#include <QButtonGroup>
#include <QVariantAnimation>
#include <QWidget>

class ThemePicker final : public QWidget
{
	Q_OBJECT
public:
	ThemePicker(bool dark, QWidget *parent);
	void setDark(bool dark);

signals:
	void darkChanged(bool dark);

protected:
	void paintEvent(QPaintEvent *event) override;
	void hideEvent(QHideEvent *event) override;

private:
	QButtonGroup m_choices;
	QVariantAnimation m_slide;
};

#endif
