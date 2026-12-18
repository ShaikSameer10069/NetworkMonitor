#include "monitorworker.h"

#include <QProcess>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QTcpSocket>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QTimer>
#include <QUrl>
#include <QElapsedTimer>

#if defined(Q_OS_WIN)
#include <windows.h>
#endif

MonitorWorker::MonitorWorker(const QString &target,
                              MonitorType type,
                              const QString &extra,
                              int timeoutMs)
    : m_target(target)
    , m_type(type)
    , m_extra(extra)
    , m_timeoutMs(timeoutMs)
{
    // The pool deletes this object automatically once run() returns.
    setAutoDelete(true);
}

void MonitorWorker::run()
{
    bool isUp = false;
    int responseTimeMs = -1;

    switch (m_type)
    {
    case MonitorType::TcpPort:
        isUp = runTcpPort(responseTimeMs);
        break;
    case MonitorType::Http:
        isUp = runHttp(responseTimeMs);
        break;
    case MonitorType::Ping:
    default:
        isUp = runPing(responseTimeMs);
        break;
    }

    emit checkResult(m_target, isUp, responseTimeMs);
}

bool MonitorWorker::runPing(int &responseTimeMs)
{
    QProcess process;

#if defined(Q_OS_WIN)
    QStringList args;
    args << "-n" << "1" << "-w" << QString::number(m_timeoutMs) << m_target;
    process.start("ping", args);
#else
    QStringList args;
    int timeoutSec = qMax(1, m_timeoutMs / 1000);
    args << "-c" << "1" << "-W" << QString::number(timeoutSec) << m_target;
    process.start("ping", args);
#endif

    // Bounded wait so a single unreachable host can never hang this worker
    // thread indefinitely (and it never touches the GUI thread at all).
    if (!process.waitForFinished(m_timeoutMs + 1500))
    {
        process.kill();
        process.waitForFinished(500);
        return false;
    }

    const QString output = QString::fromLocal8Bit(process.readAllStandardOutput());

    QRegularExpression ttlRe("ttl[=:]\\s*(\\d+)", QRegularExpression::CaseInsensitiveOption);
    if (!ttlRe.match(output).hasMatch())
        return false;

    QRegularExpression timeRe("time[=<]\\s*([\\d.]+)\\s*ms", QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch timeMatch = timeRe.match(output);

    responseTimeMs = timeMatch.hasMatch()
                          ? qRound(timeMatch.captured(1).toDouble())
                          : 0;

    return true;
}

bool MonitorWorker::runTcpPort(int &responseTimeMs)
{
    bool ok = false;
    int port = m_extra.trimmed().toInt(&ok);

    if (!ok || port <= 0 || port > 65535)
        return false;

    QTcpSocket socket;
    QElapsedTimer timer;
    timer.start();

    socket.connectToHost(m_target, static_cast<quint16>(port));

    if (!socket.waitForConnected(m_timeoutMs))
        return false;

    responseTimeMs = static_cast<int>(timer.elapsed());
    socket.disconnectFromHost();
    return true;
}

bool MonitorWorker::runHttp(int &responseTimeMs)
{
    QUrl url(m_target);

    if (url.scheme().isEmpty())
        url.setScheme("http");

    if (!url.isValid() || url.host().isEmpty())
        return false;

    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setTransferTimeout(m_timeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                          QNetworkRequest::NoLessSafeRedirectPolicy);

    QElapsedTimer timer;
    timer.start();

    QNetworkReply *reply = manager.get(request);

    QEventLoop loop;
    QTimer safetyTimer;
    safetyTimer.setSingleShot(true);

    QObject::connect(&safetyTimer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

    safetyTimer.start(m_timeoutMs + 500);
    loop.exec();

    bool finished = reply->isFinished();

    if (!finished)
    {
        reply->abort();
        reply->deleteLater();
        return false;
    }

    responseTimeMs = static_cast<int>(timer.elapsed());

    int httpStatus = reply
        ->attribute(QNetworkRequest::HttpStatusCodeAttribute)
        .toInt();

    bool up = (reply->error() == QNetworkReply::NoError) &&
              httpStatus > 0 && httpStatus < 500;

    reply->deleteLater();
    return up;
}
