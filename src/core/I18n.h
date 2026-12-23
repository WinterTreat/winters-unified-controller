#pragma once
#include <QList>
#include <QObject>
#include <QString>

class AppSettings;
class QTranslator;

// Language of the interface.
//
// The source strings of the code are in English (tr("...")), so English needs no translation file. Every other
// language is a Qt translation file, translations/winters-unified-controller_<code>.ts, which CMake compiles and
// embeds in the executable (resource prefix :/i18n). The list of languages is NOT written in the code: it is
// whatever is found in :/i18n at run time, so adding a language only takes:
//     1. a new .ts file in translations/ (see translations/README.md),
//     2. one more line in the TS_FILES list of CMakeLists.txt.
//
// The choice is kept in settings.json under "language": "system" (follow the desktop, the default) or a code
// such as "es". Installing the translators makes Qt send QEvent::LanguageChange to every window; MainWindow
// reacts to it by rebuilding its screens.
class I18n : public QObject {
    Q_OBJECT
public:
    static constexpr const char *kSystem = "system";   // value of the setting: use the desktop language
    static constexpr const char *kSource = "en";       // language of the strings in the code

    struct Language {
        QString code;   // "en", "es", "pt_BR"...
        QString name;   // in its own language, e.g. "Español"
    };

    explicit I18n(AppSettings *settings, QObject *parent = nullptr);

    // Every language the app can show, English first and the rest sorted by name.
    const QList<Language> &languages() const { return m_languages; }

    QString choice() const;      // what the user picked: kSystem or a code
    QString current() const;     // the language really in use (a code of languages())
    void setChoice(const QString &choice);   // saves it and applies it right away

signals:
    void changed();   // after the translators were swapped

private:
    void discover();
    QString resolve(const QString &choice) const;   // kSystem -> best match for the desktop
    void apply(const QString &code);

    AppSettings *m_settings;
    QList<Language> m_languages;
    QString m_current;
    QTranslator *m_app = nullptr;    // this program's strings
    QTranslator *m_qt = nullptr;     // Qt's own (standard buttons, color / file dialogs), if installed
};
