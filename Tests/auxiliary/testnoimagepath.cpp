/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "auxiliary/ksutils.h"
#include "Options.h"

#include <QtTest>

#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

/**
 * The built-in "no image" placeholder can be replaced globally by a user-configured image
 * (Options::noImagePath()). resolveNoImagePath() decides what every display site uses: the
 * configured file when it is an existing readable regular file, otherwise the built-in
 * ":/images/noimage.png" resource. noImagePath() applies the same rule to the setting.
 */
class TestNoImagePath : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief An empty configuration keeps the built-in placeholder */
        void testEmptyConfiguration();

        /** @brief A readable image file is used, resolved to an absolute path */
        void testExistingFile();

        /** @brief A relative path to a readable file is resolved to an absolute path */
        void testRelativePath();

        /** @brief A missing file falls back to the built-in placeholder */
        void testMissingFile();

        /** @brief A directory falls back to the built-in placeholder */
        void testDirectory();

        /** @brief noImagePath() reads the Options::noImagePath() setting */
        void testOptionsSetting();
};

void TestNoImagePath::initTestCase()
{
    KTEST_BEGIN();
}

void TestNoImagePath::cleanupTestCase()
{
    KTEST_END();
}

void TestNoImagePath::testEmptyConfiguration()
{
    QCOMPARE(KSUtils::resolveNoImagePath(QString()), QStringLiteral(":/images/noimage.png"));
}

void TestNoImagePath::testExistingFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString placeholder = dir.filePath("placeholder.png");
    QFile file(placeholder);
    QVERIFY(file.open(QIODevice::WriteOnly));
    // The resolver only checks that the file exists and is readable, not its content.
    QVERIFY(file.write("placeholder") > 0);
    file.close();

    QCOMPARE(KSUtils::resolveNoImagePath(placeholder), QFileInfo(placeholder).absoluteFilePath());
}

void TestNoImagePath::testRelativePath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QFile file(dir.filePath("placeholder.png"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("placeholder") > 0);
    file.close();

    const QString savedCwd = QDir::currentPath();
    QVERIFY(QDir::setCurrent(dir.path()));
    // Resolve before restoring the cwd, so a failing compare cannot leak the change.
    const QString resolved = KSUtils::resolveNoImagePath("placeholder.png");
    QDir::setCurrent(savedCwd);

    QCOMPARE(resolved, QFileInfo(dir.filePath("placeholder.png")).absoluteFilePath());
}

void TestNoImagePath::testMissingFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QCOMPARE(KSUtils::resolveNoImagePath(dir.filePath("does-not-exist.png")), QStringLiteral(":/images/noimage.png"));
}

void TestNoImagePath::testDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QCOMPARE(KSUtils::resolveNoImagePath(dir.path()), QStringLiteral(":/images/noimage.png"));
}

void TestNoImagePath::testOptionsSetting()
{
    // An empty setting keeps the built-in placeholder.
    Options::setNoImagePath(QUrl());
    QCOMPARE(KSUtils::noImagePath(), QStringLiteral(":/images/noimage.png"));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString placeholder = dir.filePath("placeholder.png");
    QFile file(placeholder);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write("placeholder") > 0);
    file.close();

    // A configured, readable file is used.
    Options::setNoImagePath(QUrl::fromLocalFile(placeholder));
    QCOMPARE(KSUtils::noImagePath(), QFileInfo(placeholder).absoluteFilePath());

    // A configured file that is not there falls back to the built-in placeholder.
    Options::setNoImagePath(QUrl::fromLocalFile(dir.filePath("gone.png")));
    QCOMPARE(KSUtils::noImagePath(), QStringLiteral(":/images/noimage.png"));

    Options::setNoImagePath(QUrl());
}

QTEST_GUILESS_MAIN(TestNoImagePath)

#include "testnoimagepath.moc"