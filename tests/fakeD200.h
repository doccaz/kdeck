// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "d200transport.h"

#include <QElapsedTimer>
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
        if (!m_clock.isValid())
            m_clock.start();
        written.append(report);
        writtenAt.append(m_clock.elapsed());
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
    // When each report in `written` was written (ms on this deck's own clock). A test may clear `written`: the entries that are left are the LAST ones
    // of this list (see DeckWorld::uploadTimes).
    QList<qint64> writtenAt;

private:
    bool m_open = true;
    QElapsedTimer m_clock;
    bool m_failWrites = false;
};
