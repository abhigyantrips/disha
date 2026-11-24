#pragma once

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <memory>

class QMenu;
class QNetworkRequest;
class QOAuthHttpServerReplyHandler;
class QUrlQuery;

class GoogleCalendar : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)

public:
    explicit GoogleCalendar(QSettings &settings);
    ~GoogleCalendar() override;

    QVariantList rows() const;
    QString status() const;
    void addTrayMenu(QMenu *menu);
    void updateTime(const QDateTime &now);

Q_SIGNALS:
    void rowsChanged();
    void statusChanged();

private:
    void connectAccount();
    void cancelSignIn();
    void loadConnection();
    void requestToken(QUrlQuery form, bool signingIn);
    void refresh();
    void fetchColors();
    void fetchCalendarColor();
    void fetchLabels();
    void fetchEvents(const QString &page = {});
    void finishRefresh();
    void failRefresh(const QString &message);
    void setStatus(const QString &message);
    void rebuildRows(const QDateTime &now);
    void loadCache();
    bool saveCache() const;
    QNetworkRequest apiRequest(const QString &path, const QUrlQuery &query) const;

    QSettings &m_settings;
    QNetworkAccessManager m_network;
    QTimer m_refreshTimer;
    QTimer m_signInTimer;
    QTimer m_boundaryTimer;
    std::unique_ptr<QOAuthHttpServerReplyHandler> m_callback;

    QJsonObject m_credentials;
    QJsonObject m_signInClient;
    QString m_accessToken;
    QDateTime m_accessExpiry;
    QString m_state;
    QString m_verifier;
    bool m_busy = false;
    bool m_retrying = false;
    bool m_needsSignIn = false;
    bool m_selectingClient = false;

    QDateTime m_dayStart;
    QDateTime m_fetchDay;
    QJsonArray m_pendingEvents;
    QJsonObject m_pendingColors;
    QJsonObject m_pendingLabels;
    QString m_pendingCalendarColor;

    QJsonArray m_events;
    QJsonObject m_colors;
    QJsonObject m_labels;
    QString m_calendarColor;
    QVariantList m_rows;
    QString m_status;
};
