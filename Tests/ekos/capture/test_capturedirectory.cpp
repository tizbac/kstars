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

        /** @brief The signature's target/type subdirectory wins over the job's base directory */
        void testActiveJobSignatureDirectory();

        /** @brief A signature subdirectory that does not exist yet is reported for creation */
        void testSignatureDirectoryNotYetCreated();

        /** @brief Placeholder patterns in the signature walk up to the closest real folder */
        void testSignatureDirectoryWithPatterns();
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

void TestCaptureDirectory::testActiveJobSignatureDirectory()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // The default placeholder format saves to <directory>/<target>/<type>/<filter>.
    QVERIFY(QDir().mkpath(dir.path() + "/base/M31/Light/LRGB"));

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/configured");

    QSharedPointer<Ekos::SequenceJob> job(new Ekos::SequenceJob(camera.devices(), camera.state(),
                                          Ekos::SequenceJob::JOBTYPE_BATCH));
    job->setCoreProperty(Ekos::SequenceJob::SJ_LocalDirectory, QString(dir.path() + "/base"));
    job->setCoreProperty(Ekos::SequenceJob::SJ_Signature,
                         QString(dir.path() + "/base/M31/Light/LRGB/Light_M31_Light_LRGB_123.fits"));

    camera.state()->setActiveJob(job);

    QCOMPARE(camera.captureDirectory(), dir.path() + "/base/M31/Light/LRGB");
}

void TestCaptureDirectory::testSignatureDirectoryNotYetCreated()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/configured");

    QSharedPointer<Ekos::SequenceJob> job(new Ekos::SequenceJob(camera.devices(), camera.state(),
                                          Ekos::SequenceJob::JOBTYPE_BATCH));
    job->setCoreProperty(Ekos::SequenceJob::SJ_LocalDirectory, QString(dir.path() + "/base"));
    job->setCoreProperty(Ekos::SequenceJob::SJ_Signature,
                         QString(dir.path() + "/base/M31/Light/LRGB/Light_M31_Light_LRGB_123.fits"));

    camera.state()->setActiveJob(job);

    // No frame has been saved yet, so the subdirectory does not exist. It is still the folder
    // the frames will land in, so it is reported — the caller creates it.
    QCOMPARE(camera.captureDirectory(), dir.path() + "/base/M31/Light/LRGB");
}

void TestCaptureDirectory::testSignatureDirectoryWithPatterns()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // A %D date subfolder leaves a digit pattern in the signature that never exists on disk.
    QVERIFY(QDir().mkpath(dir.path() + "/base/M31"));

    Ekos::Camera camera(0, false, nullptr);
    camera.fileDirectoryT->setText(dir.path() + "/configured");

    QSharedPointer<Ekos::SequenceJob> job(new Ekos::SequenceJob(camera.devices(), camera.state(),
                                          Ekos::SequenceJob::JOBTYPE_BATCH));
    job->setCoreProperty(Ekos::SequenceJob::SJ_LocalDirectory, QString(dir.path() + "/base"));
    job->setCoreProperty(Ekos::SequenceJob::SJ_Signature,
                         QString(dir.path() + "/base/M31/\\d\\d\\d\\d-\\d\\d-\\d\\T\\d\\d-\\d\\d-\\d\\d/Light_1.fits"));

    camera.state()->setActiveJob(job);

    // The pattern directory must not be reported (the caller would create it); the walk up
    // lands on the closest real folder instead.
    QCOMPARE(camera.captureDirectory(), dir.path() + "/base/M31");
}

QTEST_MAIN(TestCaptureDirectory)

#include "test_capturedirectory.moc"
