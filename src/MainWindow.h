#pragma once
#include <QByteArray>
#include <QElapsedTimer>
#include <QPoint>
#include <QWidget>
#include <QVector>

class ServiceController;
class ConfigStore;
class I18n;
class LogWindow;
class SvgButton;
class Theme;
class DeviceCard;
class EditorPage;
class OptionsPage;
class ShortcutsPage;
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
    MainWindow(ConfigStore *store, Theme *theme, I18n *i18n, const QString &loadError, QWidget *parent = nullptr);
    ~MainWindow() override;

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
    void scheduleRebuild();      // language or zoom changed: build the screens again (once, after all the changes)
    void setupZoom();
    void zoomBy(int steps);
    QWidget *buildMainPage(const QString &loadError);
    void rebuildCards();
    void relayoutCards(bool force = false);
    void refreshConnected();
    void applyTheme();
    void updateButtons();
    void updateMinimumSize();
    void toggleCapture();
    void startCapture();
    void restartCapture();
    bool checkServiceFiles();
    void confirmDelete(int index);
    // Reordering by dragging a card onto another one.
    void startCardDrag(int index, const QPoint &grabbedAt);
    void moveCardDrag(const QPoint &globalPos);
    void finishCardDrag(const QPoint &globalPos);
    void clearCardDrag();
    int cardAt(const QPoint &globalPos) const;   // -1 = none
    // Header buttons (restart, start/stop, shortcuts, logs, settings). Every page that shows some of them
    // gets its own instances; updateButtons() keeps all of them in sync with the service state.
    enum HeaderButton { BtnRestart = 1, BtnCapture = 2, BtnShortcuts = 4, BtnLogs = 8, BtnSettings = 16 };
    void addHeaderButtons(QBoxLayout *into, int which);

    ConfigStore *m_store;
    Theme *m_theme;
    I18n *m_i18n;
    QString m_loadError;
    bool m_retranslatePending = false;
    int m_wheelAcc = 0;   // Ctrl + wheel units not yet worth a zoom step
    QWidget *m_root;
    QStackedWidget *m_stack;
    EditorPage *m_editor;
    OptionsPage *m_options;
    ShortcutsPage *m_shortcuts;

    QScrollArea *m_scroll;
    QWidget *m_cardsHost;
    QGridLayout *m_grid;
    QLabel *m_empty;
    QLayout *m_head = nullptr;
    QLayout *m_foot = nullptr;
    SvgButton *m_addBtn;        // + abajo a la derecha
    QVector<SvgButton *> m_captureBtns;    // iniciar / detener el servicio
    QVector<SvgButton *> m_restartBtns;    // reiniciar (solo con el servicio activo)
    QVector<SvgButton *> m_shortcutsBtns;
    QVector<SvgButton *> m_logsBtns;
    QVector<SvgButton *> m_settingsBtns;
    ServiceController *m_service;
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
    // What the running service has loaded: controllers.json as it was when the current run began. While the file
    // differs from it, the restart button is orange.
    QByteArray m_appliedConfig;
    QByteArray m_requestedConfig;   // snapshot taken when a start / restart is requested
    QElapsedTimer m_requestedAge;   // a request that never produced a new run (cancelled login) is forgotten
    bool needsRestart() const;
};
