// SPDX-FileCopyrightText: 2026 KDeck contributors
// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL

#include "zipbuilder.h"
#include "zipreader.h"

#include <QtTest>

using ZipBuilder::File;

namespace {

QByteArray text(int n, char c = 'x') { return QByteArray(n, c); }

// A copy with exactly its own size allocated (concatenation leaves spare room, which hides reads past the end from a sanitizer).
QByteArray exact(const QByteArray &b) { return QByteArray(b.constData(), b.size()); }

QByteArray noise(int n)
{
    QByteArray b;
    quint32 s = 12345;
    for (int i = 0; i < n; ++i) {
        s = s * 1664525u + 1013904223u;
        b.append(char(s >> 24));
    }
    return b;
}

} // namespace

class TstZipReader : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void readsStoredAndDeflatedEntriesAndDirectories()
    {
        const QByteArray big = noise(5000) + text(20000);
        ZipReader z(ZipBuilder::build({{"dir/", {}, 0}, {"dir/a.txt", "hello", 0}, {"dir/b.bin", big, 8}, {"c.json", "{}", 8}}));
        QVERIFY2(z.ok(), qPrintable(z.error()));
        QCOMPARE(z.names(), (QStringList{"dir/", "dir/a.txt", "dir/b.bin", "c.json"}));
        QVERIFY(z.contains("dir/a.txt"));
        QVERIFY(!z.contains("dir/c"));
        QCOMPARE(z.size("dir/b.bin"), qint64(big.size()));
        QCOMPARE(z.size("nope"), qint64(-1));
        QString err;
        QCOMPARE(z.read("dir/a.txt", &err), QByteArray("hello"));
        QCOMPARE(z.read("dir/b.bin", &err), big);
        QCOMPARE(z.read("c.json", &err), QByteArray("{}"));
        QCOMPARE(z.read("dir/", &err), QByteArray()); // a directory is empty, and not an error
        QVERIFY(err.isEmpty());
    }
    void anEmptyArchiveIsValid()
    {
        ZipReader z(ZipBuilder::build({}));
        QVERIFY(z.ok());
        QVERIFY(z.names().isEmpty());
    }
    void aCommentAfterTheEndRecordIsFine()
    {
        ZipReader z(ZipBuilder::build({{"a", "1", 0}}, QByteArray(300, 'c')));
        QVERIFY2(z.ok(), qPrintable(z.error()));
        QCOMPARE(z.read("a"), QByteArray("1"));
    }
    void unknownNamesAreReportedNotCrashed()
    {
        ZipReader z(ZipBuilder::build({{"a", "1", 0}}));
        QString err;
        QCOMPARE(z.read("b", &err), QByteArray());
        QVERIFY(!err.isEmpty());
    }
    void thingsThatAreNotZipsAreRefused()
    {
        QVERIFY(!ZipReader(QByteArray()).ok());
        QVERIFY(!ZipReader(QByteArray("PK")).ok());
        QVERIFY(!ZipReader(text(1000)).ok());
        QVERIFY(!ZipReader(noise(5000)).ok());
        QVERIFY(!ZipReader(QByteArray("{\"a\":1}")).ok());
        QVERIFY(!ZipReader(QByteArray(100000, '\0')).ok());
    }
    void aTruncatedArchiveIsRefusedAtEveryLength()
    {
        const QByteArray full = ZipBuilder::build({{"a.txt", text(3000), 8}, {"b.txt", noise(3000), 8}});
        QVERIFY(ZipReader(full).ok());
        for (int cut = 0; cut < full.size() - 1; cut += 7) {
            ZipReader z(full.left(cut));
            QVERIFY2(!z.ok(), qPrintable(QString("cut at %1").arg(cut)));
            QVERIFY(z.names().isEmpty()); // nothing half-read is offered
        }
    }
    void aDamagedEntryIsRefusedWithoutHarmingTheOthers()
    {
        // wrong checksum, wrong declared size (both directions), wrong compressed size
        const QByteArray data = text(500, 'q');
        ZipReader z(ZipBuilder::build({{"crc", data, 8, quint32(1)},
                                       {"smaller", data, 8, std::nullopt, quint32(10)},
                                       {"larger", data, 8, std::nullopt, quint32(5000)},
                                       {"stored-lie", data, 0, std::nullopt, std::nullopt, quint32(499)},
                                       {"fine", data, 8}}));
        // a stored entry whose two sizes disagree is caught while reading the directory
        QVERIFY(!z.ok());
        ZipReader y(ZipBuilder::build({{"crc", data, 8, quint32(1)}, {"smaller", data, 8, std::nullopt, quint32(10)},
                                       {"larger", data, 8, std::nullopt, quint32(5000)}, {"fine", data, 8}}));
        QVERIFY2(y.ok(), qPrintable(y.error()));
        QString err;
        QCOMPARE(y.read("crc", &err), QByteArray());
        QVERIFY2(err.contains("checksum"), qPrintable(err));
        QCOMPARE(y.read("smaller", &err), QByteArray()); // the output buffer is too small for what the data really holds
        QVERIFY(!err.isEmpty());
        err.clear();
        QCOMPARE(y.read("larger", &err), QByteArray()); // the data ends before the declared size
        QVERIFY(!err.isEmpty());
        err.clear();
        QCOMPARE(y.read("fine", &err), data);
        QVERIFY(err.isEmpty());
    }
    void encryptionAndOtherMethodsAreRefused()
    {
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, std::nullopt, quint16(1)}})).ok());
        ZipReader z(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, quint16(12)}}));
        QVERIFY(!z.ok());
        QVERIFY(z.error().contains("compression"));
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, quint16(99)}})).ok());
    }
    void zip64MarkersAreRefused()
    {
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, quint32(0xFFFFFFFFu)}})).ok());
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, quint32(0xFFFFFFFFu)}})).ok());
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, std::nullopt, 0, quint32(0xFFFFFFFFu)}})).ok());
    }
    void anEntryThatPointsOutsideTheFileIsRefused()
    {
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, std::nullopt, 0, quint32(100000)}})).ok());
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, quint32(50000)}})).ok()); // data would run past the directory
    }
    void repeatedNamesAreRefused()
    {
        ZipReader z(ZipBuilder::build({{"a", "1", 0}, {"a", "2", 0}}));
        QVERIFY(!z.ok());
        QVERIFY(z.error().contains("twice"));
    }
    void tooManyEntriesAreRefused()
    {
        QList<File> files;
        for (int i = 0; i < 11; ++i)
            files.append({QString("f%1").arg(i), "x", 0});
        ZipReader::Limits l;
        l.maxEntries = 10;
        QVERIFY(!ZipReader(ZipBuilder::build(files), l).ok());
        files.removeLast();
        QVERIFY(ZipReader(ZipBuilder::build(files), l).ok()); // exactly the limit is fine
    }
    void aSmallFileThatExpandsHugelyIsNotUnpacked()
    {
        const QByteArray bomb(3 * 1024 * 1024, '\0'); // a few KB packed
        const QByteArray zip = ZipBuilder::build({{"bomb", bomb, 8}});
        QVERIFY(zip.size() < 20000);
        ZipReader::Limits l;
        l.maxEntrySize = 1024 * 1024;
        ZipReader z(zip, l);
        QVERIFY(z.ok());
        QString err;
        QCOMPARE(z.read("bomb", &err), QByteArray());
        QVERIFY2(err.contains("too large"), qPrintable(err));
        // and a lie about the size does not get more memory: the real data is longer than the declared size
        ZipReader liar(ZipBuilder::build({{"bomb", bomb, 8, std::nullopt, quint32(1000)}}), l);
        QVERIFY(liar.ok());
        QCOMPARE(liar.read("bomb", &err), QByteArray());
    }
    void theTotalOfEverythingReadIsBounded()
    {
        const QByteArray part = text(400000);
        ZipReader::Limits l;
        l.maxTotalSize = 1000000;
        ZipReader z(ZipBuilder::build({{"a", part, 8}, {"b", part, 8}, {"c", part, 8}}), l);
        QVERIFY(z.ok());
        QString err;
        QCOMPARE(z.read("a", &err).size(), 400000);
        QCOMPARE(z.read("b", &err).size(), 400000);
        QCOMPARE(z.read("c", &err), QByteArray()); // 1.2 MB in all
        QVERIFY2(err.contains("add up"), qPrintable(err));
        QCOMPARE(z.read("b"), QByteArray()); // reading again counts again, so there is no room left
    }
    // --- damage that the other checks would not catch on their own ------------------------------------------
    void junkLongerThanAnyCommentAfterTheEndIsRefused()
    {
        const QByteArray ok = ZipBuilder::build({{"a", "1", 0}});
        QVERIFY(!ZipReader(ok + QByteArray(70000, 'j')).ok());       // the end record is looked for only in the last 64 KB
    }
    void aZipInSeveralPartsIsRefused()
    {
        QByteArray z = ZipBuilder::build({{"a", "1", 0}});
        const int eocd = z.lastIndexOf(QByteArray("PK\x05\x06", 4));
        QVERIFY(ZipReader(z).ok());
        QByteArray thisDisk = z;
        thisDisk[eocd + 4] = 1;
        QVERIFY(!ZipReader(thisDisk).ok());
        QByteArray dirDisk = z;
        dirDisk[eocd + 6] = 1;
        QVERIFY(!ZipReader(dirDisk).ok());
    }
    void damagedSignaturesAreRefused()
    {
        const QByteArray z = ZipBuilder::build({{"a", "1", 0}, {"b", "2", 0}});
        QVERIFY(ZipReader(z).ok());
        const int firstCentral = z.indexOf(QByteArray("PK\x01\x02", 4));
        const int secondCentral = z.indexOf(QByteArray("PK\x01\x02", 4), firstCentral + 4);
        QByteArray bad = z;
        bad[firstCentral + 2] = 9;
        QVERIFY(!ZipReader(bad).ok());
        bad = z;
        bad[secondCentral + 3] = 9;
        QVERIFY(!ZipReader(bad).ok());
        bad = z;
        bad[2] = 9; // the first local header
        QVERIFY(!ZipReader(bad).ok());
        const int secondLocal = z.indexOf(QByteArray("PK\x03\x04", 4), 4);
        bad = z;
        bad[secondLocal + 1] = 9;
        QVERIFY(!ZipReader(bad).ok());
    }
    // A directory entry that starts within the last bytes of the file, so that reading all of its fields would run past
    // the end of the buffer, and one whose name length claims more than is there. The end record is made by hand.
    static QByteArray endRecord(quint16 entries, quint32 dirSize, quint32 dirOffset)
    {
        QByteArray r;
        ZipBuilder::put32(r, 0x06054b50);
        ZipBuilder::put16(r, 0);
        ZipBuilder::put16(r, 0);
        ZipBuilder::put16(r, entries);
        ZipBuilder::put16(r, entries);
        ZipBuilder::put32(r, dirSize);
        ZipBuilder::put32(r, dirOffset);
        ZipBuilder::put16(r, 0);
        return r;
    }
    void aDirectoryEntryAtTheEndOfTheFileIsRefusedWithoutReadingPastIt()
    {
        QByteArray shortEntry;
        shortEntry.append("PK\x01\x02", 4);
        shortEntry.append(QByteArray(6, '\0')); // 10 of the 46 bytes a directory entry needs
        QVERIFY(!ZipReader(exact(shortEntry + endRecord(1, 10, 0))).ok());

        QByteArray longName;
        longName.append("PK\x01\x02", 4);
        longName.append(QByteArray(24, '\0')); // the name length is at byte 28
        ZipBuilder::put16(longName, 60000);     // a name much longer than what is left of the file
        longName.append(QByteArray(46 - longName.size(), '\0'));
        QCOMPARE(longName.size(), 46);
        QVERIFY(!ZipReader(exact(longName + endRecord(1, 46, 0))).ok());
    }
    void aDeflatedEntryWhoseCompressedSizeRunsPastTheDirectoryIsRefused()
    {
        QVERIFY(!ZipReader(ZipBuilder::build({{"a", text(100), 8, std::nullopt, std::nullopt, quint32(50000)}})).ok());
    }
    void anEntryExactlyAtTheSizeLimitIsFineAndOneMoreIsNot()
    {
        ZipReader::Limits l;
        l.maxEntrySize = 1000;
        ZipReader z(ZipBuilder::build({{"at", text(1000), 8}, {"over", text(1001), 8}}), l);
        QVERIFY(z.ok());
        QString err;
        QCOMPARE(z.read("at", &err).size(), 1000);
        QCOMPARE(z.read("over", &err), QByteArray());
    }
    void aDeclaredSizeLargerThanTheDataIsRefusedEvenWhenTheChecksumMatchesThePadding()
    {
        const QByteArray data = text(500, 'q');
        const QByteArray padded = data + QByteArray(4500, '\0');
        ZipReader z(ZipBuilder::build({{"lie", data, 8, ZipBuilder::crc32Of(padded), quint32(5000)}}));
        QVERIFY(z.ok());
        QString err;
        QCOMPARE(z.read("lie", &err), QByteArray()); // the data ends long before the size it claims
        QVERIFY(!err.isEmpty());
    }
    // --- a prefix before the zip data -----------------------------------------------------------------------
    void textBeforeTheZipDataIsToleratedAndTheOffsetsAreRelativeToTheZip()
    {
        const QByteArray zip = ZipBuilder::build({{"a.txt", "hello", 0}, {"b.bin", text(5000), 8}});
        for (const QByteArray &prefix : {QByteArray("#Version: 2\n"), QByteArray(1, 'x'), QByteArray(5000, 'p'), QByteArray(1024 * 1024, 'q')}) {
            ZipReader z(prefix + zip);
            QVERIFY2(z.ok(), qPrintable(QString("prefix of %1 bytes: %2").arg(prefix.size()).arg(z.error())));
            QCOMPARE(z.read("a.txt"), QByteArray("hello"));
            QCOMPARE(z.read("b.bin"), text(5000));
        }
    }
    void aPrefixThatIsTooLongIsRefused()
    {
        const QByteArray zip = ZipBuilder::build({{"a.txt", "hello", 0}});
        QVERIFY(!ZipReader(QByteArray(1024 * 1024 + 1, 'p') + zip).ok());
    }
    void aDirectoryOffsetBeyondTheDirectoryIsRefused()
    {
        // offsets that claim the directory starts AFTER where it really is would be a negative prefix
        QByteArray z = ZipBuilder::build({{"a.txt", "hello", 0}});
        const int eocd = z.lastIndexOf(QByteArray("PK\x05\x06", 4));
        z[eocd + 16] = char(quint8(z[eocd + 16]) + 5);
        QVERIFY(!ZipReader(z).ok());
    }
    void entriesStillMustPointInsideTheZipWhenThereIsAPrefix()
    {
        const QByteArray zip = ZipBuilder::build({{"a", "x", 0, std::nullopt, std::nullopt, std::nullopt, std::nullopt, 0, quint32(100000)}});
        QVERIFY(!ZipReader(QByteArray("#Version: 2\n") + zip).ok());
    }

    void namesAreNeverInterpretedAsPaths()
    {
        ZipReader z(ZipBuilder::build({{"../../etc/passwd", "x", 0}, {"/abs/path", "y", 0}, {"a\\b", "z", 0}}));
        QVERIFY(z.ok()); // they are just keys: the caller decides what to look up
        QCOMPARE(z.read("../../etc/passwd"), QByteArray("x"));
        QCOMPARE(z.names().size(), 3);
    }
    void utf8NamesRoundTrip()
    {
        ZipReader z(ZipBuilder::build({{QString::fromUtf8("pasta/ação.txt"), "ok", 0}}));
        QVERIFY(z.ok());
        QCOMPARE(z.read(QString::fromUtf8("pasta/ação.txt")), QByteArray("ok"));
    }
};

QTEST_GUILESS_MAIN(TstZipReader)
#include "tst_zipreader.moc"
