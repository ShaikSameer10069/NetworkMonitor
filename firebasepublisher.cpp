#include "firebasepublisher.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QUrl>
#include <QDateTime>
#include <QEventLoop>
#include <QTimer>
#include <QMap>
#include <algorithm>

namespace {
constexpr int kHeartbeatIntervalMs = 30000;
}

// ---------------------------------------------------------------------------
// Key sanitizing - Firebase RTDB path keys may not contain . $ # [ ] / or
// control chars.
// ---------------------------------------------------------------------------
QString FirebasePublisher::sanitizeKey(const QString &target)
{
    QString key = target;
    const QString forbidden = ".$#[]/";
    for (int i = 0; i < key.size(); ++i)
    {
        if (forbidden.contains(key.at(i)) || key.at(i) < ' ')
            key[i] = '_';
    }
    if (key.isEmpty())
        key = "_";
    return key;
}

FirebasePublisher::FirebasePublisher(QObject *parent)
    : QObject(parent)
{
    m_state = FirebaseState::Disabled;
}

FirebasePublisher::~FirebasePublisher()
{
    shutdown();
}

// --- State helpers --------------------------------------------------------
void FirebasePublisher::setState(FirebaseState s, const QString &error)
{
    m_lastError = error;
    m_state = s;
    emit stateChanged(m_state);
}

FirebaseState FirebasePublisher::state() const { return m_state; }
QString FirebasePublisher::lastError() const { return m_lastError; }
bool FirebasePublisher::isSupported() { return true; }
bool FirebasePublisher::isReady() const { return m_ready; }

void FirebasePublisher::shutdown()
{
    stopHeartbeat();
    // Deleting the manager also deletes/aborts any in-flight replies (they are
    // its children), so this is safe to call while writes are outstanding.
    if (m_net)
    {
        delete m_net;
        m_net = nullptr;
    }
    m_ready = false;
    m_baseUrl.clear();
    m_authToken.clear();
    setState(FirebaseState::Disabled);
}

QString FirebasePublisher::urlFor(const QString &path) const
{
    QString u = m_baseUrl + QLatin1Char('/') + path + QStringLiteral(".json");
    if (!m_authToken.isEmpty())
        u += QStringLiteral("?auth=") + m_authToken;
    return u;
}

bool FirebasePublisher::initialize(const QString &authToken,
                                   const QString &databaseUrl,
                                   const QString &rootPath,
                                   QString *errorOut)
{
    shutdown();   // start clean so re-applying settings from the UI works

    auto fail = [&](const QString &msg) -> bool {
        if (errorOut) *errorOut = msg;
        m_ready = false;
        setState(FirebaseState::Error, msg);
        return false;
    };

    QString url = databaseUrl.trimmed();
    while (url.endsWith(QLatin1Char('/')))
        url.chop(1);
    if (url.isEmpty())
        return fail(QStringLiteral("No database URL configured."));

    m_baseUrl   = url;
    m_authToken = authToken.trimmed();
    m_rootPath  = rootPath.trimmed().isEmpty() ? QStringLiteral("network_monitor")
                                               : rootPath.trimmed();

    m_net = new QNetworkAccessManager(this);

    // Reachability probe: a shallow GET of the root node. A clean HTTP exchange
    // means the database is reachable and our credentials are accepted; a
    // transport error (host not found / refused / timeout) or an HTTP error
    // (e.g. 401 from locked rules) is surfaced so the header pill and settings
    // dialog show a truthful state instead of a silent no-op.
    QString probe = urlFor(m_rootPath);
    probe += (probe.contains(QLatin1Char('?')) ? QLatin1Char('&') : QLatin1Char('?'));
    probe += QStringLiteral("shallow=true");

    QNetworkRequest req{QUrl(probe)};
    QNetworkReply *reply = m_net->get(req);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(4000);
    loop.exec();

    if (!reply->isFinished())
    {
        reply->abort();
        reply->deleteLater();
        return fail(QStringLiteral("Timed out contacting %1").arg(m_baseUrl));
    }

    const QNetworkReply::NetworkError netErr = reply->error();
    const int httpStatus =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (netErr == QNetworkReply::NoError)
    {
        m_ready = true;
        setState(FirebaseState::Connected);
        startHeartbeat();
        return true;
    }

    if (httpStatus == 401 || httpStatus == 403)
        return fail(QStringLiteral(
            "Database rejected the request (HTTP %1). Set an auth secret, or "
            "allow access in the database rules.").arg(httpStatus));

    if (httpStatus > 0)
        return fail(QStringLiteral("Database returned HTTP %1.").arg(httpStatus));

    return fail(QStringLiteral("Cannot reach %1 (%2).").arg(m_baseUrl, errStr));
}

void FirebasePublisher::sendWrite(const QString &verb, const QString &path,
                                  const QByteArray &json)
{
    if (!m_ready || !m_net)
        return;

    QNetworkRequest req{QUrl(urlFor(path))};
    req.setHeader(QNetworkRequest::ContentTypeHeader,
                  QStringLiteral("application/json"));

    QNetworkReply *reply = nullptr;
    if (verb == QLatin1String("PUT"))
        reply = m_net->put(req, json);
    else if (verb == QLatin1String("POST"))
        reply = m_net->post(req, json);
    else if (verb == QLatin1String("DELETE"))
        reply = m_net->deleteResource(req);

    // Fire-and-forget: let the reply clean itself up when it finishes.
    if (reply)
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
}

void FirebasePublisher::publishStatus(const QString &name, const QString &target,
                                      const QString &status, int responseTimeMs,
                                      double uptimePercent, const QString &group)
{
    if (!m_ready)
        return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    QJsonObject o;
    o[QStringLiteral("name")]           = name;
    o[QStringLiteral("target")]         = target;
    o[QStringLiteral("status")]         = status;
    o[QStringLiteral("responseTimeMs")] = responseTimeMs;
    o[QStringLiteral("uptimePercent")]  = uptimePercent;
    o[QStringLiteral("group")]          = group;
    o[QStringLiteral("updatedAtMs")]    = static_cast<double>(nowMs);

    sendWrite(QStringLiteral("PUT"),
              m_rootPath + QStringLiteral("/hosts/") + sanitizeKey(target),
              QJsonDocument(o).toJson(QJsonDocument::Compact));

    // A bare JSON number is a valid value at a leaf node.
    sendWrite(QStringLiteral("PUT"),
              m_rootPath + QStringLiteral("/meta/lastPublishMs"),
              QByteArray::number(static_cast<qlonglong>(nowMs)));
}

void FirebasePublisher::removeHost(const QString &target)
{
    if (!m_ready)
        return;
    sendWrite(QStringLiteral("DELETE"),
              m_rootPath + QStringLiteral("/hosts/") + sanitizeKey(target),
              QByteArray());
}

void FirebasePublisher::publishEvent(const QString &name, const QString &target,
                                     const QString &oldStatus, const QString &newStatus,
                                     int responseTimeMs, const QString &group)
{
    if (!m_ready)
        return;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    QJsonObject o;
    o[QStringLiteral("name")]           = name;
    o[QStringLiteral("target")]         = target;
    o[QStringLiteral("from")]           = oldStatus;
    o[QStringLiteral("to")]             = newStatus;
    o[QStringLiteral("responseTimeMs")] = responseTimeMs;
    o[QStringLiteral("group")]          = group;
    o[QStringLiteral("atMs")]           = static_cast<double>(nowMs);

    // POST lets the RTDB mint a unique, chronologically-ordered push-id key, so
    // simultaneous transitions on different hosts never overwrite each other.
    sendWrite(QStringLiteral("POST"),
              m_rootPath + QStringLiteral("/events"),
              QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void FirebasePublisher::publishConfig(const QVector<FbHost> &hosts,
                                      const QStringList &branches)
{
    if (!m_ready)
        return;

    QJsonObject hostsObj;
    for (const FbHost &h : hosts)
    {
        QJsonObject rec;
        rec[QStringLiteral("name")]   = h.name;
        rec[QStringLiteral("target")] = h.target;
        rec[QStringLiteral("type")]   = h.type;
        rec[QStringLiteral("extra")]  = h.extra;
        rec[QStringLiteral("group")]  = h.group;
        hostsObj[sanitizeKey(h.target)] = rec;
    }

    QJsonArray branchArr;
    for (const QString &b : branches)
        branchArr.append(b);

    QJsonObject config;
    config[QStringLiteral("hosts")]       = hostsObj;
    config[QStringLiteral("branches")]    = branchArr;
    config[QStringLiteral("updatedAtMs")] =
        static_cast<double>(QDateTime::currentMSecsSinceEpoch());

    // One atomic overwrite so the cloud config is always internally consistent.
    sendWrite(QStringLiteral("PUT"),
              m_rootPath + QStringLiteral("/config"),
              QJsonDocument(config).toJson(QJsonDocument::Compact));
}

bool FirebasePublisher::fetchConfig(QVector<FbHost> *hosts, QStringList *branches,
                                    int timeoutMs)
{
    if (!m_ready || !m_net)
        return false;

    QNetworkRequest req{QUrl(urlFor(m_rootPath + QStringLiteral("/config")))};
    QNetworkReply *reply = m_net->get(req);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    if (!reply->isFinished())
    {
        reply->abort();
        reply->deleteLater();
        return false;                  // timed out -> caller uses local cache
    }

    const bool ok = (reply->error() == QNetworkReply::NoError);
    const QByteArray body = ok ? reply->readAll() : QByteArray();
    reply->deleteLater();
    if (!ok)
        return false;

    // RTDB returns the literal "null" when the node is empty, otherwise a JSON
    // object. Anything that isn't an object means "no usable config".
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &perr);
    if (perr.error != QJsonParseError::NoError || !doc.isObject())
        return false;

    const QJsonObject config = doc.object();

    if (hosts)
    {
        hosts->clear();
        const QJsonObject hostsObj = config.value(QStringLiteral("hosts")).toObject();
        for (auto it = hostsObj.begin(); it != hostsObj.end(); ++it)
        {
            const QJsonObject rec = it.value().toObject();
            FbHost h;
            h.name   = rec.value(QStringLiteral("name")).toString();
            h.target = rec.value(QStringLiteral("target")).toString();
            h.type   = rec.value(QStringLiteral("type")).toString();
            h.extra  = rec.value(QStringLiteral("extra")).toString();
            h.group  = rec.value(QStringLiteral("group")).toString();
            if (!h.target.isEmpty())
                hosts->append(h);
        }
    }

    if (branches)
    {
        branches->clear();
        const QJsonArray arr = config.value(QStringLiteral("branches")).toArray();
        for (int i = 0; i < arr.size(); ++i)
        {
            const QString p = arr.at(i).toString();
            if (!p.isEmpty())
                branches->append(p);
        }
    }

    return true;
}

bool FirebasePublisher::uploadHistory(const QVector<FbHistoryEntry> &entries,
                                      QString *errorOut, int timeoutMs)
{
    auto fail = [&](const QString &msg) -> bool {
        if (errorOut) *errorOut = msg;
        return false;
    };

    if (!m_ready || !m_net)
        return fail(QStringLiteral("Firebase is not connected."));

    // Bucket every transition under its host's sanitized key so the cloud
    // groups them the same way the /hosts node is keyed.
    QMap<QString, QVector<FbHistoryEntry>> byKey;
    for (const FbHistoryEntry &e : entries)
        byKey[sanitizeKey(e.target)].append(e);

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();

    QJsonObject historyObj;
    for (auto it = byKey.begin(); it != byKey.end(); ++it)
    {
        QVector<FbHistoryEntry> list = it.value();
        std::sort(list.begin(), list.end(),
                  [](const FbHistoryEntry &a, const FbHistoryEntry &b) { return a.atMs < b.atMs; });

        QJsonArray trans;
        for (const FbHistoryEntry &e : list)
        {
            QJsonObject t;
            t[QStringLiteral("from")] = e.from;
            t[QStringLiteral("to")]   = e.to;
            t[QStringLiteral("atMs")] = static_cast<double>(e.atMs);
            t[QStringLiteral("at")]   = e.at;
            trans.append(t);
        }

        QJsonObject node;
        node[QStringLiteral("name")]        = list.first().name;
        node[QStringLiteral("target")]      = list.first().target;
        node[QStringLiteral("group")]       = list.first().group;
        node[QStringLiteral("count")]       = trans.size();
        node[QStringLiteral("transitions")] = trans;
        node[QStringLiteral("updatedAtMs")] = static_cast<double>(nowMs);

        historyObj[it.key()] = node;
    }

    // One atomic overwrite of the whole node, so re-uploading simply refreshes
    // it to match the current local log (idempotent). Blocking, with feedback.
    const QByteArray body =
        QJsonDocument(historyObj).toJson(QJsonDocument::Compact);

    QNetworkRequest req{QUrl(urlFor(m_rootPath + QStringLiteral("/history")))};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *reply = m_net->put(req, body);

    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    if (!reply->isFinished())
    {
        reply->abort();
        reply->deleteLater();
        return fail(QStringLiteral("Timed out uploading history to %1.").arg(m_baseUrl));
    }

    const QNetworkReply::NetworkError netErr = reply->error();
    const int httpStatus =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (netErr == QNetworkReply::NoError)
        return true;

    if (httpStatus == 401 || httpStatus == 403)
        return fail(QStringLiteral(
            "Database rejected the write (HTTP %1). Set an auth secret, or allow "
            "writes in the database rules.").arg(httpStatus));

    if (httpStatus > 0)
        return fail(QStringLiteral("Database returned HTTP %1.").arg(httpStatus));

    return fail(QStringLiteral("Upload failed: %1").arg(errStr));
}

// --- Liveness heartbeat ---------------------------------------------------
void FirebasePublisher::startHeartbeat()
{
    stopHeartbeat();
    m_heartbeatTimer = new QTimer(this);
    m_heartbeatTimer->setInterval(kHeartbeatIntervalMs);
    connect(m_heartbeatTimer, &QTimer::timeout, this, &FirebasePublisher::publishHeartbeat);
    m_heartbeatTimer->start();
    publishHeartbeat();   // first beat right away, so the phone doesn't wait 30 s
}

void FirebasePublisher::stopHeartbeat()
{
    if (m_heartbeatTimer)
    {
        m_heartbeatTimer->stop();
        delete m_heartbeatTimer;
        m_heartbeatTimer = nullptr;
    }
}

void FirebasePublisher::publishHeartbeat()
{
    if (!m_ready)
        return;

    ++m_heartbeatSeq;
    QJsonObject o;
    o[QStringLiteral("seq")]     = static_cast<double>(m_heartbeatSeq);
    o[QStringLiteral("atMs")]    = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    o[QStringLiteral("running")] = true;

    sendWrite(QStringLiteral("PUT"),
              m_rootPath + QStringLiteral("/heartbeat"),
              QJsonDocument(o).toJson(QJsonDocument::Compact));
}

void FirebasePublisher::announceStopped(int timeoutMs)
{
    if (!m_ready || !m_net)
        return;

    stopHeartbeat();
    ++m_heartbeatSeq;

    QJsonObject o;
    o[QStringLiteral("seq")]     = static_cast<double>(m_heartbeatSeq);
    o[QStringLiteral("atMs")]    = static_cast<double>(QDateTime::currentMSecsSinceEpoch());
    o[QStringLiteral("running")] = false;
    const QByteArray body = QJsonDocument(o).toJson(QJsonDocument::Compact);

    QNetworkRequest req{QUrl(urlFor(m_rootPath + QStringLiteral("/heartbeat")))};
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply *reply = m_net->put(req, body);

    // Blocking on purpose: during shutdown a fire-and-forget write would be
    // cut off when the app exits. The timeout keeps quitting from hanging.
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();

    if (!reply->isFinished())
        reply->abort();
    reply->deleteLater();
}
