/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "ekos/capture/camera.h"
#include "ekos/capture/capturedeviceadaptor.h"
#include "ekos/capture/camerastate.h"
#include "ekos/capture/sequencejob.h"

#include <QtTest>

#include <QTemporaryDir>

/**
 * The Live Stacker button in the Capture tab stacks whatever the running sequence writes to
 * disk, so Camera::captureDirectory() has to report the directory of the job that is actually
 * active, not just the directory typed in the Capture tab.
 */
class TestCaptureDirectory : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief With no job running the configured capture directory is used */
        void testConfiguredDirectory();

        /** @brief The directory of the active job wins over the configured one */
        void testActiveJobDirectory();

        /** @brief A job without a local directory falls back to the configured one */
        void testJobWithoutLocalDirectory();
};

void TestCaptureDirectory::initTestCase()
{
    KTEST_BEGIN();
}

void TestCaptureDirectory::cleanupTestCase()
{
    KTEST_END();
}

void TestCaptureDirectory::testConfiguredDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/captures");

    QCOMPARE(camera.captureDirectory(), dir.path() + "/captures");
}

void TestCaptureDirectory::testActiveJobDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/configured");

    QSharedPointer<Ekos::SequenceJob> job(new Ekos::SequenceJob(camera.devices(), camera.state(),
                                          Ekos::SequenceJob::JOBTYPE_BATCH));
    job->setCoreProperty(Ekos::SequenceJob::SJ_LocalDirectory, QString(dir.path() + "/frames"));

    camera.state()->setActiveJob(job);

    QCOMPARE(camera.captureDirectory(), dir.path() + "/frames");
}

void TestCaptureDirectory::testJobWithoutLocalDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/configured");

    QSharedPointer<Ekos::SequenceJob> job(new Ekos::SequenceJob(camera.devices(), camera.state(),
                                          Ekos::SequenceJob::JOBTYPE_BATCH));

    camera.state()->setActiveJob(job);

    QCOMPARE(camera.captureDirectory(), dir.path() + "/configured");
}

QTEST_MAIN(TestCaptureDirectory)

#include "test_capturedirectory.moc"
