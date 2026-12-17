#pragma once
#include "ConfigStore.h"

#include <QWidget>
#include <functional>

class CaptureField;
class ControllerMonitor;
class QComboBox;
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
    QString label() const { return m_label; }
    QString src() const;
    bool invert() const { return m_keptInvert; }   // not editable here: only carried over from the file
    void setBinding(const QString &src, bool invert);
    void clearBinding() { setBinding({}, false); }
    void setInvalid(bool on);
    void setLocked(bool locked);   // another row is capturing: this one cannot be touched

signals:
    void listeningChanged(bool listening);

private:
    QString m_dst;
    QString m_label;
    CaptureField *m_src;
    QWidget *m_clear;
    bool m_keptInvert = false;      // "invert_axes" already present in controllers.json: preserved as is, never offered
};

// Pantalla para crear o editar un mando y su mapeo.
class EditorPage : public QWidget {
    Q_OBJECT
public:
    EditorPage(ConfigStore *store, Theme *theme, QWidget *parent = nullptr);
    void openNew();
    void openEdit(int index);

protected:
    void showEvent(QShowEvent *ev) override;
    void hideEvent(QHideEvent *ev) override;

signals:
    void finished();   // guardado o cancelado: volver a la pantalla principal

private:
    void load(const DeviceInfo &d, int index);
    void clearBindings();
    void fillStandard();
    void refreshDetected(bool manual);
    void updateHiddenNote();
    void trySave();

    ConfigStore *m_store;
    ControllerMonitor *m_monitor;
    int m_index = -1;
    DeviceInfo m_current;
    QLabel *m_title;
    QComboBox *m_name;
    QLabel *m_detectInfo;
    QLabel *m_hiddenNote;
    QTimer *m_poll;
    QStringList m_detected;
    QStringList m_nodes;   // /dev/input as of the last detection   // names currently in the list (to repopulate only when they change)
    QVector<MapRowWidget *> m_rowWidgets;   // fixed: one per control of the virtual controller
    QVector<MapRow> m_extraRows;            // rows of an existing file that the fixed layout cannot show: kept as they are
    QVBoxLayout *m_rows;                    // the single column of groups
    Theme *m_theme;
    QScrollArea *m_scroll;
};
