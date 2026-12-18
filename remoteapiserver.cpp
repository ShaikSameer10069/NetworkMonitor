#include "remoteapiserver.h"
#include "mainwindow.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QSettings>
#include <QDateTime>
#include <QFile>

RemoteApiServer::RemoteApiServer(MainWindow *owner, QObject *parent)
    : QObject(parent)
    , owner(owner)
{
    loadSettings();

    if (m_token.isEmpty())
        regenerateToken();

    if (enabledSetting())
        startServer();
}

void RemoteApiServer::loadSettings()
{
    QSettings settings;
    m_port = quint16(settings.value("remote/port", 8787).toUInt());
    m_token = settings.value("remote/token").toString();
}

bool RemoteApiServer::enabledSetting() const
{
    QSettings settings;
    return settings.value("remote/enabled", false).toBool();
}

void RemoteApiServer::setEnabled(bool enabled)
{
    QSettings settings;
    settings.setValue("remote/enabled", enabled);

    if (enabled)
        startServer();
    else
        stopServer();

    emit statusChanged();
}

void RemoteApiServer::setPort(quint16 newPort)
{
    if (newPort == m_port)
        return;

    m_port = newPort;

    QSettings settings;
    settings.setValue("remote/port", m_port);

    if (isRunning())
    {
        stopServer();
        startServer();
    }

    emit statusChanged();
}

void RemoteApiServer::regenerateToken()
{
    static const QString chars = QStringLiteral(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789");

    QString newToken;
    newToken.reserve(24);
    for (int i = 0; i < 24; i++)
        newToken += chars.at(QRandomGenerator::global()->bounded(chars.length()));

    m_token = newToken;

    QSettings settings;
    settings.setValue("remote/token", m_token);

    emit statusChanged();
}

bool RemoteApiServer::isRunning() const
{
    return server != nullptr && server->isListening();
}

quint16 RemoteApiServer::port() const
{
    return m_port;
}

QString RemoteApiServer::token() const
{
    return m_token;
}

QString RemoteApiServer::lastError() const
{
    return m_lastError;
}

QStringList RemoteApiServer::localIPv4Addresses()
{
    QStringList result;
    const QList<QHostAddress> addresses = QNetworkInterface::allAddresses();
    for (const QHostAddress &addr : addresses)
    {
        if (addr.protocol() == QAbstractSocket::IPv4Protocol && !addr.isLoopback())
            result << addr.toString();
    }
    return result;
}

bool RemoteApiServer::startServer()
{
    if (server)
        return true; // already running

    m_lastError.clear();

    server = new QTcpServer(this);
    connect(server, &QTcpServer::newConnection, this, &RemoteApiServer::onNewConnection);

    if (!server->listen(QHostAddress::Any, m_port))
    {
        m_lastError = server->errorString();
        server->deleteLater();
        server = nullptr;
        emit statusChanged();
        return false;
    }

    emit statusChanged();
    return true;
}

void RemoteApiServer::stopServer()
{
    if (!server)
        return;

    for (auto it = buffers.constBegin(); it != buffers.constEnd(); ++it)
        it.key()->deleteLater();
    buffers.clear();

    server->close();
    server->deleteLater();
    server = nullptr;

    emit statusChanged();
}

void RemoteApiServer::onNewConnection()
{
    while (server && server->hasPendingConnections())
    {
        QTcpSocket *socket = server->nextPendingConnection();
        socket->setParent(this);
        buffers.insert(socket, QByteArray());

        connect(socket, &QTcpSocket::readyRead, this, &RemoteApiServer::onSocketReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &RemoteApiServer::onSocketDisconnected);
    }
}

void RemoteApiServer::onSocketReadyRead()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket || !buffers.contains(socket))
        return;

    QByteArray &buf = buffers[socket];
    buf += socket->readAll();

    // Defend against a runaway/garbage connection (e.g. a port scanner)
    // rather than letting its buffer grow without bound.
    if (buf.size() > 8192)
    {
        buffers.remove(socket);
        socket->disconnectFromHost();
        return;
    }

    const int headerEnd = buf.indexOf("\r\n\r\n");
    if (headerEnd < 0)
        return; // headers not fully received yet - wait for more data

    const QByteArray requestHeaders = buf.left(headerEnd);

    // This request is (about to be) handled - drop the buffer entry so
    // any further readyRead on this socket (there shouldn't be any, for a
    // bodyless GET, but just in case) is a no-op rather than re-processed.
    buffers.remove(socket);

    handleRequest(socket, requestHeaders);
}

void RemoteApiServer::onSocketDisconnected()
{
    QTcpSocket *socket = qobject_cast<QTcpSocket *>(sender());
    if (!socket)
        return;

    buffers.remove(socket);
    socket->deleteLater();
}

void RemoteApiServer::handleRequest(QTcpSocket *socket, const QByteArray &requestHeaders)
{
    const QList<QByteArray> lines = requestHeaders.split('\n');
    if (lines.isEmpty())
    {
        socket->disconnectFromHost();
        return;
    }

    // Request line looks like: "GET /api/status?token=abc123 HTTP/1.1"
    const QByteArray requestLine = lines.first().trimmed();
    const QList<QByteArray> parts = requestLine.split(' ');
    if (parts.size() < 2 || parts.at(0) != "GET")
    {
        sendResponse(socket, 405, "Method Not Allowed",
                     "Only GET is supported.", "text/plain; charset=utf-8");
        return;
    }

    const QUrl url = QUrl::fromEncoded("http://x" + parts.at(1));
    const QString path = url.path();

    QString resourcePath;
    if (path == "/" || path == "/index.html")
        resourcePath = ":/remote/index.html";
    else if (path == "/app.js")
        resourcePath = ":/remote/app.js";
    else if (path == "/manifest.json")
        resourcePath = ":/remote/manifest.json";
    else if (path == "/sw.js")
        resourcePath = ":/remote/sw.js";
    else if (path == "/icon-192.png")
        resourcePath = ":/remote/icon-192.png";
    else if (path == "/icon-512.png")
        resourcePath = ":/remote/icon-512.png";

    if (!resourcePath.isEmpty())
    {
        sendResponse(socket, 200, "OK", assetBytes(resourcePath), contentTypeFor(resourcePath));
        return;
    }

    if (path == QLatin1String("/api/status"))
    {
        const QUrlQuery query(url);
        if (!checkToken(query))
        {
            send401(socket);
            return;
        }
        sendResponse(socket, 200, "OK", buildStatusJson(), "application/json; charset=utf-8", true);
        return;
    }

    send404(socket);
}

bool RemoteApiServer::checkToken(const QUrlQuery &query) const
{
    if (m_token.isEmpty())
        return false;
    return query.queryItemValue("token", QUrl::FullyDecoded) == m_token;
}

void RemoteApiServer::sendResponse(QTcpSocket *socket, int statusCode, const QString &statusText,
                                    const QByteArray &body, const QByteArray &contentType, bool noCache)
{
    QByteArray response;
    response += "HTTP/1.1 " + QByteArray::number(statusCode) + " " + statusText.toUtf8() + "\r\n";
    response += "Content-Type: " + contentType + "\r\n";
    response += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    response += "Access-Control-Allow-Origin: *\r\n";
    if (noCache)
        response += "Cache-Control: no-store\r\n";
    response += "Connection: close\r\n";
    response += "\r\n";
    response += body;

    socket->write(response);
    socket->flush();
    socket->disconnectFromHost();
}

void RemoteApiServer::send404(QTcpSocket *socket)
{
    sendResponse(socket, 404, "Not Found", "Not found.", "text/plain; charset=utf-8");
}

void RemoteApiServer::send401(QTcpSocket *socket)
{
    sendResponse(socket, 401, "Unauthorized", "Missing or incorrect token.", "text/plain; charset=utf-8");
}

QByteArray RemoteApiServer::buildStatusJson() const
{
    QJsonArray hostsArray;
    const QList<HostEntry> entries = owner->getAllHostEntries();

    for (const HostEntry &e : entries)
    {
        const HostSnapshot snap = owner->getHostSnapshot(e.target);
        const QString group = e.group.trimmed().isEmpty() ? GROUP_OTHER : e.group;
        const QStringList segs = splitBranchPath(group);
        const QString topBranch = segs.isEmpty() ? GROUP_OTHER : segs.first();

        QJsonObject obj;
        obj["name"] = snap.found ? snap.name : e.name;
        obj["target"] = e.target;
        obj["type"] = snap.found ? snap.type : QString();
        obj["group"] = group;
        obj["branch"] = topBranch;
        obj["status"] = snap.found ? snap.status : QStringLiteral("Unknown");
        obj["lastChange"] = snap.found ? snap.lastChange : QStringLiteral("--");
        obj["responseTime"] = snap.found ? snap.responseTime : QStringLiteral("--");
        obj["uptime"] = snap.found ? snap.uptime : QStringLiteral("--");
        hostsArray.append(obj);
    }

    QJsonObject root;
    root["generatedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    root["hostCount"] = entries.size();
    root["hosts"] = hostsArray;

    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray RemoteApiServer::assetBytes(const QString &resourcePath)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    return file.readAll();
}

QByteArray RemoteApiServer::contentTypeFor(const QString &resourcePath)
{
    if (resourcePath.endsWith(".html"))
        return "text/html; charset=utf-8";
    if (resourcePath.endsWith(".js"))
        return "application/javascript; charset=utf-8";
    if (resourcePath.endsWith(".json"))
        return "application/manifest+json; charset=utf-8";
    if (resourcePath.endsWith(".png"))
        return "image/png";
    return "application/octet-stream";
}
