/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "non_sidereal_rates.h"

#include <QtTest>

/**
 * ISD::TrackRate::ratesFromMotion() turns two equatorial epochs into the absolute
 * TELESCOPE_TRACK_RATE pair (arcsec/s): the sidereal rate plus the object's RA-angle
 * drift on RA, and the object's Dec motion on Dec. These tests pin the conversion, the
 * 24 h RA wrap handling and the fallback for non-positive dt.
 */
class TestNonSiderealRates : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        /** @brief A stationary star yields plain sidereal tracking */
        void testStarIsSidereal();

        /** @brief An eastward RA drift adds to the sidereal rate */
        void testEastwardDrift();

        /** @brief The RA difference takes the short way across the 24 h wrap */
        void testRaWrap();

        /** @brief Dec motion is reported as-is, north positive */
        void testDecMotion();

        /** @brief The same displacement over a shorter interval gives a higher rate */
        void testDtScaling();

        /** @brief A non-positive interval falls back to sidereal */
        void testNonPositiveDt();

    private:
        static constexpr double SIDEREAL = ISD::TrackRate::SIDEREAL_ARCSEC_PER_SECOND;

        static void checkRates(const QPair<double, double> &rates, double ra, double dec)
        {
            QVERIFY2(qAbs(rates.first - ra) < 1e-9, qPrintable(QStringLiteral("RA rate %1, expected %2")
                     .arg(rates.first)
                     .arg(ra)));
            QVERIFY2(qAbs(rates.second - dec) < 1e-9, qPrintable(QStringLiteral("Dec rate %1, expected %2")
                     .arg(rates.second)
                     .arg(dec)));
        }
};

void TestNonSiderealRates::testStarIsSidereal()
{
    checkRates(ISD::TrackRate::ratesFromMotion(12.0, 45.0, 12.0, 45.0, 60.0), SIDEREAL, 0.0);
}

void TestNonSiderealRates::testEastwardDrift()
{
    // 60 arcseconds of RA angle per minute: one hour of RA is 54000 arcseconds.
    const double ra2 = 12.0 + 60.0 / 54000.0;
    checkRates(ISD::TrackRate::ratesFromMotion(12.0, 45.0, ra2, 45.0, 60.0), SIDEREAL + 1.0, 0.0);
}

void TestNonSiderealRates::testRaWrap()
{
    // 23.99 h -> 0.01 h is +0.02 h forward, not -23.98 h backward.
    checkRates(ISD::TrackRate::ratesFromMotion(23.99, 0.0, 0.01, 0.0, 60.0), SIDEREAL + 18.0, 0.0);
    checkRates(ISD::TrackRate::ratesFromMotion(0.01, 0.0, 23.99, 0.0, 60.0), SIDEREAL - 18.0, 0.0);
}

void TestNonSiderealRates::testDecMotion()
{
    // 30 arcseconds of Dec per 30 s = 1 arcsec/s north.
    const double dec2 = 10.0 + 30.0 / 3600.0;
    checkRates(ISD::TrackRate::ratesFromMotion(5.0, 10.0, 5.0, dec2, 30.0), SIDEREAL, 1.0);
}

void TestNonSiderealRates::testDtScaling()
{
    const double ra2 = 12.0 + 0.02;
    const auto slow = ISD::TrackRate::ratesFromMotion(12.0, 0.0, ra2, 0.0, 60.0);
    const auto fast = ISD::TrackRate::ratesFromMotion(12.0, 0.0, ra2, 0.0, 30.0);
    const double driftSlow = slow.first - SIDEREAL;
    const double driftFast = fast.first - SIDEREAL;
    QVERIFY2(qAbs(driftFast - 2.0 * driftSlow) < 1e-9,
             qPrintable(QStringLiteral("drift %1 vs %2").arg(driftFast).arg(driftSlow)));
}

void TestNonSiderealRates::testNonPositiveDt()
{
    checkRates(ISD::TrackRate::ratesFromMotion(1.0, 1.0, 2.0, 2.0, 0.0), SIDEREAL, 0.0);
    checkRates(ISD::TrackRate::ratesFromMotion(1.0, 1.0, 2.0, 2.0, -5.0), SIDEREAL, 0.0);
}

QTEST_GUILESS_MAIN(TestNonSiderealRates)

#include "test_indinonsiderealrates.moc"