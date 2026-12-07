// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include <QString>
#include <QtGlobal>

/// Where actions become input events. The real one writes to uinput; tests use a fake that records what it was asked.
/// \a code is a Linux evdev code: a KEY_* for keys, a BTN_* for mouse buttons.
class InputSender
{
public:
    virtual ~InputSender() = default;
    /// Can events be sent right now? (The real sender opens its device lazily and reports why it cannot.)
    virtual bool available() = 0;
    virtual QString error() const = 0;
    virtual void press(int code) = 0;
    virtual void release(int code) = 0;
    /// Wheel notches: positive \a vertical scrolls up, positive \a horizontal scrolls right. Senders without a wheel ignore it.
    virtual void scroll(int horizontal, int vertical) { Q_UNUSED(horizontal) Q_UNUSED(vertical) }
};
