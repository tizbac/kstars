/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test_pointingoffset.h"
#include "../../testhelpers.h"

#include "ekos/align/align.h"
#include "skyobjects/skypoint.h"

#include <QtTest>

// A point in the sky, given as RA in hours and DE in degrees.
static SkyPoint makeCoord(double raHours, double decDegrees)
{
    return SkyPoint(raHours, decDegrees);
}

// Angular separation between two coordinates in arcseconds, on the great circle.
static double arcsecSeparation(const SkyPoint &a, const SkyPoint &b)
{
    double ra = a.ra().deltaAngle(b.ra()).Degrees() * 3600.0 * cos(b.dec().radians());
    double de = a.dec().deltaAngle(b.dec()).Degrees() * 3600.0;
    return sqrt(ra * ra + de * de);
}

void TestPointingOffset::initTestCase()
{
    KTEST_BEGIN();
}

void TestPointingOffset::cleanupTestCase()
{
    KTEST_END();
}

void TestPointingOffset::testZeroOffset()
{
    SkyPoint coord = makeCoord(12.5, 40.0);
    SkyPoint shifted = Ekos::Align::offsetCoordinate(coord, 0.0, 0.0);

    QVERIFY(qAbs(shifted.ra().Degrees() - coord.ra().Degrees()) < 1e-9);
    QVERIFY(qAbs(shifted.dec().Degrees() - coord.dec().Degrees()) < 1e-9);
}

void TestPointingOffset::testAppliedOffset()
{
    SkyPoint solution = makeCoord(3.25, 25.0);

    // 3600 arcsec = 1 degree of RA, 1800 arcsec = 0.5 degrees of DE.
    SkyPoint shifted = Ekos::Align::offsetCoordinate(solution, 3600.0, 1800.0);

    QVERIFY(qAbs(shifted.ra().Degrees() - (solution.ra().Degrees() + 1.0)) < 1e-9);
    QVERIFY(qAbs(shifted.dec().Degrees() - (solution.dec().Degrees() + 0.5)) < 1e-9);

    // The catalog coordinates are shifted by the same amount, so a J2000 mount gets the offset too.
    QVERIFY(qAbs(shifted.ra0().Degrees() - (solution.ra0().Degrees() + 1.0)) < 1e-9);
    QVERIFY(qAbs(shifted.dec0().Degrees() - (solution.dec0().Degrees() + 0.5)) < 1e-9);

    // A negative offset moves the other way.
    SkyPoint back = Ekos::Align::offsetCoordinate(shifted, -3600.0, -1800.0);
    QVERIFY(qAbs(back.ra().Degrees() - solution.ra().Degrees()) < 1e-9);
    QVERIFY(qAbs(back.dec().Degrees() - solution.dec().Degrees()) < 1e-9);
}

void TestPointingOffset::testRARollOver()
{
    SkyPoint solution = makeCoord(0.0, 10.0);

    // 3600 arcsec is one degree, i.e. 1/15 of an hour, so going backwards from RA 0h lands
    // just before 24h.
    SkyPoint shifted = Ekos::Align::offsetCoordinate(solution, -3600.0, 0.0);
    QVERIFY(qAbs(shifted.ra().Hours() - (24.0 - 1.0 / 15.0)) < 1e-6);

    // The RA coordinate differs by exactly one degree; the on-sky separation is that degree
    // times cos(dec), since the lines of RA converge at the poles.
    QVERIFY(qAbs(shifted.ra().deltaAngle(solution.ra()).Degrees() * 3600.0 + 3600.0) < 1e-6);
    QVERIFY(qAbs(arcsecSeparation(shifted, solution) - 3600.0 * cos(solution.dec().radians())) < 1e-6);

    // And measuring the offset of the shifted point recovers -3600 arcsec.
    double raArcsec, decArcsec;
    Ekos::Align::coordinateOffset(shifted, solution, raArcsec, decArcsec);
    QVERIFY(qAbs(raArcsec + 3600.0) < 1e-6);
    QVERIFY(qAbs(decArcsec) < 1e-6);
}

void TestPointingOffset::testMeasureRoundTrip()
{
    struct Case
    {
        double raHours;
        double dec;
        double raOffset;
        double decOffset;
    };

    const QList<Case> cases =
    {
        {12.5, 40.0, 0.0, 0.0},
        {12.5, 40.0, 120.5, -45.25},
        {0.1, -89.5, 3600.0, 3600.0},
        {23.99, 0.0, -7200.0, 1800.0},
        {6.0, 80.0, 1.0, -1.0},
    };

    for (const Case &c : cases)
    {
        SkyPoint solution = makeCoord(c.raHours, c.dec);
        SkyPoint mount = Ekos::Align::offsetCoordinate(solution, c.raOffset, c.decOffset);

        double raArcsec, decArcsec;
        Ekos::Align::coordinateOffset(mount, solution, raArcsec, decArcsec);

        QVERIFY2(qAbs(raArcsec - c.raOffset) < 1e-6,
                 QString("RA offset for %1h %2 deg: got %3, expected %4")
                 .arg(c.raHours).arg(c.dec).arg(raArcsec).arg(c.raOffset).toStdString().c_str());
        QVERIFY2(qAbs(decArcsec - c.decOffset) < 1e-6,
                 QString("DE offset for %1h %2 deg: got %3, expected %4")
                 .arg(c.raHours).arg(c.dec).arg(decArcsec).arg(c.decOffset).toStdString().c_str());

        // Re-applying the measured offset lands back on the mount position.
        SkyPoint rebuilt = Ekos::Align::offsetCoordinate(solution, raArcsec, decArcsec);
        QVERIFY(qAbs(arcsecSeparation(rebuilt, mount)) < 1e-3);
    }
}

void TestPointingOffset::testSignConvention()
{
    // The mount axis is 100 arcsec east and 50 arcsec north of the solver scope, which is the
    // solution reported by the plate solver. Syncing to solution + offset points the main
    // telescope where the solver was looking.
    SkyPoint solver = makeCoord(18.0, 60.0);
    SkyPoint mountAxis = Ekos::Align::offsetCoordinate(solver, 100.0, 50.0);

    double raArcsec, decArcsec;
    Ekos::Align::coordinateOffset(mountAxis, solver, raArcsec, decArcsec);
    QVERIFY(qAbs(raArcsec - 100.0) < 1e-6);
    QVERIFY(qAbs(decArcsec - 50.0) < 1e-6);

    // The reverse comparison gives the negative of it.
    Ekos::Align::coordinateOffset(solver, mountAxis, raArcsec, decArcsec);
    QVERIFY(qAbs(raArcsec + 100.0) < 1e-6);
    QVERIFY(qAbs(decArcsec + 50.0) < 1e-6);
}

void TestPointingOffset::testApplyPointingOffsetDisabled()
{
    SkyPoint solution = makeCoord(6.5, -12.0);

    // A stored offset must not move the mount while the option is switched off.
    SkyPoint unchanged = Ekos::Align::applyPointingOffset(solution, false, 3600.0, 3600.0);

    QVERIFY(qAbs(unchanged.ra().Degrees() - solution.ra().Degrees()) < 1e-9);
    QVERIFY(qAbs(unchanged.dec().Degrees() - solution.dec().Degrees()) < 1e-9);
    QVERIFY(qAbs(arcsecSeparation(unchanged, solution)) < 1e-9);
}

void TestPointingOffset::testApplyPointingOffsetEnabled()
{
    // The offset is measured as mount axis minus solver axis. Applying it to the solution
    // commands the mount axis to where the solver scope was looking.
    SkyPoint solver = makeCoord(18.0, 60.0);
    SkyPoint mountAxis = Ekos::Align::offsetCoordinate(solver, 100.0, 50.0);

    double raArcsec, decArcsec;
    Ekos::Align::coordinateOffset(mountAxis, solver, raArcsec, decArcsec);

    SkyPoint commanded = Ekos::Align::applyPointingOffset(solver, true, raArcsec, decArcsec);
    QVERIFY(qAbs(arcsecSeparation(commanded, mountAxis)) < 1e-6);

    // A zero offset is a no-op even when the option is on.
    SkyPoint same = Ekos::Align::applyPointingOffset(solver, true, 0.0, 0.0);
    QVERIFY(qAbs(arcsecSeparation(same, solver)) < 1e-9);
}

QTEST_GUILESS_MAIN(TestPointingOffset)
