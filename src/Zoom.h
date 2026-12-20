#pragma once
#include <QFont>
#include <QObject>
#include <QString>
#include <QtGlobal>

class AppSettings;

// Interface zoom (Ctrl + / Ctrl - / Ctrl + mouse wheel). The whole UI is drawn in pixels (stylesheet, fixed sizes,
// margins), so instead of one global transform every size goes through Zoom::px(), and the screens are built again
// when the zoom changes (MainWindow does it, the same way it does for a language change).
//
// One instance per app, created in main() before any window. The level is saved in settings.json ("zoom/level").
class Zoom : public QObject {
    Q_OBJECT
public:
    // The percentages are the ones shown to the person. "100 %" is drawn at kBase times the original size of the
    // layout (the sizes in the code are written for that original size), so the real scale is percent / 100 * kBase.
    static constexpr int kMin = 80;        // %
    static constexpr int kMax = 120;       // %
    static constexpr int kStep = 5;        // %
    static constexpr int kDefault = 100;   // %
    static constexpr qreal kBase = 1.2;    // real scale at 100 %

    explicit Zoom(AppSettings *settings, QObject *parent = nullptr);
    ~Zoom() override;

    static Zoom *instance() { return s_instance; }
    static int percent() { return s_percent; }
    static qreal factor() { return s_percent / 100.0 * kBase; }   // real scale of every size

    // A length in layout pixels (the sizes written in the code) converted to the current zoom. Never collapses to 0 for a non-zero input
    // (a 1 px border stays visible at 40 %).
    static int px(int v)
    {
        if (v == 0) return 0;
        const int s = qRound(v * factor());
        return s != 0 ? s : (v > 0 ? 1 : -1);
    }

    // Scales every "<n>px" of a style sheet (font sizes, paddings, radii, widths...).
    static QString scaleCss(const QString &css);

    // Moves the zoom by `steps` steps of kStep % (negative = out). Does nothing past the limits.
    void stepBy(int steps);
    void setPercent(int percent);
    void reset() { setPercent(kDefault); }

signals:
    void changed();   // the level changed: sizes and fonts are already updated

private:
    void applyFont();

    AppSettings *m_settings;
    QFont m_baseFont;   // application font before any zoom

    static int s_percent;
    static Zoom *s_instance;
};
