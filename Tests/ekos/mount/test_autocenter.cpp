/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test_autocenter.h"
#include "../../testhelpers.h"

#include "ekos/mount/mount.h"
#include "skyobjects/skypoint.h"

#include <QtTest>

// RA in hours, DE in degrees.
static SkyPoint coord(double raHours, double decDegrees)
{
    return SkyPoint(raHours, decDegrees);
}

void TestAutoCenter::initTestCase()
{
    KTEST_BEGIN();
}

void TestAutoCenter::cleanupTestCase()
{
    KTEST_END();
}

void TestAutoCenter::testThreshold()
{
    const SkyPoint current = coord(10.0, 20.0);

    // 1 hour of RA at 20 degrees declination is 15 degrees * cos(20) = 14.1 degrees apart.
    const SkyPoint target = coord(11.0, 20.0);

    QVERIFY(Ekos::Mount::autoCenterRequired(current, target, 1.0));
    QVERIFY(Ekos::Mount::autoCenterRequired(current, target, 14.0));
    QVERIFY(!Ekos::Mount::autoCenterRequired(current, target, 15.0));

    // Exactly the threshold is not "over" it.
    const SkyPoint nearby = coord(10.0, 21.0);
    QVERIFY(Ekos::Mount::autoCenterRequired(current, nearby, 0.9));
    QVERIFY(!Ekos::Mount::autoCenterRequired(current, nearby, 1.0));

    // The same point is never auto centered.
    QVERIFY(!Ekos::Mount::autoCenterRequired(current, current, 0.1));
}

void TestAutoCenter::testSeparation()
{
    // RA wrap: 23.9h and 0.1h are 3 degrees apart, not 21 degrees.
    QVERIFY(Ekos::Mount::autoCenterRequired(coord(23.9, 0.0), coord(0.1, 0.0), 2.9));
    QVERIFY(!Ekos::Mount::autoCenterRequired(coord(23.9, 0.0), coord(0.1, 0.0), 3.1));

    // Declination only: 1 degree of DE is exactly one degree.
    QVERIFY(Ekos::Mount::autoCenterRequired(coord(5.0, 10.0), coord(5.0, 11.0), 0.99));
    QVERIFY(!Ekos::Mount::autoCenterRequired(coord(5.0, 10.0), coord(5.0, 11.0), 1.01));

    // Near the pole, an hour of RA is a small angular distance: 15 deg * cos(80 deg) = 2.6 deg.
    QVERIFY(!Ekos::Mount::autoCenterRequired(coord(0.0, 89.0), coord(1.0, 89.0), 1.0));
    QVERIFY(Ekos::Mount::autoCenterRequired(coord(0.0, 80.0), coord(1.0, 80.0), 2.5));
    QVERIFY(!Ekos::Mount::autoCenterRequired(coord(0.0, 80.0), coord(1.0, 80.0), 2.7));
}

void TestAutoCenter::testInvalidPosition()
{
    SkyPoint unknown;
    QVERIFY(!unknown.isValid());
    QVERIFY(!Ekos::Mount::autoCenterRequired(unknown, coord(12.0, 45.0), 1.0));
}

QTEST_GUILESS_MAIN(TestAutoCenter)
