#pragma once
#include <QObject>
#include <QRegion>

class Theme;
class QWidget;

// Asks the compositor to blur what is behind the cards, panels, buttons and fields of a translucent window, and only
// there: the rest of the background stays clear. An application cannot read the screen behind itself, so this needs
// compositor support, reached through KWindowSystem (KWin's "Blur" effect). Without it available() is false.
class BlurBehind : public QObject {
    Q_OBJECT
public:
    static bool available();
    BlurBehind(QWidget *window, const Theme *theme);   // lives as long as `window`

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void schedule();
    void update();
    QRegion elements() const;   // where the elements are now, in window coordinates

    QWidget *m_window;
    const Theme *m_theme;
    QRegion m_region;
    bool m_pending = false;
};
