#ifndef MONITORWORKER_H
#define MONITORWORKER_H

#include <QObject>
#include <QRunnable>
#include <QString>
#include "monitortype.h"

// Runs a single check (Ping, TCP Port, or HTTP/HTTPS) in a background
// thread-pool thread so the GUI never blocks. Emits checkResult() which Qt
// automatically delivers back on the GUI thread (queued connection) because
// MainWindow lives there.
class MonitorWorker : public QObject, public QRunnable
{
    Q_OBJECT

public:
    // target: IP/hostname for Ping and TCP Port, full URL for Http.
    // extra:  port number (as text) for TCP Port, URL path is part of the
    //         target itself for Http, unused for Ping.
    explicit MonitorWorker(const QString &target,
                            MonitorType type,
                            const QString &extra,
                            int timeoutMs = 1000);

    void run() override;

signals:
    void checkResult(const QString &target, bool isUp, int responseTimeMs);

private:
    bool runPing(int &responseTimeMs);
    bool runTcpPort(int &responseTimeMs);
    bool runHttp(int &responseTimeMs);

    QString m_target;
    MonitorType m_type;
    QString m_extra;
    int m_timeoutMs;
};

#endif // MONITORWORKER_H
