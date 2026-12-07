// SPDX-FileCopyrightText: 2026 Kulanzi contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
#include "uinputsender.h"

#include "action.h"

#include <QObject>
#include <QThread>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/uinput.h>
#include <sys/ioctl.h>
#include <unistd.h>

UInputSender::~UInputSender()
{
    if (m_fd >= 0) {
        ioctl(m_fd, UI_DEV_DESTROY);
        ::close(m_fd);
    }
}

bool UInputSender::available()
{
    if (m_fd >= 0) return true;
    if (m_tried) return false; // it failed once; the reason stays reported
    return open();
}

bool UInputSender::open()
{
    m_tried = true;
    m_fd = ::open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (m_fd < 0) {
        m_error = QObject::tr("Cannot open /dev/uinput: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    }
    auto fail = [this](const char *what) {
        m_error = QObject::tr("uinput setup failed (%1): %2").arg(QString::fromLatin1(what), QString::fromLocal8Bit(std::strerror(errno)));
        ::close(m_fd);
        m_fd = -1;
        return false;
    };
    if (ioctl(m_fd, UI_SET_EVBIT, EV_KEY) < 0) return fail("EV_KEY");
    // Only the keys and buttons we can ever send, and no auto-repeat: applications and the compositor repeat held keys.
    for (const QString &name : KeyNames::allNames())
        if (ioctl(m_fd, UI_SET_KEYBIT, KeyNames::codeFor(name)) < 0) return fail("key bit");
    for (int b : {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE})
        if (ioctl(m_fd, UI_SET_KEYBIT, b) < 0) return fail("button bit");
    if (ioctl(m_fd, UI_SET_EVBIT, EV_REL) < 0 || ioctl(m_fd, UI_SET_RELBIT, REL_WHEEL) < 0 || ioctl(m_fd, UI_SET_RELBIT, REL_HWHEEL) < 0) return fail("wheel");
    uinput_setup setup{};
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor = 0x1209;  // the "pid.codes" open-source test vendor id
    setup.id.product = 0x4b55; // "KU"
    std::strncpy(setup.name, "kulanzi virtual input", UINPUT_MAX_NAME_SIZE - 1);
    if (ioctl(m_fd, UI_DEV_SETUP, &setup) < 0) return fail("UI_DEV_SETUP");
    if (ioctl(m_fd, UI_DEV_CREATE) < 0) return fail("UI_DEV_CREATE");
    // The compositor opens a new device a moment after it appears; events sent before that are lost.
    QThread::msleep(200);
    m_error.clear();
    return true;
}

void UInputSender::send(int code, int value)
{
    if (!available()) return;
    input_event ev[2]{};
    ev[0].type = EV_KEY;
    ev[0].code = quint16(code);
    ev[0].value = value;
    ev[1].type = EV_SYN;
    ev[1].code = SYN_REPORT;
    ev[1].value = 0;
    if (::write(m_fd, ev, sizeof(ev)) < 0) m_error = QObject::tr("Cannot send input: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
}

void UInputSender::scroll(int horizontal, int vertical)
{
    if (!available()) return;
    input_event ev[3]{};
    int n = 0;
    if (vertical != 0) { ev[n].type = EV_REL; ev[n].code = REL_WHEEL; ev[n].value = vertical; ++n; }
    if (horizontal != 0) { ev[n].type = EV_REL; ev[n].code = REL_HWHEEL; ev[n].value = horizontal; ++n; }
    if (n == 0) return;
    ev[n].type = EV_SYN;
    ev[n].code = SYN_REPORT;
    ++n;
    if (::write(m_fd, ev, sizeof(input_event) * size_t(n)) < 0) m_error = QObject::tr("Cannot send input: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
}
