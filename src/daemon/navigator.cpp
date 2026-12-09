// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "navigator.h"

Navigator::Navigator(QObject *parent)
    : QObject(parent)
{
}

int Navigator::indexOf(const QString &id) const
{
    for (int i = 0; i < m_profile.pages.size(); ++i)
        if (m_profile.pages[i].id == id)
            return i;
    return -1;
}

void Navigator::moveTo(const QString &id)
{
    if (id == m_current)
        return;
    m_current = id;
    Q_EMIT pageChanged(id);
}

void Navigator::setProfile(const DeckProfile &profile)
{
    m_profile = profile;
    if (indexOf(m_current) < 0) {
        m_stack.clear();
        moveTo(m_profile.start);
        return;
    }
    QStringList kept;
    for (const QString &id : std::as_const(m_stack))
        if (indexOf(id) >= 0)
            kept.append(id);
    m_stack = kept;
}

void Navigator::reset()
{
    m_stack.clear();
    moveTo(m_profile.start);
}

bool Navigator::restore(const QString &page, const QStringList &stack)
{
    const QString before = m_current;
    QStringList kept;
    QString target = m_profile.start;
    if (indexOf(page) >= 0) {
        target = page;
        for (const QString &id : stack)
            if (indexOf(id) >= 0)
                kept.append(id);
        if (kept.size() > MaxDepth)
            kept = kept.mid(kept.size() - MaxDepth); // keep the folders nearest to the page
    }
    m_stack = kept;
    moveTo(target);
    return m_current != before;
}

bool Navigator::handle(const NavAction &action)
{
    const QString before = m_current;
    const int at = indexOf(m_current);
    if (at < 0)
        return false;
    switch (action.op) {
    case NavAction::Next:
    case NavAction::Prev: {
        // The next page in that direction that is not a folder (folders are reached by a key). From inside a folder this is
        // the neighbouring normal page of the folder's place in the order.
        const int count = m_profile.pages.size();
        const int step = action.op == NavAction::Next ? 1 : -1;
        int to = at;
        for (int tried = 0; tried < count; ++tried) {
            to += step;
            if (m_profile.wrap)
                to = (to + count) % count;
            if (to < 0 || to >= count)
                break;
            if (!m_profile.pages[to].folder)
                break;
        }
        if (to >= 0 && to < count && to != at) { // the loop stopped on a normal page, or ran out of pages (or came round to this one)
            m_stack.clear();
            moveTo(m_profile.pages[to].id);
        }
        break;
    }
    case NavAction::Goto:
        if (indexOf(action.page) >= 0) {
            m_stack.clear();
            moveTo(action.page);
        }
        break;
    case NavAction::Folder:
        if (indexOf(action.page) >= 0 && action.page != m_current && m_stack.size() < MaxDepth) {
            m_stack.append(m_current);
            moveTo(action.page);
        }
        break;
    case NavAction::Back:
        if (!m_stack.isEmpty())
            moveTo(m_stack.takeLast());
        break;
    }
    return m_current != before;
}
