#pragma once
#include <QWidget>

class ConfigStore;
class SvgButton;
class Theme;
class GamepadIcon;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

class OptionsPage : public QWidget {
    Q_OBJECT
public:
    OptionsPage(ConfigStore *store, Theme *theme, QWidget *parent = nullptr);

    // Right side of the header: MainWindow puts the restart / start-stop / logs buttons here.
    QHBoxLayout *headerButtons() const { return m_headerButtons; }

signals:
    void backRequested();

private:
    void refresh();
    void refreshGamepad();
    void applyName();
    void applyNameLive(const QString &text);
    void chooseSvg();

    ConfigStore *m_store;
    Theme *m_theme;
    SvgButton *m_back;
    QHBoxLayout *m_headerButtons;
    QLineEdit *m_name;
    QPushButton *m_swatch;
    SvgButton *m_reset;
    QSlider *m_slider;
    QLabel *m_pct;
    QPushButton *m_gpSwatch;
    SvgButton *m_gpReset;
    GamepadIcon *m_gpPreview;
    SvgButton *m_svgRemove;
};
