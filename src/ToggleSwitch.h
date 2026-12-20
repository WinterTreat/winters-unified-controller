#pragma once
#include <QAbstractButton>
#include <QEnterEvent>
#include <QPropertyAnimation>

#include "Zoom.h"

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT
    Q_PROPERTY(qreal offset READ offset WRITE setOffset)
public:
    explicit ToggleSwitch(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {Zoom::px(42), Zoom::px(24)}; }
    qreal offset() const { return m_offset; }
    void setOffset(qreal v) { m_offset = v; update(); }

protected:
    void paintEvent(QPaintEvent *) override;
    void changeEvent(QEvent *e) override { QAbstractButton::changeEvent(e); if (e->type() == QEvent::StyleChange) update(); }

private:
    void animateTo(bool on);

    qreal m_offset = 0.0;
    QPropertyAnimation m_anim;
};

// Clickable square used to enable / disable a shortcut: accent color when on, grey when off.
class ToggleBox : public QAbstractButton {
    Q_OBJECT
public:
    static int boxSize() { return Zoom::px(38); }
    static int boxInset() { return Zoom::px(8); }   // how much smaller the green square is than the box, per side
    explicit ToggleBox(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {boxSize(), boxSize()}; }

protected:
    void paintEvent(QPaintEvent *) override;
    void changeEvent(QEvent *e) override { QAbstractButton::changeEvent(e); if (e->type() == QEvent::StyleChange) update(); }
    void enterEvent(QEnterEvent *e) override { QAbstractButton::enterEvent(e); update(); }
    void leaveEvent(QEvent *e) override { QAbstractButton::leaveEvent(e); update(); }
};
