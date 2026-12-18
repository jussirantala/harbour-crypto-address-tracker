// harbour-crypto-address-tracker, GPL-3.0-or-later.
#include <sailfishapp.h>

#include <QGuiApplication>
#include <QQmlContext>
#include <QQuickView>
#include <QScopedPointer>

#include "addresstracker.h"

int main(int argc, char *argv[])
{
    QScopedPointer<QGuiApplication> app(SailfishApp::application(argc, argv));
    QScopedPointer<QQuickView> view(SailfishApp::createView());
    AddressTracker tracker;
    view->rootContext()->setContextProperty(QStringLiteral("tracker"), &tracker);
    view->setSource(SailfishApp::pathToMainQml());
    view->show();
    return app->exec();
}
