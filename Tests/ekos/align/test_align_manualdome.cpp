/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test_align_manualdome.h"
#include "../../testhelpers.h"

#include "auxiliary/profileinfo.h"
#include "ekos/align/align.h"
#include "ekos/auxiliary/opticaltrainmanager.h"
#include "ekos/auxiliary/profilesettings.h"
#include "kstars.h"
#include "kstarsdata.h"

#include <QtTest>

#include <QSignalSpy>

void TestAlignManualDome::initTestCase()
{
    KTEST_BEGIN();

    // The Align module needs the sky data and the action collection of the main window.
    QVERIFY(KStars::createInstance(false, false, "", true) != nullptr);
    QVERIFY(KStarsData::Instance() != nullptr);

    m_Profile.reset(new ProfileInfo(1, "Test Profile"));
    Ekos::ProfileSettings::Instance()->setProfile(m_Profile);
    Ekos::OpticalTrainManager::Instance()->setProfile(m_Profile);
}

void TestAlignManualDome::cleanupTestCase()
{
    KTEST_END();
}

void TestAlignManualDome::testResumeWithoutHold()
{
    Ekos::Align align(m_Profile);

    // Nothing slewed into a hold: a stray [Dome Aligned] press must not capture.
    QVERIFY(!align.resumeManualDomeCapture());
}

void TestAlignManualDome::testResumeStartsOneCapture()
{
    Ekos::Align align(m_Profile);

    align.holdCaptureForManualDome();

    // The first press releases the hold and starts the capture of the point (there is no camera
    // here, so the capture fails and reports a new status).
    QSignalSpy statusSpy(&align, &Ekos::Align::newStatus);
    QVERIFY(align.resumeManualDomeCapture());
    QTRY_VERIFY_WITH_TIMEOUT(statusSpy.count() > 0, 5000);
    statusSpy.clear();

    // A press that arrives after the capture started must not schedule a second capture.
    QVERIFY(!align.resumeManualDomeCapture());
    QVERIFY(!statusSpy.wait(500));
}

void TestAlignManualDome::testManualCaptureCancelsHold()
{
    Ekos::Align align(m_Profile);

    align.holdCaptureForManualDome();

    // Capture & Solve pressed in the Align tab while the point is held takes over the capture
    // and cancels the hold.
    align.captureAndSolve(true);

    QVERIFY(!align.resumeManualDomeCapture());
}

void TestAlignManualDome::testStopCancelsHold()
{
    Ekos::Align align(m_Profile);

    align.holdCaptureForManualDome();
    align.stop(Ekos::ALIGN_ABORTED);

    QVERIFY(!align.resumeManualDomeCapture());
}

QTEST_MAIN(TestAlignManualDome)