#include "core/I18n.h"
#include "core/AppSettings.h"

#include <QCoreApplication>
#include <QDirIterator>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>
#include <algorithm>

static const QString kPrefix = QStringLiteral("winters-unified-controller_");
static const QString kDir = QStringLiteral(":/i18n");

// Every translation file has to translate this one with the name of its own language ("Español", "Português"...).
// It is what the language list shows, so nobody has to maintain a separate table of names in the code.
//: Name of this language, written in this same language (e.g. "Español"). It is shown in the language list.
static const char *const kLanguageName = QT_TRANSLATE_NOOP("I18n", "English");

static QString nameIn(QTranslator &t) { return t.translate("I18n", kLanguageName); }

I18n::I18n(AppSettings *settings, QObject *parent) : QObject(parent), m_settings(settings)
{
    discover();
    apply(resolve(choice()));
}

void I18n::discover()
{
    m_languages = {{QString::fromLatin1(kSource), QStringLiteral("English")}};
    QDirIterator it(kDir, {kPrefix + "*.qm"}, QDir::Files);
    while (it.hasNext()) {
        const QString file = it.next();
        const QString code = it.fileName().mid(kPrefix.size()).chopped(3);   // winters-unified-controller_es.qm -> es
        QTranslator t;
        if (code.isEmpty() || !t.load(file)) continue;
        const QString name = nameIn(t);
        m_languages.push_back({code, name.isEmpty() ? code : name});
    }
    std::sort(m_languages.begin() + 1, m_languages.end(),
              [](const Language &a, const Language &b) { return a.name.localeAwareCompare(b.name) < 0; });
}

QString I18n::choice() const
{
    const QString c = m_settings->value("language", kSystem).toString();
    if (c == kSystem) return c;
    for (const Language &l : m_languages)
        if (l.code == c) return c;
    return QString::fromLatin1(kSystem);   // saved language that this build no longer has
}

QString I18n::current() const { return m_current; }

void I18n::setChoice(const QString &choice)
{
    if (choice == this->choice()) return;
    m_settings->setValue("language", choice);
    apply(resolve(choice));
}

// "system": the first of the desktop's preferred languages that we have, trying the exact one ("pt_BR") and then
// the bare language ("pt"). Nothing matches -> English.
QString I18n::resolve(const QString &choice) const
{
    auto has = [this](const QString &code) {
        for (const Language &l : m_languages)
            if (l.code.compare(code, Qt::CaseInsensitive) == 0) return l.code;
        return QString();
    };
    if (choice != kSystem) {
        const QString c = has(choice);
        return c.isEmpty() ? QString::fromLatin1(kSource) : c;
    }
    for (const QString &ui : QLocale::system().uiLanguages()) {   // "es-DO", "en-US"...
        QString code = ui;
        code.replace('-', '_');
        if (QString c = has(code); !c.isEmpty()) return c;
        if (QString c = has(code.section('_', 0, 0)); !c.isEmpty()) return c;
    }
    return QString::fromLatin1(kSource);
}

void I18n::apply(const QString &code)
{
    if (code == m_current) return;
    m_current = code;

    // Remove the previous ones first: loading a new language never leaves strings of the old one behind.
    for (QTranslator **t : {&m_app, &m_qt}) {
        if (!*t) continue;
        QCoreApplication::removeTranslator(*t);
        delete *t;
        *t = nullptr;
    }
    if (code != kSource) {
        m_app = new QTranslator(this);
        if (m_app->load(kDir + "/" + kPrefix + code + ".qm")) QCoreApplication::installTranslator(m_app);
        else { delete m_app; m_app = nullptr; }

        // Qt's own texts ("Cancel", "Open", the color dialog...). Optional: it needs the qt6-translations package.
        m_qt = new QTranslator(this);
        if (m_qt->load(QLocale(code), QStringLiteral("qtbase"), QStringLiteral("_"),
                       QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            QCoreApplication::installTranslator(m_qt);
        else { delete m_qt; m_qt = nullptr; }
    }
    emit changed();
}
