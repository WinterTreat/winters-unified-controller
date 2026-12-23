#pragma once
#include "core/ConfigStore.h"

#include <QFrame>
#include <QWidget>

class CaptureField;
class ControllerMonitor;
class SvgButton;
class Theme;
class ToggleBox;
class QHBoxLayout;
class QLabel;
class QScrollArea;
class QVBoxLayout;

// One shortcut: "when this combo is held on the virtual controller, press these keyboard keys".
class ShortcutRowWidget : public QFrame {
    Q_OBJECT
public:
    // `draft` = a new shortcut that is not in controllers.json yet (added once both fields have a value).
    ShortcutRowWidget(const ShortcutInfo &s, bool draft, Theme *theme, ControllerMonitor *monitor,
                      QWidget *parent = nullptr);

    ShortcutInfo info() const;            // normalized (upper case, " + " separators)
    QString error() const;                // empty when valid
    void showError(const QString &msg);   // empty = clear
    void normalize();                     // rewrites the fields in their normalized form
    void focusCombo();
    bool isBlank() const;                 // nothing captured in either field
    void setLocked(bool locked);          // disables the row's controls, except a field that is listening

signals:
    void listeningChanged(bool listening);
    void edited();            // an existing shortcut changed (the page saves it if it is valid)
    void removeRequested();
    void addRequested();      // draft: both fields are filled
    void cancelRequested();   // draft: discarded

private:
    ShortcutInfo m_base;      // keeps what the screen does not manage (e.g. "hold", which the script still honors)
    bool m_isDraft;
    ToggleBox *m_on;
    bool m_locked = false;
    CaptureField *m_combo;     // filled by pressing controller buttons
    CaptureField *m_keys;      // filled by pressing keyboard keys
    QLabel *m_error;
};

// Screen to manage the keyboard shortcuts of the virtual controller ("shortcuts" in controllers.json).
class ShortcutsPage : public QWidget {
    Q_OBJECT
public:
    ShortcutsPage(ConfigStore *store, Theme *theme, QWidget *parent = nullptr);

    // Right side of the header: MainWindow puts restart / start-stop / logs / settings here.
    QHBoxLayout *headerButtons() const { return m_headerButtons; }

signals:
    void backRequested();

protected:
    void hideEvent(QHideEvent *e) override;   // leaving the screen drops an untouched draft

private:
    void discardDraft();
    void rebuild();
    void startDraft();
    void applyTheme();
    void setLocked(bool locked);
    void saveRow(int index, ShortcutRowWidget *row);

    ConfigStore *m_store;
    Theme *m_theme;
    SvgButton *m_back;
    SvgButton *m_addBtn;
    QHBoxLayout *m_headerButtons;
    ControllerMonitor *m_monitor;
    QVBoxLayout *m_rows;
    QScrollArea *m_scroll;
    QLabel *m_empty;
    ShortcutRowWidget *m_draft = nullptr;
};
