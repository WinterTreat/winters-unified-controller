#pragma once
#include <QColor>
#include <QPaintEvent>
#include <QPainter>
#include <QScrollBar>
#include <QVariant>

// QScrollBar that first paints the window's backdrop under itself.
//
// Our windows are translucent (the background is painted by hand with its opacity) and on some setups Qt does
// not paint anything under a scroll bar, so the pixels around the rounded corners of the track (the part of
// the bar outside its border-radius) stay black instead of showing the window background. Filling the bar's
// rectangle with the backdrop before the styled painting makes those corners look like the rest of the window.
//
// The color comes from the "scrollBackdrop" property of the top-level window (set in applyTheme()).
class ScrollBar : public QScrollBar
{
public:
    explicit ScrollBar(Qt::Orientation o = Qt::Vertical, QWidget *parent = nullptr) : QScrollBar(o, parent) {}

    static constexpr const char *kBackdropProperty = "scrollBackdrop";

protected:
    void paintEvent(QPaintEvent *ev) override
    {
        const QVariant v = window()->property(kBackdropProperty);
        if (v.canConvert<QColor>()) {
            QPainter p(this);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.fillRect(ev->rect(), v.value<QColor>());
        }
        QScrollBar::paintEvent(ev);
    }
};
