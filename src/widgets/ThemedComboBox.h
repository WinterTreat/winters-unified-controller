#pragma once
#include <QComboBox>

class QFrame;

// QComboBox whose drop-down list is joined to the field and rounded like the rest of the app:
//
//   closed:  the field is fully rounded;
//   open:    the field keeps its top corners rounded and squares the bottom ones, and the list below it has square top
//            corners and rounded bottom ones, so both read as one piece.
//
// The look itself is in the style sheet (Theme.cpp): the field gets the property open="true" while the list is
// shown, and the list is framed by a child QFrame#comboPopupFrame. What a style sheet cannot do (a list window with
// see-through corners) is done here.
class ThemedComboBox : public QComboBox {
public:
    explicit ThemedComboBox(QWidget *parent = nullptr);
    void showPopup() override;
    // false: scrolling over the field changes nothing (and does not focus it either)
    void setWheelEnabled(bool on) { m_wheelEnabled = on; setFocusPolicy(on ? Qt::WheelFocus : Qt::StrongFocus); }

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;
    void wheelEvent(QWheelEvent *ev) override;

private:
    void preparePopup();
    void setOpen(bool on);

    bool m_wheelEnabled = true;

    QWidget *m_container = nullptr;   // the window that holds the list
    QFrame *m_frame = nullptr;        // border + rounded corners drawn over the list
};
