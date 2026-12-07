// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "hidrawtransport.h"

#include "d200frame.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSocketNotifier>

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

namespace {
// USB (bus 0003), vendor 2207, product 0019
const QByteArray HidId("HID_ID=0003:00002207:00000019");
}

HidrawTransport::HidrawTransport(QObject *parent)
    : D200Transport(parent)
{
}

HidrawTransport::~HidrawTransport()
{
    close();
}

QStringList HidrawTransport::findDevices(const QString &sysClassHidraw, const QString &devDir)
{
    const QDir classDir(sysClassHidraw);
    QList<QPair<int, QString>> found;
    const QStringList names = classDir.entryList({QStringLiteral("hidraw*")}, QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &name : names) {
        bool ok = false;
        const int n = name.mid(6).toInt(&ok);
        if (!ok)
            continue;

        const QString hidDir = QFileInfo(classDir.filePath(name + QStringLiteral("/device"))).canonicalFilePath();
        if (hidDir.isEmpty())
            continue;

        QFile uevent(hidDir + QStringLiteral("/uevent"));
        if (!uevent.open(QIODevice::ReadOnly))
            continue;
        bool match = false;
        for (const QByteArray &line : uevent.readAll().split('\n')) {
            if (line.trimmed().toUpper() == HidId) {
                match = true;
                break;
            }
        }
        if (!match)
            continue;

        // Interface 0 is the control channel; interface 1 is the boot keyboard.
        QFile iface(QFileInfo(hidDir).dir().filePath(QStringLiteral("bInterfaceNumber")));
        if (!iface.open(QIODevice::ReadOnly) || iface.readAll().trimmed().toInt() != 0)
            continue;

        found.append({n, QDir(devDir).filePath(name)});
    }
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    QStringList out;
    for (const auto &p : found)
        out.append(p.second);
    return out;
}

bool HidrawTransport::open(const QString &path, QString *error)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (error)
            *error = QStringLiteral("%1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    if (!attach(fd)) {
        ::close(fd);
        if (error)
            *error = QStringLiteral("%1: could not attach").arg(path);
        return false;
    }
    return true;
}

bool HidrawTransport::attach(int fd)
{
    if (fd < 0)
        return false;
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0)
        return false;
    close();
    m_fd = fd;
    m_notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &HidrawTransport::onReadable);
    return true;
}

void HidrawTransport::close()
{
    if (m_notifier) {
        m_notifier->setEnabled(false);
        m_notifier->deleteLater();
        m_notifier = nullptr;
    }
    if (m_fd >= 0) {
        ::close(m_fd);
        m_fd = -1;
    }
}

bool HidrawTransport::writeReport(const QByteArray &report)
{
    if (m_fd < 0 || report.size() != D200::ReportSize)
        return false;
    for (int attempt = 0; attempt < 4; ++attempt) {
        const ssize_t n = ::write(m_fd, report.constData(), size_t(report.size()));
        if (n == report.size())
            return true;
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN) {
            pollfd p{m_fd, POLLOUT, 0};
            if (::poll(&p, 1, 500) > 0)
                continue;
            return false;
        }
        if (n < 0 && (errno == ENODEV || errno == EIO || errno == EPIPE || errno == ECONNRESET || errno == EBADF))
            deviceLost();
        return false;
    }
    return false;
}

void HidrawTransport::onReadable()
{
    char buf[4096];
    while (m_fd >= 0) {
        const ssize_t n = ::read(m_fd, buf, sizeof buf);
        if (n > 0) {
            Q_EMIT reportReceived(QByteArray(buf, int(n)));
            continue; // the handler may have closed us; the loop re-checks m_fd
        }
        if (n < 0 && errno == EINTR)
            continue;
        if (n < 0 && errno == EAGAIN)
            return;
        deviceLost(); // 0 = peer gone, or ENODEV / EIO
        return;
    }
}

void HidrawTransport::deviceLost()
{
    if (m_fd < 0)
        return;
    close();
    Q_EMIT closed();
}
