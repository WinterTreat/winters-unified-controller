#include "AppSettings.h"
#include "ConfigStore.h"
#include "InputProbe.h"
#include "MainWindow.h"
#include "SdlProbe.h"
#include "Theme.h"

#include <QApplication>
#include <cstdio>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>

static QString resolveConfig(const QString &arg)
{
    if (!arg.isEmpty()) return QFileInfo(arg).absoluteFilePath();
    const QString appDir = QCoreApplication::applicationDirPath();
    for (const QString &dir : {appDir, appDir + "/..", QDir::currentPath()}) {
        const QString p = QDir(dir).filePath("controllers.json");
        if (QFile::exists(p)) return QDir::cleanPath(p);
    }
    return QDir(QDir::currentPath()).filePath("controllers.json");
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("winters-unified-controller");
    QApplication::setApplicationName("winters-unified-controller-gui");
    QApplication::setApplicationDisplayName("Winter's Unified Controller");
    QApplication::setDesktopFileName("winters-unified-controller-gui");

    QCommandLineParser parser;
    parser.setApplicationDescription("GUI for winters-unified-controller.py");
    parser.addHelpOption();
    QCommandLineOption listOpt("list-devices", "Lists the controllers detected by SDL3 and all input devices (diagnostics) and exits.");
    parser.addOption(listOpt);
    parser.addPositionalArgument("config", "Path to controllers.json (default: next to the executable or in the current directory)");
    parser.process(app);

    if (parser.isSet(listOpt)) {
        QString err;
        const auto pads = SdlProbe::connected(QString(), &err);
        printf("Detected by SDL3 (what the editor offers):\n");
        if (!err.isEmpty()) printf("  SDL3 error: %s\n", qPrintable(err));
        else if (pads.isEmpty()) printf("  (none)\n");
        for (const auto &c : pads)
            printf("  %-45s | %s | %04x:%04x\n", qPrintable(c.name), qPrintable(c.path), c.vendor, c.product);
        printf("\nAll input devices (/proc/bus/input/devices):\n");
        for (const auto &e : InputProbe::entries())
            printf("%-45s | %s%s\n", qPrintable(e.name), qPrintable(e.handlers), e.hasAbs ? " | ABS" : "");
        return 0;
    }

    const QString path = resolveConfig(parser.positionalArguments().value(0));

    ConfigStore store;
    QString error;
    const bool ok = store.load(path, &error);

    AppSettings settings(AppSettings::defaultPath());   // settings.json next to the executable
    Theme theme(&settings);
    MainWindow w(&store, &theme, ok ? QString() : error);
    w.show();
    return app.exec();
}
