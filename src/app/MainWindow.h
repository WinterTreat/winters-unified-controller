#pragma once
#include <QByteArray>
#include <QPoint>
#include <QWidget>
#include <QVector>

class AppSettings;
class CaptureController;
class ConfigStore;
class I18n;
class LogWindow;
class SvgButton;
class Theme;
class DeviceCard;
class EditorPage;
class OptionsPage;
class ShortcutsPage;
class TestPage;
class Tray;
class QBoxLayout;
class QFrame;
class QGridLayout;
class QLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTimer;

class MainWindow : public QWidget {
    Q_OBJECT
public:
    MainWindow(ConfigStore *store, AppSettings *settings, Theme *theme, I18n *i18n, const QString &loadError,
               QWidget *parent = nullptr);
    ~MainWindow() override;

    void open();   // shows the window, also from the tray or from a second launch

protected:
    void paintEvent(QPaintEvent *) override;
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void closeEvent(QCloseEvent *ev) override;
    void showEvent(QShowEvent *ev) override;
    void changeEvent(QEvent *ev) override;

private:
    // The screens are built from tr() strings once, in their constructors. When the language changes they are
    // all built again (retranslateUi) instead of every label being kept and updated one by one: a new string
    // added to any screen is translated with no extra code.
    void buildPages();
    void retranslateUi();
    void scheduleRebuild();      // language changed: build the screens again (once, after all the changes)
    QWidget *buildMainPage(const QString &loadError);
    void rebuildCards();
    void relayoutCards(bool force = false);
    void refreshConnected();
    void applyTheme();
    void updateButtons();
    void updateMinimumSize();
    void toggleCapture();
    void startCapture();
    void quit();   // stops the capture, restores the controllers and leaves
    void applyTraySetting();          // creates or removes the tray icon
    bool runInBackground() const;     // closing the window only hides it
    void rememberCapture(bool on);    // what the next launch must do
    void resumeCapture();             // starts the capture if it was on when the app last closed
    void confirmDelete(int index);
    // Reordering by dragging a card onto another one.
    void startCardDrag(int index, const QPoint &grabbedAt);
    void moveCardDrag(const QPoint &globalPos);
    void finishCardDrag(const QPoint &globalPos);
    void clearCardDrag();
    int cardAt(const QPoint &globalPos) const;   // -1 = none
    // Header buttons (start/stop, input test, shortcuts, logs, settings). Every page that shows some of them
    // gets its own instances; updateButtons() keeps all of them in sync with the capture state.
    enum HeaderButton { BtnTest = 1, BtnCapture = 2, BtnShortcuts = 4, BtnLogs = 8, BtnSettings = 16 };
    void addHeaderButtons(QBoxLayout *into, int which);

    ConfigStore *m_store;
    AppSettings *m_settings;
    Theme *m_theme;
    I18n *m_i18n;
    QString m_loadError;
    bool m_retranslatePending = false;
    QWidget *m_root;
    QStackedWidget *m_stack;
    EditorPage *m_editor;
    OptionsPage *m_options;
    ShortcutsPage *m_shortcuts;
    TestPage *m_test;

    QScrollArea *m_scroll;
    QWidget *m_cardsHost;
    QGridLayout *m_grid;
    QLabel *m_empty;
    QLabel *m_paused = nullptr;   // "paused while ... is open"
    QLayout *m_head = nullptr;
    QLayout *m_foot = nullptr;
    SvgButton *m_addBtn;        // + abajo a la derecha
    QVector<SvgButton *> m_captureBtns;    // iniciar / detener el servicio
    QVector<SvgButton *> m_testBtns;       // probar mando
    QVector<SvgButton *> m_shortcutsBtns;
    QVector<SvgButton *> m_logsBtns;
    QVector<SvgButton *> m_settingsBtns;
    CaptureController *m_capture;
    Tray *m_tray = nullptr;
    bool m_sessionEnding = false;
    bool m_quitting = false;   // quit() closes the windows: they must not go to the tray then
    LogWindow *m_logs;
    QVector<DeviceCard *> m_cards;
    int m_cols = 0;
    int m_dragFrom = -1;
    QPoint m_dragOffset;
    QLabel *m_dragGhost = nullptr;    // picture of the card that follows the pointer
    QFrame *m_dropMark = nullptr;     // outline over the card whose place it would take
    int m_cardSize = 0;
    bool m_bar = false;     // the scroll bar is shown (and its gutter reserved)
    int m_rowsUsed = 0;
    QString m_appliedCss;
};
