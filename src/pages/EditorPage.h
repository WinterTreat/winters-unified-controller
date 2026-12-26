#pragma once
#include "core/ConfigStore.h"
#include "input/AutoMap.h"

#include <QWidget>
#include <functional>

class QAbstractButton;
class CaptureField;
class QResizeEvent;
class ControllerMonitor;
class QComboBox;
class SvgButton;
class Theme;
class QLabel;
class QVBoxLayout;
class QScrollArea;
class QTimer;
struct CodeLabel;

// Una fila fija del mapeo: control del mando virtual (etiqueta) <- control físico (se captura pulsándolo).
class MapRowWidget : public QWidget {
    Q_OBJECT
public:
    MapRowWidget(const CodeLabel &target, ControllerMonitor *monitor, std::function<QString()> deviceName,
                 Theme *theme, QWidget *parent = nullptr);

    QString dst() const { return m_dst; }
    // Width the name needs to be shown whole on one line (at the current font). EditorPage gives every row the widest
    // one, so the names line up and none is cut by the capture box next to it.
    int nameWidth() const;
    void setNameWidth(int w);
    int textHeight() const;        // height the name needs (more than a row when it wraps)
    void setRowHeight(int h);
    QString label() const { return m_label; }
    QString src() const;
    bool invert() const { return m_keptInvert; }   // not editable here: only carried over from the file
    void setBinding(const QString &src, bool invert);
    void clearBinding() { setBinding({}, false); }
    void setInvalid(bool on);
    void continueCapture();        // starts listening as the next step of a chain of captures

signals:
    void captured();   // the user assigned this row by pressing a control

private:
    QString m_dst;
    QString m_label;
    QLabel *m_name;
    QAbstractButton *m_clear = nullptr;
    CaptureField *m_src;
    bool m_keptInvert = false;      // "invert_axes" already present in controllers.json: preserved as is, never offered
};

// What the editor holds at a moment, so the screen can be built again (new language) without losing what the
// user was in the middle of.
struct EditorSnapshot {
    bool valid = false;
    int index = -1;
    DeviceInfo current;
    QString name;
    QStringList sources;      // one per fixed row, in the order of the rows
    QList<bool> inverts;
    QVector<MapRow> extraRows;
    int scroll = 0;
};

// Pantalla para crear o editar un mando y su mapeo.
class EditorPage : public QWidget {
    Q_OBJECT
public:
    EditorPage(ConfigStore *store, Theme *theme, QWidget *parent = nullptr);
    ~EditorPage() override;
    void openNew();
    void openEdit(int index);
    EditorSnapshot snapshot() const;
    void restore(const EditorSnapshot &snap);

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void showEvent(QShowEvent *ev) override;
    void hideEvent(QHideEvent *ev) override;
    void resizeEvent(QResizeEvent *ev) override;

signals:
    void finished();   // guardado o cancelado: volver a la pantalla principal
    void aboutToSave();
    void saved();

private:
    void load(const DeviceInfo &d, int index);
    void clearBindings();
    // Fills the rows from what SDL knows about the chosen controller.
    void autoMap(AutoMap::Face face, int attempt = 0);
    // Tells a running service which controller is being edited, so it lets go of it (see "editing" in the script).
    void holdController();
    void releaseController();
    void selectName(const QString &name);
    void pickController(int index);   // a controller was chosen in the list
    void refreshDetected(bool manual);
    void updateHiddenNote();
    void captureAfter(MapRowWidget *row);   // moves on to the row below `row` on screen
    void syncNameWidth();   // every row gets the same name column, as wide as the longest name needs (up to a limit)
    // Fits the row heights to the window, so that the list as first seen ends on a whole row, with the same air
    // above the buttons as below the panel.
    void fitRows();
    void updateFold();   // hides that air's worth of list while it is not scrolled
    void trySave();

    ConfigStore *m_store;
    ControllerMonitor *m_monitor;
    int m_index = -1;
    DeviceInfo m_current;
    QString m_picked;   // controller the rows belong to: choosing it again does not map over them
    QLabel *m_title;
    QComboBox *m_name;
    SvgButton *m_refresh = nullptr;   // square button next to the name: as tall as the field
    QLabel *m_detectInfo;
    QLabel *m_autoInfo;   // outcome of the last automatic mapping
    QLabel *m_hiddenNote;
    QTimer *m_poll;
    QTimer *m_hold;            // keeps the "editing" file fresh
    int m_mapRequest = 0;      // a pending retry of autoMap() is dropped when this changes
    QStringList m_detected;
    QStringList m_nodes;   // /dev/input as of the last detection   // names currently in the list (to repopulate only when they change)
    QVector<MapRowWidget *> m_rowWidgets;   // fixed: one per control of the virtual controller
    QVector<MapRowWidget *> m_screenOrder;  // the same rows, top to bottom as shown
    QVector<MapRow> m_extraRows;            // rows of an existing file that the fixed layout cannot show: kept as they are
    QVBoxLayout *m_rows;                    // the single column of groups
    Theme *m_theme;
    QScrollArea *m_scroll;
    bool m_loaded = false;   // load() or restore() has run: there is something to snapshot
};
