#include "dashboard.h"

#include <LayerShellQt/Window>

#include <QActionGroup>
#include <QDateTime>
#include <QGuiApplication>
#include <QLocale>
#include <QMenu>
#include <QQuickView>
#include <QScreen>

using LayerWindow = LayerShellQt::Window;

DashboardState::DashboardState()
    : m_tickTick(m_settings)
    , m_googleCalendar(m_settings)
    , m_display(m_settings.value(QStringLiteral("display")).toString())
    , m_primary(m_settings.value(QStringLiteral("primary"), false).toBool())
    , m_note(m_settings.value(QStringLiteral("note")).toString())
{
    m_tray.setTitle(tr("Disha"));
    m_tray.setIconByName(QStringLiteral("preferences-system-time"));
    m_tray.setCategory(KStatusNotifierItem::ApplicationStatus);
    m_tray.setStatus(KStatusNotifierItem::Active);
    m_tray.setIsMenu(true);
    m_tray.setStandardActionsEnabled(false);

    auto *menu = new QMenu;
    m_displayMenu = menu->addMenu(tr("Display"));
    auto *modes = new QActionGroup(menu);
    const auto addMode = [this, menu, modes](const QString &label, bool primary) {
        auto *action = menu->addAction(label, this, [this, primary] { setPrimary(primary); });
        action->setCheckable(true);
        modes->addAction(action);
        action->setChecked(m_primary == primary);
    };
    addMode(tr("Idle"), false);
    addMode(tr("Primary"), true);
    m_tickTick.addTrayMenu(menu);
    m_googleCalendar.addTrayMenu(menu);
    menu->addSeparator();
    menu->addAction(tr("Quit"), qApp, &QCoreApplication::quit);
    m_tray.setContextMenu(menu);

    const auto updateDisplays = [this] {
        rebuildDisplayMenu();
        showOnSelectedDisplay();
    };
    const auto &app = *qGuiApp;
    connect(&app, &QGuiApplication::screenAdded, this, updateDisplays);
    connect(&app, &QGuiApplication::screenRemoved, this, updateDisplays);
    connect(&app, &QGuiApplication::primaryScreenChanged, this, &DashboardState::showOnSelectedDisplay);
    connect(&app, &QCoreApplication::aboutToQuit, this, [this] { m_settings.sync(); });

    m_clockTimer.setSingleShot(true);
    m_clockTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_clockTimer, &QTimer::timeout, this, &DashboardState::updateClock);
    updateClock();
    updateDisplays();
}

DashboardState::~DashboardState() = default;

bool DashboardState::primary() const
{
    return m_primary;
}

QString DashboardState::timeText() const
{
    return m_timeText;
}

QString DashboardState::dateText() const
{
    return m_dateText;
}

QString DashboardState::note() const
{
    return m_note;
}

void DashboardState::setNote(const QString &note)
{
    if (note == m_note) {
        return;
    }
    m_note = note;
    m_settings.setValue(QStringLiteral("note"), note);
    Q_EMIT noteChanged();
}

TickTick *DashboardState::tickTick()
{
    return &m_tickTick;
}

GoogleCalendar *DashboardState::googleCalendar()
{
    return &m_googleCalendar;
}

void DashboardState::updateClock()
{
    const auto now = QDateTime::currentDateTime();
    const auto time = now.time();
    m_tickTick.updateTime(time);
    m_googleCalendar.updateTime(now);
    const auto locale = QLocale();
    m_timeText = locale.toString(time, QStringLiteral("HH:mm"));
    m_dateText = locale.toString(now.date(), QStringLiteral("dddd, d MMMM yyyy"));
    Q_EMIT clockChanged();

    const int remaining = (60 - time.second()) * 1000 - time.msec();
    m_clockTimer.start(remaining);
}

void DashboardState::setPrimary(bool primary)
{
    if (m_primary == primary) {
        return;
    }
    m_primary = primary;
    m_settings.setValue(QStringLiteral("primary"), primary);
    updateKeyboardInteractivity();
    Q_EMIT primaryChanged();
}

void DashboardState::updateKeyboardInteractivity()
{
    if (m_view) {
        LayerWindow::get(m_view.get())->setKeyboardInteractivity(
            m_primary ? LayerWindow::KeyboardInteractivityOnDemand : LayerWindow::KeyboardInteractivityNone);
    }
}

void DashboardState::rebuildDisplayMenu()
{
    m_displayMenu->clear();

    auto *followPrimary = m_displayMenu->addAction(tr("Follow primary display"), this, [this] {
        selectDisplay({});
    });
    followPrimary->setCheckable(true);
    auto *displays = new QActionGroup(followPrimary);
    displays->addAction(followPrimary);

    const auto addDisplay = [this, displays](const QString &label, const QString &name, bool available = true) {
        auto *action = m_displayMenu->addAction(label, this, [this, name] { selectDisplay(name); });
        action->setData(name);
        action->setCheckable(true);
        action->setEnabled(available);
        displays->addAction(action);
    };
    bool selectedDisplayAttached = false;
    for (const auto *screen : QGuiApplication::screens()) {
        const auto name = screen->name();
        if (name.isEmpty()) {
            continue;
        }
        const auto model = screen->model().trimmed();
        const auto label = model.isEmpty() || model == name ? name : tr("%1 (%2)").arg(model, name);
        addDisplay(label, name);
        selectedDisplayAttached |= m_display == name;
    }

    if (!m_display.isEmpty() && !selectedDisplayAttached) {
        addDisplay(tr("%1 (disconnected)").arg(m_display), m_display, false);
    }
    updateDisplaySelection();
}

void DashboardState::updateDisplaySelection()
{
    // Keep the action IDs stable so Plasma can update its cached radio states.
    for (auto *action : m_displayMenu->actions()) {
        const bool selected = action->data().toString() == m_display;
        action->setChecked(selected);
        if (!action->isEnabled()) {
            action->setVisible(selected);
        }
    }
}

void DashboardState::selectDisplay(const QString &name)
{
    if (m_display == name) {
        return;
    }
    m_display = name;
    if (name.isEmpty()) {
        m_settings.remove(QStringLiteral("display"));
    } else {
        m_settings.setValue(QStringLiteral("display"), name);
    }
    updateDisplaySelection();
    showOnSelectedDisplay();
}

void DashboardState::showOnSelectedDisplay()
{
    const auto screens = QGuiApplication::screens();
    QScreen *selected = nullptr;
    if (m_display.isEmpty()) {
        selected = QGuiApplication::primaryScreen();
        if (selected && selected->name().isEmpty()) {
            selected = nullptr;
        }
    } else {
        for (auto *screen : screens) {
            if (screen->name() == m_display) {
                selected = screen;
                break;
            }
        }
    }
    if (selected == m_visibleScreen) {
        return;
    }

    // The Wayland output is assigned when the layer surface is created.
    m_view.reset();
    m_visibleScreen = selected;
    if (!selected) {
        return;
    }

    m_view = std::make_unique<QQuickView>(&m_engine, nullptr);
    m_view->setTitle(tr("Disha Dashboard"));
    m_view->setFlags(Qt::Window | Qt::FramelessWindowHint);
    m_view->setColor(Qt::black);
    m_view->setScreen(selected);
    m_view->setResizeMode(QQuickView::SizeRootObjectToView);

    auto *layer = LayerWindow::get(m_view.get());
    layer->setScope(QStringLiteral("disha"));
    layer->setLayer(LayerWindow::LayerBottom);
    layer->setScreen(selected);
    layer->setAnchors(LayerWindow::Anchors{
        LayerWindow::AnchorTop, LayerWindow::AnchorRight, LayerWindow::AnchorBottom, LayerWindow::AnchorLeft});
    // Cover the output even where panels reserve space, without reserving any ourselves.
    layer->setExclusiveZone(-1);
    layer->setDesiredSize(QSize(0, 0));
    layer->setActivateOnShow(false);
    updateKeyboardInteractivity();

    m_view->setInitialProperties({{QStringLiteral("dashboard"), QVariant::fromValue(this)}});
    m_view->setSource(QUrl(QStringLiteral("qrc:/qt/qml/Disha/Dashboard.qml")));
    if (m_view->status() != QQuickView::Ready) {
        qCritical("Disha could not load the dashboard.");
        QMetaObject::invokeMethod(qApp, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
        return;
    }
    m_view->show();
}
