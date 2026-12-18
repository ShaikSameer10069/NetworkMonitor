#ifndef REMOTEAPISERVER_H
#define REMOTEAPISERVER_H

#include <QObject>
#include <QHash>
#include <QByteArray>
#include <QString>
#include <QStringList>

class MainWindow;
class QTcpServer;
class QTcpSocket;
class QUrlQuery;

// A minimal, read-only, GET-only HTTP server embedded directly in the app -
// this is what lets the companion phone dashboard (see /remote/ - shipped
// as Qt resources and served from here) "fetch from the computer" over the
// network. No Qt add-on module (e.g. Qt HTTP Server) is required, since
// this only needs QTcpServer/QTcpSocket from Qt Network, which the project
// already links.
//
// Design choices, and why:
//  - GET-only, and the only thing it ever reads from the app is the same
//    host list + live status the History/Reports tabs already read - there
//    is no route that can add, remove, or edit a host, or change any
//    setting, from the network. Whoever can reach this can only look.
//  - Every response is followed by "Connection: close" - one request per
//    TCP connection, no keep-alive/chunked-encoding to implement. The
//    dashboard just polls every few seconds, so this costs nothing
//    noticeable and keeps the parsing code small enough to be confident
//    about.
//  - "/api/status" requires a token (a random string generated on first
//    run, shown in the Remote Access tab) passed as ?token=... - the
//    static dashboard shell itself is not gated, only the actual
//    monitoring data. This is meant to keep out casual/opportunistic
//    access on a shared network, not to withstand a determined attacker -
//    treat the token like a Wi-Fi password, not a banking credential.
//  - Binds to all interfaces (not just localhost), since the whole point
//    is a phone reaching this over Wi-Fi/Tailscale/etc. Which addresses
//    that actually exposes is up to the machine's own network setup -
//    localIPv4Addresses() just reports what's there so the Remote Access
//    tab can show it.
class RemoteApiServer : public QObject
{
    Q_OBJECT

public:
    explicit RemoteApiServer(MainWindow *owner, QObject *parent = nullptr);

    bool isRunning() const;
    quint16 port() const;
    QString token() const;
    QString lastError() const;

    // Persisted via QSettings (same store theme.cpp already uses for
    // light/dark mode), so these survive an app restart.
    bool enabledSetting() const;
    void setEnabled(bool enabled);
    void setPort(quint16 newPort);
    void regenerateToken();

    // Best-effort list of this machine's non-loopback IPv4 addresses, for
    // the Remote Access tab to display (this naturally includes a
    // Tailscale-assigned address too, if Tailscale is installed and
    // running, since that just shows up as another network interface).
    static QStringList localIPv4Addresses();

signals:
    // Emitted whenever running-state, port, token, or lastError changes -
    // the Remote Access tab listens to this to keep itself in sync rather
    // than polling.
    void statusChanged();

private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();

private:
    MainWindow *owner;
    QTcpServer *server = nullptr;
    QHash<QTcpSocket *, QByteArray> buffers;

    quint16 m_port = 8787;
    QString m_token;
    QString m_lastError;

    void loadSettings();
    bool startServer();
    void stopServer();

    void handleRequest(QTcpSocket *socket, const QByteArray &requestHeaders);
    void sendResponse(QTcpSocket *socket, int statusCode, const QString &statusText,
                       const QByteArray &body, const QByteArray &contentType, bool noCache = false);
    void send404(QTcpSocket *socket);
    void send401(QTcpSocket *socket);
    bool checkToken(const QUrlQuery &query) const;

    QByteArray buildStatusJson() const;
    static QByteArray assetBytes(const QString &resourcePath);
    static QByteArray contentTypeFor(const QString &resourcePath);
};

#endif // REMOTEAPISERVER_H
