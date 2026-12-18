#ifndef MONITORTYPE_H
#define MONITORTYPE_H

#include <QString>

// The kind of check performed for a host - mirrors the "sensor types" you'd
// see in PRTG/Zabbix/Uptime Kuma, kept intentionally small and dependency
// -light (no SNMP/agents - just the checks a single desktop app can safely
// do against a target).
enum class MonitorType
{
    Ping = 0,
    TcpPort,
    Http
};

inline QString monitorTypeToString(MonitorType type)
{
    switch (type)
    {
    case MonitorType::TcpPort: return "TCP Port";
    case MonitorType::Http:    return "HTTP(S)";
    case MonitorType::Ping:
    default:                   return "Ping";
    }
}

inline MonitorType monitorTypeFromString(const QString &text)
{
    if (text.compare("TCP Port", Qt::CaseInsensitive) == 0)
        return MonitorType::TcpPort;
    if (text.compare("HTTP(S)", Qt::CaseInsensitive) == 0 ||
        text.compare("HTTP", Qt::CaseInsensitive) == 0)
        return MonitorType::Http;
    return MonitorType::Ping;
}

#endif // MONITORTYPE_H
