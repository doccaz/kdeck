// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include "deckstore.h"

#include <QObject>
#include <QStringList>

// Which page of the profile the deck is showing, and the folders it was opened from. This is runtime
// state only: it is never written to deck.json, so a key press does not cause a save.
//
//  next/prev  move through the page order and leave any folder; they stop at the ends, or go round when the profile has wrap
//  goto       jump to a page and forget the folders
//  folder     open a page, remembering the current one
//  back       return to the page a folder was opened from
class Navigator : public QObject
{
    Q_OBJECT
public:
    static constexpr int MaxDepth = 32; // folders opened inside folders; further ones are ignored

    explicit Navigator(QObject *parent = nullptr);

    // Keeps the current page (and the folders that still exist) when the new profile has it,
    // otherwise starts again from the profile's start page.
    void setProfile(const DeckProfile &profile);
    void reset(); // back to the start page, no folders

    QString current() const { return m_current; }
    QStringList stack() const { return m_stack; } // outermost first

    // Returns true when the current page changed.
    bool handle(const NavAction &action);

    // Puts the deck back on `page` with the folders it was opened from (outermost first), as stack() returned them earlier.
    // Pages that no longer exist are dropped; when `page` itself is gone the start page is shown with no folders, since they
    // led to it. Returns true when the current page changed.
    bool restore(const QString &page, const QStringList &stack);

Q_SIGNALS:
    void pageChanged(const QString &pageId);

private:
    void moveTo(const QString &id);
    int indexOf(const QString &id) const;

    DeckProfile m_profile;
    QString m_current;
    QStringList m_stack;
};
