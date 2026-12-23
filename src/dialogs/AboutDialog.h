#pragma once
#include <QDialog>

class Theme;

// "About Winter's Unified Controller": icon, version, a short description and the project page.
// The version comes from QApplication::applicationVersion(), i.e. from project(... VERSION x.y.z) in CMakeLists.txt.
class AboutDialog : public QDialog {
    Q_OBJECT
public:
    AboutDialog(Theme *theme, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    Theme *m_theme;
};
