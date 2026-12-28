#pragma once
#include <QWidget>

class Theme;
class QLabel;
class QPlainTextEdit;
class QPushButton;

// Ventana aparte con los logs de winters-unified-controller.py. Conserva el texto aunque se cierre.
class LogWindow : public QWidget {
    Q_OBJECT
public:
    explicit LogWindow(Theme *theme);
    void appendLine(const QString &line);

protected:
    void paintEvent(QPaintEvent *) override;
    void changeEvent(QEvent *ev) override;
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void retranslate();
    void applyMetrics();
    void applyTheme();

    Theme *m_theme;
    QPlainTextEdit *m_view;
    QLabel *m_title;
    QPushButton *m_clear;
    QString m_appliedCss;
};
