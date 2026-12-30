#pragma once
#include <QList>
#include <QStringList>
#include <QWidget>

class AppSettings;
class ConfigStore;
class I18n;
class SvgButton;
class Theme;
class GamepadPicker;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QTimer;

class OptionsPage : public QWidget {
    Q_OBJECT
public:
    OptionsPage(ConfigStore *store, AppSettings *settings, Theme *theme, I18n *i18n, QWidget *parent = nullptr);

    // Right side of the header: MainWindow puts the restart / start-stop / logs buttons here.
    QHBoxLayout *headerButtons() const { return m_headerButtons; }

signals:
    void backRequested();
    void trayIconChanged();

protected:
    void showEvent(QShowEvent *ev) override;
    void hideEvent(QHideEvent *ev) override;

private:
    void refresh();
    void refreshGamepad();
    void applyName();
    void applyPauseApps(const QString &text);
    void confirmPauseApps();
    void chooseSvg();
    void languageChosen();
    void themeChosen();

    ConfigStore *m_store;
    Theme *m_theme;
    I18n *m_i18n;
    SvgButton *m_back;
    QHBoxLayout *m_headerButtons;
    QLineEdit *m_name;
    QLabel *m_nameStatus;
    QTimer *m_nameStatusTimer;
    QLineEdit *m_pauseApps;
    QLabel *m_appsStatus;
    QTimer *m_appsStatusTimer;
    QStringList m_confirmedApps;   // the list as last confirmed to the user
    QPushButton *m_swatch;
    SvgButton *m_reset;
    QSlider *m_slider;
    QLabel *m_pct;
    QPushButton *m_gpSwatch;
    SvgButton *m_gpReset;
    GamepadPicker *m_gpPreview;
    QComboBox *m_language;
    QComboBox *m_mode;   // light / dark
    QList<QLabel *> m_rowLabels;   // left column of the rows: they all get the width of the longest
};
