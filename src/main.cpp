// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include <sailfishapp.h>

#include <QDir>
#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickView>
#include <QScopedPointer>

#include "addresstracker.h"

// Demo mode: fake data for screenshots, and settings and data files kept in a throwaway directory
static bool startDemo()
{
    if (qgetenv("CRYPTO_TRACKER_DEMO") != "1")
        return false;
    const QString dir = QDir::tempPath() + QStringLiteral("/harbour-crypto-address-tracker-demo");
    qputenv("XDG_CONFIG_HOME", (dir + QStringLiteral("/config")).toLocal8Bit());
    qputenv("XDG_DATA_HOME", (dir + QStringLiteral("/data")).toLocal8Bit());
    qputenv("XDG_CACHE_HOME", (dir + QStringLiteral("/cache")).toLocal8Bit());
    return true;
}

int main(int argc, char *argv[])
{
    const bool demo = startDemo();
    QScopedPointer<QGuiApplication> app(SailfishApp::application(argc, argv));
    AddressTracker tracker;                 // before the view: page destruction handlers still call it
    QScopedPointer<QQuickView> view(SailfishApp::createView());
    if (demo)
        tracker.enableDemo();
    view->rootContext()->setContextProperty(QStringLiteral("tracker"), &tracker);
    view->setSource(SailfishApp::pathToMainQml());
    view->show();
    return app->exec();
}
