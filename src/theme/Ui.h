#pragma once
#include <QString>
#include <QtGlobal>

// Sizes of the interface. The whole UI is drawn in pixels (style sheet, fixed sizes, margins) written for a smaller
// "layout" size and drawn kScale times bigger, so every length goes through Ui::px().
namespace Ui {

constexpr qreal kScale = 1.2;

// A length in layout pixels (the sizes written in the code) converted to screen pixels.
inline int px(int v) { return qRound(v * kScale); }

// Converts every "<n>px" of a style sheet (font sizes, paddings, radii, widths...).
QString scaleCss(const QString &css);

// Text that does not get its size from the style sheet (dialogs, tooltips) follows the application font: scales it.
// Call once, right after creating the QApplication.
void scaleAppFont();

}  // namespace Ui
