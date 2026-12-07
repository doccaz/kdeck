// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200transport.h"

#include <QList>

// In-memory D200Transport for tests: records what the host writes and lets a
// test play the device's side.
class FakeD200 : public D200Transport
{
    Q_OBJECT
public:
    using D200Transport::D200Transport;

    bool isOpen() const override { return m_open; }
    bool writeReport(const QByteArray &report) override
    {
        if (!m_open || m_failWrites || report.size() != 1024)
            return false;
        written.append(report);
        return true;
    }

    // Device side.
    void inject(const QByteArray &report) { Q_EMIT reportReceived(report); }
    void unplug()
    {
        m_open = false;
        Q_EMIT closed();
    }
    void setFailWrites(bool f) { m_failWrites = f; }

    QList<QByteArray> written;

private:
    bool m_open = true;
    bool m_failWrites = false;
};
