/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "fitsviewer/fitsviewer.h"

#include <QtTest>

#include <QTemporaryDir>

/**
 * The Live Stacker opened from the Capture tab has to read the frames the sequence is writing.
 * resolveStackDirectory() decides which directory that is: the one Capture asks for when it
 * exists, otherwise wherever the viewer was last looking.
 */
class TestLiveStackDirectory : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief An existing requested directory is used, resolved to an absolute path */
        void testRequestedDirectory();

        /** @brief A requested directory that is not there yet is ignored */
        void testMissingRequestedDirectory();

        /** @brief Without a requested directory the last opened file's directory is used */
        void testLastURLFallback_data();
        void testLastURLFallback();

        /** @brief With nothing to go on, the home directory is used */
        void testHomeFallback();
};

void TestLiveStackDirectory::initTestCase()
{
    KTEST_BEGIN();
}

void TestLiveStackDirectory::cleanupTestCase()
{
    KTEST_END();
}

void TestLiveStackDirectory::testRequestedDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QDir base(dir.path());
    QVERIFY(base.mkpath("frames"));

    // A relative request is resolved against the current directory.
    const QString previous = QDir::currentPath();
    QDir::setCurrent(dir.path());
    QCOMPARE(FITSViewer::resolveStackDirectory("frames", QUrl()), base.absolutePath() + "/frames");
    QDir::setCurrent(previous);

    QCOMPARE(FITSViewer::resolveStackDirectory(base.absolutePath() + "/frames", QUrl()),
             base.absolutePath() + "/frames");
}

void TestLiveStackDirectory::testMissingRequestedDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QDir base(dir.path());

    // The capture directory is only created when a sequence starts, so asking for a directory
    // that is not there yet must not break the stacker.
    const QString nowhere = base.absolutePath() + "/not_created_yet";

    QCOMPARE(FITSViewer::resolveStackDirectory(nowhere, QUrl(base.absolutePath())), base.absolutePath());
}

void TestLiveStackDirectory::testLastURLFallback_data()
{
    QTest::addColumn<QString>("kind");

    QTest::newRow("image file") << "file";
    QTest::newRow("directory") << "directory";
}

void TestLiveStackDirectory::testLastURLFallback()
{
    QFETCH(QString, kind);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QDir base(dir.path());
    QUrl lastURL;
    QString expected;

    if (kind == "file")
    {
        const QString file = base.absolutePath() + "/light_0001.fits";
        QFile f(file);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();

        lastURL = QUrl(file);
        expected = base.absolutePath();
    }
    else
    {
        QVERIFY(base.mkpath("frames"));

        lastURL = QUrl(base.absolutePath() + "/frames");
        expected = base.absolutePath() + "/frames";
    }

    QCOMPARE(FITSViewer::resolveStackDirectory(QString(), lastURL), expected);
}

void TestLiveStackDirectory::testHomeFallback()
{
    QCOMPARE(FITSViewer::resolveStackDirectory(QString(), QUrl()), QDir::homePath());
}

QTEST_GUILESS_MAIN(TestLiveStackDirectory)

#include "testlivestackdirectory.moc"
