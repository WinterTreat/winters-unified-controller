#pragma once
#include <QWidget>

class Theme;
class QPlainTextEdit;

// Ventana aparte con los logs de winters-unified-controller.py. Conserva el texto aunque se cierre.
class LogWindow : public QWidget {
    Q_OBJECT
public:
    explicit LogWindow(Theme *theme);
    void appendLine(const QString &line);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    void applyTheme();

    Theme *m_theme;
    QPlainTextEdit *m_view;
    QString m_appliedCss;
};
