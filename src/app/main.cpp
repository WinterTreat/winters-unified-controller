#include "core/AppSettings.h"
#include "core/ConfigStore.h"
#include "core/I18n.h"
#include "input/InputProbe.h"
#include "app/MainWindow.h"
#include "input/SdlProbe.h"
#include "app/SingleInstance.h"
#include "daemon/Entry.h"
#include "theme/BlurBehind.h"
#include "theme/Theme.h"
#include "theme/Ui.h"

#include <QApplication>
#include <cstdio>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>

#include <unistd.h>

static QString resolveConfig(const QString &arg)
{
    // Explicit path, or ~/.config/winters-unified-controller/controllers.json.
    if (!arg.isEmpty()) return QFileInfo(arg).absoluteFilePath();
    return QDir(AppSettings::configDir()).filePath("controllers.json");
}

int main(int argc, char *argv[])
{
    // The root modes (--daemon, --install) end here: they never create a QApplication.
    if (const int code = daemonns::runRootMode(argc, argv); code >= 0) return code;
    if (geteuid() == 0) {
        fprintf(stderr, "Run the app as your normal user: it asks for permission by itself when it needs it.\n");
        return 1;
    }

    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);   // closing the window may leave the app in the background
    Ui::scaleAppFont();
    QApplication::setOrganizationName("winters-unified-controller");
    QApplication::setApplicationName("winters-unified-controller-gui");
    QApplication::setApplicationDisplayName("Winter's Unified Controller");
    QApplication::setApplicationVersion(QStringLiteral(WINTERS_VERSION));   // from project(... VERSION) in CMakeLists.txt
    QApplication::setDesktopFileName("winters-unified-controller-gui");
    QApplication::setWindowIcon(QIcon(":/icons/winters-unified-controller-gui.svg"));

    QCommandLineParser parser;
    parser.setApplicationDescription("One virtual controller for many physical ones");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption listOpt("list-devices", "Lists the controllers detected by SDL3 and all input devices (diagnostics) and exits.");
    parser.addOption(listOpt);
    parser.addPositionalArgument("config", "Path to controllers.json (default: ~/.config/winters-unified-controller/controllers.json)");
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

    SingleInstance instance;
    if (!instance.claim()) return 0;

    const QString path = resolveConfig(parser.positionalArguments().value(0));

    ConfigStore store;
    QString error;
    const bool ok = store.load(path, &error);

    AppSettings settings(AppSettings::defaultPath());   // settings.json in ~/.config/winters-unified-controller
    const bool blur = BlurBehind::available();
    Theme::setBlurBehind(blur);
    Theme theme(&settings);
    I18n i18n(&settings);   // installs the translation chosen in Settings (or the desktop's) before any window exists
    MainWindow w(&store, &settings, &theme, &i18n, ok ? QString() : error);
    if (blur) new BlurBehind(&w, &theme);   // owned by the window
    QObject::connect(&instance, &SingleInstance::activated, &w, &MainWindow::open);
    w.show();
    return app.exec();
}
