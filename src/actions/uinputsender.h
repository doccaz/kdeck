// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#pragma once
#include "inputsender.h"

/// An InputSender backed by a virtual keyboard-and-mouse device made through /dev/uinput. It is created on first use, not
/// before: users who never configure an action never get the device. Needs write access to /dev/uinput (a udev rule when
/// packaged; an ACL on a development machine). Never used by the automated tests: it would type into live windows.
class UInputSender : public InputSender
{
public:
    UInputSender() = default;
    ~UInputSender() override;
    bool available() override;
    QString error() const override { return m_error; }
    void press(int code) override { send(code, 1); }
    void release(int code) override { send(code, 0); }
    void scroll(int horizontal, int vertical) override;

private:
    bool open();
    void send(int code, int value);
    int m_fd = -1;
    bool m_tried = false;
    QString m_error;
};
