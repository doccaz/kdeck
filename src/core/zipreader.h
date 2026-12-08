// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

// Reads a zip that somebody else made (a profile exported from another program), entirely in memory. The file is treated as
// hostile: nothing is ever written to disk or built into a path from an entry's name, only the central directory is trusted
// for sizes and every size is bounded, so a small file cannot expand into something that fills the memory.
//
// Accepted: stored and deflate entries, UTF-8 names. Refused: encryption, zip64, any other compression, entries that point
// outside the file, repeated names, and entries whose data does not match its CRC.
class ZipReader
{
public:
    struct Limits {
        int maxEntries = 4096;
        qint64 maxEntrySize = 32 * 1024 * 1024; // one entry, uncompressed
        qint64 maxTotalSize = 128 * 1024 * 1024; // everything read() has returned so far
    };

    explicit ZipReader(const QByteArray &zip);
    ZipReader(const QByteArray &zip, const Limits &limits);

    bool ok() const { return m_error.isEmpty(); }
    QString error() const { return m_error; }

    // Names as stored, in the order of the central directory, directories included (they end in '/').
    QStringList names() const { return m_order; }
    bool contains(const QString &name) const { return m_entries.contains(name); }
    // The uncompressed size the archive declares, or -1 for an unknown name.
    qint64 size(const QString &name) const;
    // The entry's contents, or an empty array with `error` filled in (unknown name, too big, damaged, over the total).
    QByteArray read(const QString &name, QString *error = nullptr);

private:
    struct Entry {
        quint16 method = 0;
        quint32 crc = 0;
        quint32 compressedSize = 0;
        quint32 size = 0;
        qint64 dataOffset = 0; // of the compressed bytes
    };
    bool parse();

    QByteArray m_zip;
    Limits m_limits;
    QString m_error;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    qint64 m_total = 0;
};
