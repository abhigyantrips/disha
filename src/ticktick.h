#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QSettings>
#include <QTime>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

class QMenu;
class QNetworkRequest;

class TickTick : public QObject
{
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged FINAL)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged FINAL)

public:
    explicit TickTick(QSettings &settings);

    QVariantList rows() const;
    QString status() const;
    void addTrayMenu(QMenu *menu);
    void updateTime(QTime time);

Q_SIGNALS:
    void rowsChanged();
    void statusChanged();

private:
    struct List {
        QString id;
        QString name;
        QStringList tasks;
    };

    void connectAccount();
    void editTimings();
    void loadToken();
    void refresh();
    void startSync(const QString &token, bool replacingToken);
    void fetchLists(int offset);
    void fetchNextList();
    void finishSync();
    void failSync(const QString &message, bool unauthorized = false);
    void setStatus(const QString &message);
    void rebuildRows();
    void loadCache();
    bool saveCache() const;
    QNetworkRequest request(const QString &path) const;

    QSettings &m_settings;
    QNetworkAccessManager m_network;
    QTimer m_refreshTimer;
    QString m_token;
    QString m_status;
    QList<List> m_lists;
    QVariantMap m_timings;
    QVariantList m_rows;
    QTime m_time;

    QString m_syncToken;
    QList<List> m_pendingLists;
    qsizetype m_nextList = 0;
    bool m_replacingToken = false;
    bool m_editing = false;
    bool m_loadingToken = false;
};
