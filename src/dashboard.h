#pragma once

#include "googlecalendar.h"
#include "ticktick.h"

#include <KStatusNotifierItem>

#include <QQmlEngine>
#include <QSettings>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

class QMenu;
class QQuickView;
class QScreen;

class DashboardState : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Dashboard state is owned by the tray app")
    Q_PROPERTY(bool primary READ primary NOTIFY primaryChanged FINAL)
    Q_PROPERTY(QString timeText READ timeText NOTIFY clockChanged FINAL)
    Q_PROPERTY(QString dateText READ dateText NOTIFY clockChanged FINAL)
    Q_PROPERTY(QString note READ note WRITE setNote NOTIFY noteChanged FINAL)
    Q_PROPERTY(TickTick *tickTick READ tickTick CONSTANT FINAL)
    Q_PROPERTY(GoogleCalendar *googleCalendar READ googleCalendar CONSTANT FINAL)

public:
    DashboardState();
    ~DashboardState() override;

    bool primary() const;
    QString timeText() const;
    QString dateText() const;
    QString note() const;
    void setNote(const QString &note);
    TickTick *tickTick();
    GoogleCalendar *googleCalendar();

Q_SIGNALS:
    void primaryChanged();
    void clockChanged();
    void noteChanged();

private:
    void updateClock();
    void setPrimary(bool primary);
    void updateKeyboardInteractivity();
    void rebuildDisplayMenu();
    void updateDisplaySelection();
    void selectDisplay(const QString &name);
    void showOnSelectedDisplay();

    QSettings m_settings;
    TickTick m_tickTick;
    GoogleCalendar m_googleCalendar;
    QString m_display;
    bool m_primary;
    QString m_note;
    QString m_timeText;
    QString m_dateText;
    QTimer m_clockTimer;
    KStatusNotifierItem m_tray;
    QMenu *m_displayMenu = nullptr;
    QQmlEngine m_engine;
    std::unique_ptr<QQuickView> m_view;
    QScreen *m_visibleScreen = nullptr;
};
