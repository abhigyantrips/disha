#include "googlecalendar.h"

#include <KWallet>
#include <QColor>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QMenu>
#include <QNetworkReply>
#include <QOAuthHttpServerReplyHandler>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrlQuery>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

const auto connectedKey = u"googleCalendar/connected"_s;
const auto walletFolder = u"Disha"_s;
const auto walletKey = u"Google Calendar"_s;
const auto clientIdKey = u"client_id"_s;
const auto secretKey = u"client_secret"_s;
const auto refreshKey = u"refresh_token"_s;
const auto eventsScope = u"https://www.googleapis.com/auth/calendar.events.owned.readonly"_s;
const auto listScope = u"https://www.googleapis.com/auth/calendar.calendarlist.readonly"_s;
const auto metadataScope = u"https://www.googleapis.com/auth/calendar.calendars.readonly"_s;

QString cachePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + u"/google-calendar.json"_s;
}

std::unique_ptr<KWallet::Wallet> openWallet()
{
    using KWallet::Wallet;
    std::unique_ptr<Wallet> wallet(Wallet::openWallet(Wallet::LocalWallet(), 0));
    if (!wallet || !wallet->isOpen()) {
        return {};
    }
    return wallet;
}

QString randomOAuthValue()
{
    quint32 words[8];
    QRandomGenerator::system()->fillRange(words);
    return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(words), sizeof(words))
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QNetworkRequest networkRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    return request;
}

bool succeeded(QNetworkReply *reply)
{
    return reply->error() == QNetworkReply::NoError
        && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200;
}

QDateTime eventTime(const QJsonObject &value, const QTimeZone &zone)
{
    const auto date = QDate::fromString(value.value(u"date"_s).toString(), Qt::ISODate);
    if (date.isValid()) {
        return date.startOfDay(zone);
    }
    auto time = QDateTime::fromString(value.value(u"dateTime"_s).toString(), Qt::ISODate);
    if (time.timeSpec() == Qt::LocalTime) {
        const QTimeZone eventZone(value.value(u"timeZone"_s).toString().toUtf8());
        if (eventZone.isValid()) {
            time = QDateTime(time.date(), time.time(), eventZone);
        }
    }
    return time.toTimeZone(zone);
}

} // namespace

GoogleCalendar::GoogleCalendar(QSettings &settings)
    : m_settings(settings)
    , m_dayStart(QDate::currentDate().startOfDay(QTimeZone::systemTimeZone()))
{
    m_refreshTimer.setInterval(5 * 60 * 1000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &GoogleCalendar::refresh);

    m_signInTimer.setSingleShot(true);
    connect(&m_signInTimer, &QTimer::timeout, this, [this] {
        cancelSignIn();
        setStatus(tr("Google sign-in expired. Try again from the tray."));
    });

    m_boundaryTimer.setSingleShot(true);
    m_boundaryTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_boundaryTimer, &QTimer::timeout, this, [this] {
        updateTime(QDateTime::currentDateTime());
    });

    if (m_settings.value(connectedKey).toBool()) {
        loadCache();
        rebuildRows(QDateTime::currentDateTime());
        setStatus(tr("Checking Google Calendar…"));
        QTimer::singleShot(0, this, &GoogleCalendar::loadConnection);
    } else {
        setStatus(tr("Connect Google Calendar from the tray."));
    }
}

GoogleCalendar::~GoogleCalendar() = default;

QVariantList GoogleCalendar::rows() const
{
    return m_rows;
}

QString GoogleCalendar::status() const
{
    return m_status;
}

void GoogleCalendar::addTrayMenu(QMenu *menu)
{
    auto *calendar = menu->addMenu(tr("Google Calendar"));
    calendar->addAction(tr("Connect or switch account…"), this, &GoogleCalendar::connectAccount);
    calendar->addAction(tr("Refresh events"), this, &GoogleCalendar::refresh);
}

void GoogleCalendar::connectAccount()
{
    if (m_busy || m_selectingClient) {
        return;
    }
    const QScopedValueRollback selecting(m_selectingClient, true);
    const auto path = QFileDialog::getOpenFileName(nullptr, tr("Choose Google Desktop OAuth client JSON"),
        {}, tr("JSON files (*.json)"));
    if (path.isEmpty()) {
        return;
    }
    QFile file(path);
    QJsonObject client;
    if (file.open(QIODevice::ReadOnly) && file.size() <= 65536) {
        client = QJsonDocument::fromJson(file.readAll()).object().value(u"installed"_s).toObject();
    }
    const auto clientId = client.value(clientIdKey).toString();
    const auto secret = client.value(secretKey).toString();
    if (clientId.isEmpty() || secret.isEmpty()) {
        setStatus(tr("Choose a Google OAuth client JSON for a Desktop app."));
        return;
    }

    m_callback = std::make_unique<QOAuthHttpServerReplyHandler>(QHostAddress::LocalHost, 0);
    if (!m_callback->isListening()) {
        cancelSignIn();
        setStatus(tr("Couldn’t open the local Google sign-in callback."));
        return;
    }
    m_callback->setCallbackPath(u"/google-calendar"_s);
    m_callback->setCallbackText(tr("Return to Disha to finish connecting Google Calendar."));
    m_signInClient = {{clientIdKey, clientId}, {secretKey, secret}};
    m_state = randomOAuthValue();
    m_verifier = randomOAuthValue();

    connect(m_callback.get(), &QOAuthHttpServerReplyHandler::callbackReceived, this,
        [this](const QVariantMap &values) {
            if (values.value(u"state"_s).toString() != m_state || m_state.isEmpty()) {
                return;
            }
            const auto redirect = m_callback->callback();
            m_callback->close();
            m_signInTimer.stop();
            m_state.clear();
            const auto code = values.value(u"code"_s).toString();
            if (code.isEmpty()) {
                cancelSignIn();
                setStatus(tr("Google Calendar authorization was declined."));
                return;
            }
            QUrlQuery form;
            form.addQueryItem(u"grant_type"_s, u"authorization_code"_s);
            form.addQueryItem(u"code"_s, code);
            form.addQueryItem(u"redirect_uri"_s, redirect);
            form.addQueryItem(u"code_verifier"_s, m_verifier);
            m_verifier.clear();
            setStatus(tr("Connecting Google Calendar…"));
            requestToken(form, true);
        }, Qt::QueuedConnection);

    const auto challenge = QCryptographicHash::hash(m_verifier.toLatin1(), QCryptographicHash::Sha256)
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QUrl url(u"https://accounts.google.com/o/oauth2/v2/auth"_s);
    QUrlQuery query;
    query.addQueryItem(u"client_id"_s, clientId);
    query.addQueryItem(u"redirect_uri"_s, m_callback->callback());
    query.addQueryItem(u"response_type"_s, u"code"_s);
    query.addQueryItem(u"scope"_s, eventsScope + u' ' + listScope + u' ' + metadataScope);
    query.addQueryItem(u"state"_s, m_state);
    query.addQueryItem(u"code_challenge"_s, QString::fromLatin1(challenge));
    query.addQueryItem(u"code_challenge_method"_s, u"S256"_s);
    query.addQueryItem(u"access_type"_s, u"offline"_s);
    query.addQueryItem(u"prompt"_s, u"consent select_account"_s);
    url.setQuery(query);
    m_busy = true;
    if (QDesktopServices::openUrl(url)) {
        m_signInTimer.start(180000);
        setStatus(tr("Finish Google sign-in in your browser."));
    } else {
        cancelSignIn();
        setStatus(tr("Couldn’t open the browser for Google sign-in."));
    }
}

void GoogleCalendar::cancelSignIn()
{
    m_signInTimer.stop();
    // Stop accepting callbacks while Qt finishes writing the browser response.
    if (m_callback) {
        m_callback->close();
    }
    m_signInClient = {};
    m_state.clear();
    m_verifier.clear();
    m_busy = false;
}

void GoogleCalendar::loadConnection()
{
    if (m_busy) {
        return;
    }
    m_busy = true;
    QString stored;
    const auto wallet = openWallet();
    if (!wallet) {
        failRefresh(tr("Unlock KWallet and refresh Google Calendar."));
        return;
    }
    if (!wallet->setFolder(walletFolder) || wallet->readPassword(walletKey, stored) != 0) {
        failRefresh(tr("Connect Google Calendar from the tray."));
        return;
    }
    m_credentials = QJsonDocument::fromJson(stored.toUtf8()).object();
    m_busy = false;
    if (m_credentials.value(refreshKey).toString().isEmpty()
        || m_credentials.value(clientIdKey).toString().isEmpty()
        || m_credentials.value(secretKey).toString().isEmpty()) {
        m_credentials = {};
        failRefresh(tr("Connect Google Calendar from the tray."));
        return;
    }
    m_refreshTimer.start();
    refresh();
}

void GoogleCalendar::requestToken(QUrlQuery form, bool signingIn)
{
    const auto &client = signingIn ? m_signInClient : m_credentials;
    form.addQueryItem(clientIdKey, client.value(clientIdKey).toString());
    form.addQueryItem(secretKey, client.value(secretKey).toString());
    auto request = networkRequest(QUrl(u"https://oauth2.googleapis.com/token"_s));
    request.setHeader(QNetworkRequest::ContentTypeHeader, u"application/x-www-form-urlencoded"_s);
    // QUrlQuery leaves literal plus signs intact. The token endpoint treats them as spaces.
    const auto encoded = form.query(QUrl::FullyEncoded).toUtf8().replace("+", "%2B");
    auto *reply = m_network.post(request, encoded);
    connect(reply, &QNetworkReply::finished, this, [this, reply, signingIn] {
        reply->deleteLater();
        const auto response = QJsonDocument::fromJson(reply->readAll()).object();
        const auto access = response.value(u"access_token"_s).toString();
        if (!succeeded(reply) || access.isEmpty()) {
            if (signingIn) {
                cancelSignIn();
                failRefresh(tr("Couldn’t authorize Google Calendar. Check your OAuth client."));
            } else if (response.value(u"error"_s).toString() == u"invalid_grant"_s) {
                m_needsSignIn = true;
                m_refreshTimer.stop();
                failRefresh(tr("Google Calendar access expired. Reconnect from the tray."));
            } else {
                failRefresh(tr("Couldn’t refresh Google Calendar access."));
            }
            return;
        }
        if (signingIn) {
            const auto newRefresh = response.value(refreshKey).toString();
            if (newRefresh.isEmpty()) {
                cancelSignIn();
                failRefresh(tr("Google did not grant offline access. Reconnect from the tray."));
                return;
            }
            auto credentials = m_signInClient;
            credentials.insert(refreshKey, newRefresh);
            auto wallet = openWallet();
            const auto bytes = QJsonDocument(credentials).toJson(QJsonDocument::Compact);
            if (!wallet || (!wallet->hasFolder(walletFolder) && !wallet->createFolder(walletFolder))
                || !wallet->setFolder(walletFolder) || wallet->writePassword(walletKey, QString::fromUtf8(bytes)) != 0) {
                cancelSignIn();
                failRefresh(tr("Couldn’t save Google Calendar access in KWallet."));
                return;
            }
            cancelSignIn();
            m_credentials = credentials;
            m_settings.setValue(connectedKey, true);
            m_needsSignIn = false;
            m_events = {};
            m_colors = {};
            m_labels = {};
            m_calendarColor.clear();
            QFile::remove(cachePath());
            rebuildRows(QDateTime::currentDateTime());
            m_refreshTimer.start();
        }
        m_accessToken = access;
        m_accessExpiry = QDateTime::currentDateTimeUtc().addSecs(response.value(u"expires_in"_s).toInt(3600));
        if (signingIn) {
            refresh();
        } else {
            fetchColors();
        }
    });
}

void GoogleCalendar::refresh()
{
    if (m_busy || m_needsSignIn || m_selectingClient) {
        return;
    }
    if (m_credentials.isEmpty()) {
        if (m_settings.value(connectedKey).toBool()) {
            loadConnection();
        }
        return;
    }
    m_busy = true;
    m_retrying = false;
    m_fetchDay = m_dayStart;
    if (m_rows.isEmpty()) {
        setStatus(tr("Fetching Google Calendar events…"));
    }
    if (!m_accessToken.isEmpty() && m_accessExpiry > QDateTime::currentDateTimeUtc().addSecs(60)) {
        fetchColors();
    } else {
        QUrlQuery form;
        form.addQueryItem(u"grant_type"_s, refreshKey);
        form.addQueryItem(refreshKey, m_credentials.value(refreshKey).toString());
        requestToken(form, false);
    }
}

QNetworkRequest GoogleCalendar::apiRequest(const QString &path, const QUrlQuery &query) const
{
    QUrl url(u"https://www.googleapis.com/calendar/v3/"_s + path);
    url.setQuery(query);
    auto request = networkRequest(url);
    request.setRawHeader("Authorization", "Bearer " + m_accessToken.toUtf8());
    return request;
}

void GoogleCalendar::fetchColors()
{
    m_pendingEvents = {};
    m_pendingColors = m_colors;
    m_pendingLabels = m_labels;
    m_pendingCalendarColor = m_calendarColor;
    auto *reply = m_network.get(apiRequest(u"colors"_s, {}));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (succeeded(reply)) {
            const auto palette = QJsonDocument::fromJson(reply->readAll()).object().value(u"event"_s).toObject();
            if (!palette.isEmpty()) {
                m_pendingColors = palette;
            }
        }
        fetchCalendarColor();
    });
}

void GoogleCalendar::fetchCalendarColor()
{
    QUrlQuery query;
    query.addQueryItem(u"fields"_s, u"backgroundColor"_s);
    auto *reply = m_network.get(apiRequest(u"users/me/calendarList/primary"_s, query));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (succeeded(reply)) {
            const auto color = QJsonDocument::fromJson(reply->readAll()).object().value(u"backgroundColor"_s).toString();
            if (QColor::isValidColorName(color)) {
                m_pendingCalendarColor = color;
            }
        }
        fetchLabels();
    });
}

void GoogleCalendar::fetchLabels()
{
    QUrlQuery query;
    query.addQueryItem(u"fields"_s, u"labelProperties(eventLabels(id,backgroundColor))"_s);
    auto *reply = m_network.get(apiRequest(u"calendars/primary"_s, query));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto data = QJsonDocument::fromJson(reply->readAll());
        if (succeeded(reply) && data.isObject()) {
            QJsonObject labels;
            const auto properties = data.object().value(u"labelProperties"_s).toObject();
            for (const auto &value : properties.value(u"eventLabels"_s).toArray()) {
                const auto label = value.toObject();
                const auto id = label.value(u"id"_s).toString();
                const auto color = label.value(u"backgroundColor"_s).toString();
                if (!id.isEmpty() && QColor::isValidColorName(color)) {
                    labels.insert(id, color);
                }
            }
            m_pendingLabels = std::move(labels);
        }
        fetchEvents();
    });
}

void GoogleCalendar::fetchEvents(const QString &page)
{
    const auto day = m_fetchDay.date();
    const auto zone = m_fetchDay.timeZone();
    QUrlQuery query;
    // All-day entries use the calendar's dates for the API filter. Filter locally after fetching.
    query.addQueryItem(u"timeMin"_s, day.addDays(-2).startOfDay(zone).toUTC().toString(Qt::ISODate));
    query.addQueryItem(u"timeMax"_s, day.addDays(3).startOfDay(zone).toUTC().toString(Qt::ISODate));
    query.addQueryItem(u"singleEvents"_s, u"true"_s);
    query.addQueryItem(u"orderBy"_s, u"startTime"_s);
    query.addQueryItem(u"fields"_s, u"nextPageToken,items(summary,start,end,status,colorId,eventLabelId)"_s);
    if (!page.isEmpty()) {
        query.addQueryItem(u"pageToken"_s, page);
    }
    auto *reply = m_network.get(apiRequest(u"calendars/primary/events"_s, query));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto data = QJsonDocument::fromJson(reply->readAll());
        const auto object = data.object();
        const auto items = object.value(u"items"_s);
        if (!succeeded(reply) || !data.isObject() || (!items.isArray() && !items.isUndefined())) {
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 401 && !m_retrying) {
                m_retrying = true;
                m_accessToken.clear();
                QUrlQuery form;
                form.addQueryItem(u"grant_type"_s, refreshKey);
                form.addQueryItem(refreshKey, m_credentials.value(refreshKey).toString());
                requestToken(form, false);
            } else {
                failRefresh(tr("Couldn’t fetch Google Calendar events."));
            }
            return;
        }
        for (const auto &event : items.toArray()) {
            if (event.isObject() && event.toObject().value(u"status"_s).toString() != u"cancelled"_s) {
                m_pendingEvents.append(event);
            }
        }
        const auto nextPage = object.value(u"nextPageToken"_s).toString();
        if (nextPage.isEmpty()) {
            finishRefresh();
        } else {
            fetchEvents(nextPage);
        }
    });
}

void GoogleCalendar::finishRefresh()
{
    m_busy = false;
    m_events = std::move(m_pendingEvents);
    m_colors = std::move(m_pendingColors);
    m_labels = std::move(m_pendingLabels);
    m_calendarColor = std::move(m_pendingCalendarColor);
    const bool cached = saveCache();
    rebuildRows(QDateTime::currentDateTime());
    setStatus(!cached ? tr("Couldn’t save calendar events for offline use.")
                      : (m_rows.isEmpty() ? tr("No events today.") : QString{}));
    if (m_fetchDay != m_dayStart) {
        refresh();
    }
}

void GoogleCalendar::failRefresh(const QString &message)
{
    m_busy = false;
    setStatus(message);
}

void GoogleCalendar::setStatus(const QString &message)
{
    if (message != m_status) {
        m_status = message;
        Q_EMIT statusChanged();
    }
}

void GoogleCalendar::updateTime(const QDateTime &now)
{
    const auto dayStart = now.date().startOfDay(QTimeZone::systemTimeZone());
    const bool dayChanged = dayStart != m_dayStart || dayStart.timeZone() != m_dayStart.timeZone();
    m_dayStart = dayStart;
    rebuildRows(now);
    if (dayChanged) {
        refresh();
    }
}

void GoogleCalendar::rebuildRows(const QDateTime &now)
{
    struct Event {
        QDateTime start;
        QDateTime end;
        QString title;
        QString color;
        bool allDay;
    };

    QList<Event> events;
    const auto zone = m_dayStart.timeZone();
    const auto dayEnd = m_dayStart.date().addDays(1).startOfDay(zone);
    for (const auto &value : m_events) {
        const auto event = value.toObject();
        const auto startValue = event.value(u"start"_s).toObject();
        const auto start = eventTime(startValue, zone);
        const auto end = eventTime(event.value(u"end"_s).toObject(), zone);
        if (!start.isValid() || !end.isValid() || end < start || start >= dayEnd
            || end < m_dayStart || (end == m_dayStart && start != end)) {
            continue;
        }
        const auto colorId = event.value(u"colorId"_s).toString();
        const auto color = m_colors.value(colorId).toObject().value(u"background"_s).toString();
        const auto labelColor = m_labels.value(event.value(u"eventLabelId"_s).toString()).toString();
        const auto accent = labelColor.isEmpty() ? color : labelColor;
        events.append({start, end, event.value(u"summary"_s).toString(),
            QColor::isValidColorName(accent) ? accent : m_calendarColor, startValue.contains(u"date"_s)});
    }
    std::stable_sort(events.begin(), events.end(), [](const Event &left, const Event &right) {
        return left.start < right.start;
    });

    qsizetype recentPast = -1;
    QDateTime nextBoundary = dayEnd;
    for (qsizetype index = 0; index < events.size(); ++index) {
        const auto &event = events[index];
        if (event.end <= now && (recentPast < 0 || event.end >= events[recentPast].end)) {
            recentPast = index;
        }
        for (const auto &boundary : {event.start, event.end}) {
            if (boundary > now && boundary < nextBoundary) {
                nextBoundary = boundary;
            }
        }
    }

    QVariantList rows;
    int upcoming = 0;
    for (qsizetype index = 0; index < events.size(); ++index) {
        const auto &event = events[index];
        const bool current = event.start <= now && event.end > now;
        const bool nearby = index == recentPast || (event.start > now && upcoming++ < 2);
        QString time;
        const auto start = event.start.time().toString(u"HH:mm"_s);
        const auto end = event.end.time().toString(u"HH:mm"_s);
        if (event.allDay || (event.start < m_dayStart && event.end >= dayEnd)) {
            time = tr("All day");
        } else if (event.start < m_dayStart) {
            time = tr("Until %1").arg(end);
        } else if (event.end >= dayEnd) {
            time = tr("From %1").arg(start);
        } else if (event.start == event.end) {
            time = start;
        } else {
            time = tr("%1–%2").arg(start, end);
        }
        rows.append(QVariantMap{
            {u"title"_s, event.title.isEmpty() ? tr("Untitled event") : event.title},
            {u"time"_s, time},
            {u"color"_s, event.color.isEmpty() ? u"#a5a5a5"_s : event.color},
            {u"current"_s, current},
            {u"opacity"_s, current ? 1.0 : (nearby ? 0.70 : 0.45)}
        });
    }
    if (rows != m_rows) {
        m_rows = std::move(rows);
        Q_EMIT rowsChanged();
    }
    if (!m_events.isEmpty()) {
        m_boundaryTimer.start(static_cast<int>(std::max<qint64>(1, now.msecsTo(nextBoundary))));
    }
}

void GoogleCalendar::loadCache()
{
    QFile file(cachePath());
    if (file.open(QIODevice::ReadOnly)) {
        const auto cache = QJsonDocument::fromJson(file.readAll()).object();
        m_events = cache.value(u"events"_s).toArray();
        m_colors = cache.value(u"colors"_s).toObject();
        m_labels = cache.value(u"labels"_s).toObject();
        const auto color = cache.value(u"calendarColor"_s).toString();
        if (QColor::isValidColorName(color)) {
            m_calendarColor = color;
        }
    }
}

bool GoogleCalendar::saveCache() const
{
    const auto data = QJsonDocument(QJsonObject{{u"events"_s, m_events}, {u"colors"_s, m_colors}, {u"labels"_s, m_labels},
        {u"calendarColor"_s, m_calendarColor}}).toJson(QJsonDocument::Compact);
    const auto path = cachePath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(data) == data.size() && file.commit();
}
