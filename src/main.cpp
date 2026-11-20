#include "dashboard.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QQuickStyle>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("Disha"));
    app.setApplicationName(QStringLiteral("Disha"));
    app.setQuitOnLastWindowClosed(false);

    if (!app.platformName().startsWith(QStringLiteral("wayland"))) {
        qCritical("Disha requires a Plasma Wayland session.");
        return 1;
    }

    const auto service = QStringLiteral("io.github.abhigyantrips.Disha");
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService(service)) {
        if (bus.interface() && bus.interface()->isServiceRegistered(service).value()) {
            return 0;
        }
        qCritical("Disha could not register on the session D-Bus.");
        return 1;
    }

    QQuickStyle::setStyle(QStringLiteral("Basic"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    QQuickWindow::setTextRenderType(QQuickWindow::CurveTextRendering);
#else
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
#endif

    DashboardState dashboard;
    return app.exec();
}
