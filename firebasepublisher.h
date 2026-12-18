#ifndef FIREBASEPUBLISHER_H
#define FIREBASEPUBLISHER_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

class QNetworkAccessManager;
class QTimer;

// One persisted host record, mirrored to/from Firebase under <root>/config.
// Kept as plain strings so this header stays independent of MainWindow's
// HostEntry / MonitorType (MainWindow converts between the two). "type" holds
// the human string form ("Ping" / "TCP Port" / "HTTP(S)").
struct FbHost
{
    QString name;
    QString target;
    QString type;
    QString extra;
    QString group;
};

// One UP<->DOWN transition parsed from the local log (logs.txt), used by the
// "Upload All History" action to mirror the full history to <root>/history.
// "at" is the original human string ("dd-MM-yyyy hh:mm:ss"); "atMs" is that
// same instant in epoch millis so cloud readers can sort/scan numerically.
struct FbHistoryEntry
{
    QString name;
    QString target;
    QString group;
    QString from;    // "UP" | "DOWN"
    QString to;      // "UP" | "DOWN"
    qint64  atMs = 0;
    QString at;      // "dd-MM-yyyy hh:mm:ss"
};

// Connection/availability state, surfaced to the UI indicator.
enum class FirebaseState
{
    Unsupported,  // kept for API/back-compat - the REST client is always built,
                  // so this value is no longer produced at runtime.
    Disabled,     // supported, but not enabled/configured yet
    Connected,    // initialized and publishing
    Error         // enabled but initialize() failed (see lastError())
};

// Pushes live host status up to a Firebase Realtime Database so the current
// UP/DOWN picture can be viewed remotely (phone, web dashboard, another PC)
// without exposing this desktop app's own RemoteApiServer to the internet.
//
// Backend: the Realtime Database REST API over Qt's QNetworkAccessManager
// (PUT / POST / DELETE / GET against "<databaseUrl>/<path>.json"). This needs
// only Qt Network - no Firebase C++ SDK, no MSVC-only prebuilt libraries - so
// it links and runs under any Qt kit including MinGW.
//
// Data layout written per host (under a configurable root path):
//
//   <root>/hosts/<sanitized-target>
//       name           : "Lane 1 ICS"
//       target         : "192.168.1.10"
//       status         : "UP" | "DOWN"
//       responseTimeMs : 12            (-1 when DOWN / unknown)
//       uptimePercent  : 99.4          (-1 when not yet known)
//       group          : "Lane > Lane 1"
//       updatedAtMs    : 1756531200000 (epoch millis, server-agnostic)
//   <root>/meta
//       lastPublishMs  : 1756531200000
//   <root>/heartbeat
//       seq, atMs, running  (liveness; see publishHeartbeat)
//   <root>/events/<push-id>          (append-only UP<->DOWN transition log)
//   <root>/config                    (authoritative host list + branch tree)
//   <root>/history/<sanitized-target>
//       name, target, group, count, updatedAtMs
//       transitions/<i>              (full UP<->DOWN log from the local file,
//                                     each: from, to, atMs, at) - written in
//                                     bulk by the "Upload All History" action
//
// All public methods are safe to call from the GUI thread. Writes are
// fire-and-forget (the reply is discarded on completion); the only blocking
// call is fetchConfig(), which spins a nested QEventLoop with a timeout and is
// meant for the one-shot startup read.
class FirebasePublisher : public QObject
{
    Q_OBJECT

public:
    explicit FirebasePublisher(QObject *parent = nullptr);
    ~FirebasePublisher() override;

    // Brings the publisher online.
    //   authToken   : optional. When non-empty it is appended to every request
    //                 as "?auth=<token>" - use a Realtime Database secret
    //                 (Project settings -> Service accounts -> Database secrets)
    //                 or an ID token. Leave empty when the database rules allow
    //                 unauthenticated access (e.g. open development rules).
    //   databaseUrl : e.g. "https://my-project-default-rtdb.firebaseio.com" or a
    //                 regional URL "https://<db>.<region>.firebasedatabase.app".
    //   rootPath    : node everything is written under (default
    //                 "network_monitor").
    // Returns true once configured (and a quick reachability probe succeeded).
    // On failure fills *errorOut (if provided) and leaves the publisher
    // not-ready (publishStatus becomes a no-op).
    bool initialize(const QString &authToken,
                    const QString &databaseUrl,
                    const QString &rootPath,
                    QString *errorOut = nullptr);

    // Tears down any live connection and returns to the Disabled state. Safe to
    // call repeatedly; used by the settings UI before re-applying a changed
    // configuration.
    void shutdown();

    bool isReady() const;

    // Current state + last error message, for the header indicator / settings
    // dialog. lastError() is empty unless state() == FirebaseState::Error.
    FirebaseState state() const;
    QString lastError() const;
    static bool isSupported();   // always true - REST client is always built

    // Writes/overwrites one host's current snapshot. Cheap and non-blocking;
    // silently does nothing when the publisher isn't ready. responseTimeMs and
    // uptimePercent use -1 to mean "not applicable / unknown".
    void publishStatus(const QString &name,
                        const QString &target,
                        const QString &status,
                        int responseTimeMs,
                        double uptimePercent,
                        const QString &group);

    // Removes a host node (call when a host is deleted so the cloud view stays
    // in sync). No-op when not ready.
    void removeHost(const QString &target);

    // Appends an immutable status-change event under <root>/events the instant
    // a host flips UP<->DOWN, so transitions are captured live and never lost
    // (the per-host snapshot node just holds the latest value and can be
    // overwritten before a reader sees it). Uses a push-id key so concurrent
    // changes never collide. No-op when not ready.
    void publishEvent(const QString &name,
                      const QString &target,
                      const QString &oldStatus,
                      const QString &newStatus,
                      int responseTimeMs,
                      const QString &group);

    // Firebase RTDB keys may not contain '.', '$', '#', '[', ']', or '/'.
    // Exposed as a static helper so callers/tests can reason about the key.
    static QString sanitizeKey(const QString &target);

    // --- Config as source of truth (Firebase-first, local file is a cache) --
    // Mirrors the full host list + branch tree to <root>/config in one atomic
    // write. Called after any add/edit/remove so Firebase always holds the
    // authoritative copy. No-op when not ready.
    void publishConfig(const QVector<FbHost> &hosts, const QStringList &branches);

    // Blocking read (up to timeoutMs) of <root>/config, used once at startup.
    // Fills *hosts/*branches and returns true when Firebase has a config node;
    // returns false on timeout, error, empty node, or when not ready (caller
    // then falls back to the local cache files).
    bool fetchConfig(QVector<FbHost> *hosts, QStringList *branches, int timeoutMs = 4000);

    // Bulk-uploads the full UP<->DOWN transition history to <root>/history in
    // one atomic overwrite (PUT), grouped per host by sanitized target with a
    // chronologically-sorted "transitions" array. Unlike the fire-and-forget
    // writers this BLOCKS (nested QEventLoop, up to timeoutMs) and reports the
    // real outcome, since it is a user-initiated "Upload All History" action
    // that wants a success/failure message. Returns false (filling *errorOut)
    // when not ready, on timeout, or on an HTTP/transport error.
    bool uploadHistory(const QVector<FbHistoryEntry> &entries,
                       QString *errorOut = nullptr,
                       int timeoutMs = 15000);

    // Liveness heartbeat. Once initialized, publishes <root>/heartbeat every
    // 30 s with a rising "seq" and the publish time. The phone treats the
    // desktop as silent when seq stops changing. announceStopped() writes
    // running=false so the phone can tell "closed" from "silent". It blocks
    // briefly, so call it only on real shutdown.
    void publishHeartbeat();
    void announceStopped(int timeoutMs = 1500);

signals:
    // Emitted whenever state() changes (e.g. after initialize()/shutdown()),
    // so the UI indicator can refresh without polling.
    void stateChanged(FirebaseState state);

private:
    void setState(FirebaseState s, const QString &error = QString());

    // Builds "<m_baseUrl>/<path>.json[?auth=<token>]". path is the part under
    // the database root, e.g. "network_monitor/hosts/192_168_1_10".
    QString urlFor(const QString &path) const;

    // Fire-and-forget PUT/PATCH/POST/DELETE of a JSON body; the reply cleans
    // itself up. verb is "PUT", "POST" or "DELETE".
    void sendWrite(const QString &verb, const QString &path, const QByteArray &json);

    void startHeartbeat();
    void stopHeartbeat();

    QTimer *m_heartbeatTimer = nullptr;
    qint64 m_heartbeatSeq = 0;

    bool m_ready = false;
    QString m_rootPath;
    QString m_baseUrl;     // databaseUrl with any trailing '/' stripped
    QString m_authToken;   // optional ?auth= value
    FirebaseState m_state = FirebaseState::Disabled;
    QString m_lastError;

    QNetworkAccessManager *m_net = nullptr;
};

#endif // FIREBASEPUBLISHER_H
