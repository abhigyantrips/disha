#include "ticktick.h"

#include <KWallet>

#include <QCheckBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGridLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QNetworkReply>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTimeEdit>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;

namespace {

const auto walletFolder = u"Disha"_s;
const auto tokenKey = u"TickTick"_s;
const auto connectedKey = u"ticktick/connected"_s;
const auto timingsKey = u"ticktick/timings"_s;
constexpr int pageSize = 200;

using Wallet = KWallet::Wallet;

std::unique_ptr<Wallet> openWallet()
{
    std::unique_ptr<Wallet> wallet(Wallet::openWallet(Wallet::LocalWallet(), 0));
    if (!wallet || !wallet->isOpen()) {
        return {};
    }
    return wallet;
}

QString cachePath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + u"/ticktick.json"_s;
}

bool activeAt(const QVariant &timing, QTime now)
{
    const auto times = timing.toList();
    if (times.size() != 2) {
        return false;
    }
    const auto start = times[0].toTime();
    const auto end = times[1].toTime();
    if (!start.isValid() || !end.isValid() || !now.isValid()) {
        return false;
    }
    if (start == end) {
        return true;
    }
    return start < end ? (now >= start && now < end) : (now >= start || now < end);
}

int httpStatus(QNetworkReply *reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

} // namespace

TickTick::TickTick(QSettings &settings)
    : m_settings(settings)
    , m_timings(settings.value(timingsKey).toMap())
    , m_time(QTime::currentTime())
{
    if (m_settings.value(connectedKey).toBool()) {
        loadCache();
        setStatus(tr("Checking TickTick…"));
        QTimer::singleShot(0, this, &TickTick::loadToken);
    } else {
        setStatus(tr("Connect TickTick from the tray."));
    }

    m_refreshTimer.setInterval(5 * 60 * 1000);
    connect(&m_refreshTimer, &QTimer::timeout, this, &TickTick::refresh);
}

QVariantList TickTick::rows() const
{
    return m_rows;
}

QString TickTick::status() const
{
    return m_status;
}

void TickTick::addTrayMenu(QMenu *menu)
{
    auto *tasksMenu = menu->addMenu(tr("TickTick"));
    tasksMenu->addAction(tr("Open TickTick Web"), this, [] {
        QDesktopServices::openUrl(QUrl(u"https://ticktick.com/webapp/"_s));
    });
    tasksMenu->addAction(tr("Connect with API token…"), this, &TickTick::connectAccount);
    tasksMenu->addAction(tr("Refresh tasks"), this, &TickTick::refresh);
    tasksMenu->addAction(tr("List timings…"), this, &TickTick::editTimings);
}

void TickTick::connectAccount()
{
    if (!m_syncToken.isEmpty() || m_editing || m_loadingToken) {
        return;
    }
    const QScopedValueRollback editing(m_editing, true);
    bool accepted = false;
    const auto token = QInputDialog::getText(nullptr, tr("Connect TickTick"),
        tr("In TickTick Web, open Settings → Account → API Token.\nPaste the personal API token here."),
        QLineEdit::Password, {}, &accepted).trimmed();
    if (accepted && !token.isEmpty() && m_syncToken.isEmpty()) {
        startSync(token, true);
    }
}

void TickTick::editTimings()
{
    if (m_editing) {
        return;
    }
    const QScopedValueRollback editing(m_editing, true);
    QDialog dialog;
    dialog.setWindowTitle(tr("TickTick list timings"));
    auto *layout = new QVBoxLayout(&dialog);
    auto *help = new QLabel(m_lists.isEmpty()
        ? tr("Connect TickTick and fetch your lists first.")
        : tr("Times repeat daily in local time. If the end is earlier, the list stays active past midnight. "
             "Matching times keep the list active all day."));
    help->setWordWrap(true);
    layout->addWidget(help);

    struct TimingEditor {
        QString id;
        QCheckBox *enabled;
        QTimeEdit *start;
        QTimeEdit *end;
    };
    QList<TimingEditor> editors;

    if (!m_lists.isEmpty()) {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        auto *contents = new QWidget;
        auto *grid = new QGridLayout(contents);
        grid->addWidget(new QLabel(tr("Active list")), 0, 0);
        grid->addWidget(new QLabel(tr("From")), 0, 1);
        grid->addWidget(new QLabel(tr("Until")), 0, 2);
        grid->setColumnStretch(0, 1);
        int row = 1;
        for (const auto &list : m_lists) {
            const auto times = m_timings.value(list.id).toList();
            const auto startTime = times.value(0).toTime();
            const auto endTime = times.value(1).toTime();
            const bool scheduled = startTime.isValid() && endTime.isValid();

            auto *enabled = new QCheckBox(list.name);
            enabled->setChecked(scheduled);
            auto *start = new QTimeEdit(scheduled ? startTime : QTime(9, 0));
            auto *end = new QTimeEdit(scheduled ? endTime : QTime(17, 0));
            start->setAccessibleName(tr("%1 start time").arg(list.name));
            end->setAccessibleName(tr("%1 end time").arg(list.name));
            for (auto *field : {start, end}) {
                field->setDisplayFormat(u"HH:mm"_s);
                field->setEnabled(scheduled);
                connect(enabled, &QCheckBox::toggled, field, &QTimeEdit::setEnabled);
            }
            grid->addWidget(enabled, row, 0);
            grid->addWidget(start, row, 1);
            grid->addWidget(end, row, 2);
            editors.append({list.id, enabled, start, end});
            ++row;
        }
        grid->setRowStretch(row, 1);
        scroll->setWidget(contents);
        layout->addWidget(scroll);
    }

    auto *buttons = new QDialogButtonBox(editors.isEmpty() ? QDialogButtonBox::Close
        : QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (!editors.isEmpty()) {
        dialog.resize(520, 340);
    }
    if (dialog.exec() == QDialog::Accepted) {
        for (const auto &editor : editors) {
            if (editor.enabled->isChecked()) {
                m_timings.insert(editor.id, QVariantList{editor.start->time(), editor.end->time()});
            } else {
                m_timings.remove(editor.id);
            }
        }
        m_settings.setValue(timingsKey, m_timings);
        rebuildRows();
    }
}

void TickTick::loadToken()
{
    if (m_loadingToken) {
        return;
    }
    const QScopedValueRollback loading(m_loadingToken, true);
    auto wallet = openWallet();
    if (!wallet) {
        setStatus(tr("Unlock KWallet and refresh TickTick."));
        return;
    }
    if (!wallet->setFolder(walletFolder) || wallet->readPassword(tokenKey, m_token) != 0 || m_token.isEmpty()) {
        m_token.clear();
        setStatus(tr("Connect TickTick from the tray."));
        return;
    }
    m_refreshTimer.start();
    startSync(m_token, false);
}

void TickTick::refresh()
{
    if (!m_syncToken.isEmpty() || m_editing || m_loadingToken) {
        return;
    }
    if (!m_token.isEmpty()) {
        startSync(m_token, false);
    } else if (m_settings.value(connectedKey).toBool()) {
        loadToken();
    }
}

void TickTick::startSync(const QString &token, bool replacingToken)
{
    m_syncToken = token;
    m_replacingToken = replacingToken;
    m_pendingLists.clear();
    m_nextList = 0;
    if (m_lists.isEmpty() || replacingToken) {
        setStatus(tr("Fetching TickTick lists…"));
    }
    fetchLists(0);
}

QNetworkRequest TickTick::request(const QString &path) const
{
    QNetworkRequest request(QUrl(u"https://api.ticktick.com/open/v1/"_s + path));
    request.setRawHeader("Authorization", "Bearer " + m_syncToken.toUtf8());
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    return request;
}

void TickTick::fetchLists(int offset)
{
    auto *reply = m_network.get(request(u"project?offset=%1&limit=%2"_s.arg(offset).arg(pageSize)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, offset] {
        reply->deleteLater();
        const auto result = QJsonDocument::fromJson(reply->readAll());
        if (reply->error() != QNetworkReply::NoError || httpStatus(reply) != 200 || !result.isArray()) {
            failSync(tr("Couldn’t fetch TickTick lists."), httpStatus(reply) == 401 || httpStatus(reply) == 403);
            return;
        }
        const auto projects = result.array();
        for (const auto &entry : projects) {
            const auto list = entry.toObject();
            const auto id = list.value(u"id"_s).toString();
            const auto name = list.value(u"name"_s).toString();
            if (!id.isEmpty() && !name.isEmpty() && !list.value(u"closed"_s).toBool()
                && list.value(u"kind"_s).toString() != u"NOTE"_s) {
                m_pendingLists.append({id, name, {}});
            }
        }
        if (projects.size() == pageSize) {
            fetchLists(offset + pageSize);
        } else {
            fetchNextList();
        }
    });
}

void TickTick::fetchNextList()
{
    if (m_nextList == m_pendingLists.size()) {
        finishSync();
        return;
    }

    const auto path = u"project/"_s + QString::fromLatin1(QUrl::toPercentEncoding(m_pendingLists[m_nextList].id))
        + u"/data"_s;
    auto *reply = m_network.get(request(path));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto data = QJsonDocument::fromJson(reply->readAll()).object();
        auto &list = m_pendingLists[m_nextList];
        const auto tasks = data.value(u"tasks"_s);
        if (reply->error() != QNetworkReply::NoError || httpStatus(reply) != 200
            || data.value(u"project"_s).toObject().value(u"id"_s).toString() != list.id
            || (!tasks.isArray() && !tasks.isNull() && !tasks.isUndefined())) {
            failSync(tr("Couldn’t fetch all TickTick tasks."), httpStatus(reply) == 401);
            return;
        }

        QList<QJsonObject> openTasks;
        for (const auto &entry : tasks.toArray()) {
            const auto task = entry.toObject();
            if (task.value(u"status"_s).toInt() == 0 && task.value(u"kind"_s).toString() != u"NOTE"_s
                && !task.value(u"title"_s).toString().isEmpty()) {
                openTasks.append(task);
            }
        }
        std::stable_sort(openTasks.begin(), openTasks.end(), [](const QJsonObject &left, const QJsonObject &right) {
            return left.value(u"sortOrder"_s).toInteger() < right.value(u"sortOrder"_s).toInteger();
        });
        for (const auto &task : openTasks) {
            list.tasks.append(task.value(u"title"_s).toString());
        }
        ++m_nextList;
        fetchNextList();
    });
}

void TickTick::finishSync()
{
    if (m_replacingToken) {
        auto wallet = openWallet();
        if (!wallet || (!wallet->hasFolder(walletFolder) && !wallet->createFolder(walletFolder))
            || !wallet->setFolder(walletFolder) || wallet->writePassword(tokenKey, m_syncToken) != 0) {
            failSync(tr("Couldn’t save the TickTick token in KWallet."));
            return;
        }
        m_token = m_syncToken;
        m_settings.setValue(connectedKey, true);
    }
    m_refreshTimer.start();
    m_syncToken.clear();
    m_lists = std::move(m_pendingLists);
    if (!saveCache()) {
        setStatus(tr("Couldn’t save tasks for offline use."));
    } else {
        setStatus(m_lists.isEmpty() ? tr("No TickTick task lists found.") : QString{});
    }
    rebuildRows();
}

void TickTick::failSync(const QString &message, bool unauthorized)
{
    const bool replacingToken = m_replacingToken;
    m_syncToken.clear();
    m_pendingLists.clear();
    if (unauthorized && !replacingToken) {
        m_refreshTimer.stop();
        setStatus(tr("TickTick rejected the token. Reconnect from the tray."));
    } else if (unauthorized) {
        setStatus(tr("TickTick rejected the new token."));
    } else {
        setStatus(message);
    }
}

void TickTick::setStatus(const QString &message)
{
    if (message != m_status) {
        m_status = message;
        Q_EMIT statusChanged();
    }
}

void TickTick::updateTime(QTime time)
{
    const auto minute = QTime(time.hour(), time.minute());
    if (minute == m_time) {
        return;
    }
    const bool changed = std::any_of(m_lists.begin(), m_lists.end(), [this, minute](const List &list) {
        const auto timing = m_timings.value(list.id);
        return activeAt(timing, m_time) != activeAt(timing, minute);
    });
    m_time = minute;
    if (changed) {
        rebuildRows();
    }
}

void TickTick::rebuildRows()
{
    QVariantList rows;
    for (const bool active : {true, false}) {
        for (const auto &list : m_lists) {
            if (activeAt(m_timings.value(list.id), m_time) != active) {
                continue;
            }
            rows.append(QVariantMap{{u"active"_s, active}, {u"kind"_s, u"list"_s}, {u"text"_s, list.name}});
            if (list.tasks.isEmpty()) {
                rows.append(QVariantMap{{u"active"_s, active}, {u"kind"_s, u"empty"_s},
                    {u"text"_s, tr("No open tasks")}});
            }
            for (const auto &title : list.tasks) {
                rows.append(QVariantMap{{u"active"_s, active}, {u"kind"_s, u"task"_s}, {u"text"_s, title}});
            }
        }
    }
    if (rows != m_rows) {
        m_rows = std::move(rows);
        Q_EMIT rowsChanged();
    }
}

void TickTick::loadCache()
{
    QFile file(cachePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const auto entries = QJsonDocument::fromJson(file.readAll()).array();
    for (const auto &entry : entries) {
        const auto object = entry.toObject();
        List list{object.value(u"id"_s).toString(), object.value(u"name"_s).toString(), {}};
        if (list.id.isEmpty() || list.name.isEmpty()) {
            continue;
        }
        for (const auto &title : object.value(u"tasks"_s).toArray()) {
            list.tasks.append(title.toString());
        }
        m_lists.append(std::move(list));
    }
    rebuildRows();
}

bool TickTick::saveCache() const
{
    QJsonArray lists;
    for (const auto &list : m_lists) {
        lists.append(QJsonObject{{u"id"_s, list.id}, {u"name"_s, list.name},
            {u"tasks"_s, QJsonArray::fromStringList(list.tasks)}});
    }
    const auto bytes = QJsonDocument(lists).toJson(QJsonDocument::Compact);
    const auto path = cachePath();
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        return false;
    }
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly)
        && file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
        && file.write(bytes) == bytes.size() && file.commit();
}
