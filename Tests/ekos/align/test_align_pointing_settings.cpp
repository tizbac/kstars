/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "auxiliary/profileinfo.h"
#include "ekos/align/align.h"
#include "ekos/auxiliary/opticaltrainsettings.h"
#include "kstars.h"
#include "kstarsdata.h"
#include "Options.h"
#include "skyobjects/skypoint.h"

#include <QtTest>

#include <QSignalSpy>

namespace
{
// Angular separation between two coordinates in arcseconds.
double arcsecSeparation(const SkyPoint &a, const SkyPoint &b)
{
    const double ra = a.ra().deltaAngle(b.ra()).Degrees() * 3600.0 * cos(b.dec().radians());
    const double de = a.dec().deltaAngle(b.dec()).Degrees() * 3600.0;
    return sqrt(ra * ra + de * de);
}
}

/**
 * The pointing offset of a plate solving scope that is not on the mount axis is measured
 * programmatically after a solve, so it has to be stored explicitly: syncSettings() keys off the
 * widget that emitted the signal and therefore cannot see a value set from code. The offset is
 * per optical train, so applying it has to read the widgets of the train in use rather than the
 * global option, which always holds the last train that was touched.
 */
class TestAlignPointingSettings : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief A measured offset reaches the settings of the optical train */
        void testMeasuredOffsetIsStored();

        /** @brief Loading the settings of a train restores its offset */
        void testOffsetRestoredFromTrainSettings();

        /** @brief An offset switched off for this train is not applied, even if the global
         * option says otherwise */
        void testDisabledOffsetIsNotApplied();

        /** @brief Re-measuring an offset replaces the previous one */
        void testOffsetOverwritten();

        /** @brief The measured offset is saved with the optical train and restored from it */
        void testOffsetSavedForOpticalTrain();

    private:
        QSharedPointer<ProfileInfo> m_Profile;
};

void TestAlignPointingSettings::initTestCase()
{
    KTEST_BEGIN();

    // The Align module needs the sky data and the action collection of the main window.
    QVERIFY(KStars::createInstance(false, false, "", true) != nullptr);
    QVERIFY(KStarsData::Instance() != nullptr);

    m_Profile.reset(new ProfileInfo(1, "Test Profile"));
}

void TestAlignPointingSettings::cleanupTestCase()
{
    KTEST_END();
}

void TestAlignPointingSettings::testMeasuredOffsetIsStored()
{
    Ekos::Align align(m_Profile);

    // The optical train settings are written once the debounce timer expires.
    QSignalSpy spy(&align, &Ekos::Align::settingsUpdated);

    align.setPointingOffset(120.5, -45.2);

    QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 3000);

    const QVariantMap settings = spy.takeFirst().at(0).toMap();

    QVERIFY(settings.contains("alignPointingOffsetRA"));
    QVERIFY(settings.contains("alignPointingOffsetDE"));
    QCOMPARE(settings.value("alignPointingOffsetRA").toDouble(), 120.5);
    QCOMPARE(settings.value("alignPointingOffsetDE").toDouble(), -45.2);
    QCOMPARE(settings.value("alignApplyPointingOffset").toBool(), true);

    // Measuring the offset again gives back the same numbers from the stored values.
    double raArcsec, decArcsec;
    Ekos::Align::coordinateOffset(Ekos::Align::offsetCoordinate(SkyPoint(18.0, 60.0), 120.5, -45.2),
                                  SkyPoint(18.0, 60.0), raArcsec, decArcsec);
    QCOMPARE(raArcsec, 120.5);
    QCOMPARE(decArcsec, -45.2);
}

void TestAlignPointingSettings::testOffsetRestoredFromTrainSettings()
{
    Ekos::Align align(m_Profile);

    const QVariantMap trainSettings =
    {
        {"alignApplyPointingOffset", true},
        {"alignPointingOffsetRA", 100.0},
        {"alignPointingOffsetDE", -50.0},
    };

    align.setAllSettings(trainSettings);

    SkyPoint solution(18.0, 60.0);
    SkyPoint commanded = align.applyPointingOffset(solution);

    // The mount axis is commanded 100 arcsec east and 50 arcsec north of the solver.
    QVERIFY(arcsecSeparation(commanded, solution) > 1.0);
    QCOMPARE(commanded.ra().Degrees(), solution.ra().Degrees() + 100.0 / 3600.0);
    QCOMPARE(commanded.dec().Degrees(), solution.dec().Degrees() - 50.0 / 3600.0);
}

void TestAlignPointingSettings::testDisabledOffsetIsNotApplied()
{
    Ekos::Align align(m_Profile);

    // A stale global flag from another optical train must not apply this train's offset.
    const QVariantMap trainSettings =
    {
        {"alignApplyPointingOffset", false},
        {"alignPointingOffsetRA", 1000.0},
        {"alignPointingOffsetDE", 1000.0},
    };

    align.setAllSettings(trainSettings);

    // The last train that was touched left the global option switched on with a large offset.
    Options::setAlignApplyPointingOffset(true);
    Options::setAlignPointingOffsetRA(1000.0);
    Options::setAlignPointingOffsetDE(1000.0);
    QVERIFY(Options::alignApplyPointingOffset());
    QVERIFY(!align.alignApplyPointingOffset->isChecked());

    SkyPoint solution(18.0, 60.0);
    SkyPoint unchanged = align.applyPointingOffset(solution);

    QCOMPARE(unchanged.ra().Degrees(), solution.ra().Degrees());
    QCOMPARE(unchanged.dec().Degrees(), solution.dec().Degrees());
    QCOMPARE(arcsecSeparation(unchanged, solution), 0.0);
}

void TestAlignPointingSettings::testOffsetOverwritten()
{
    Ekos::Align align(m_Profile);

    align.setPointingOffset(120.5, -45.2);
    align.setPointingOffset(-30.0, 12.7);

    QCOMPARE(align.alignPointingOffsetRA->value(), -30.0);
    QCOMPARE(align.alignPointingOffsetDE->value(), 12.7);
    QVERIFY(align.alignApplyPointingOffset->isChecked());

    const QVariantMap settings = align.getAllSettings();
    QCOMPARE(settings.value("alignPointingOffsetRA").toDouble(), -30.0);
    QCOMPARE(settings.value("alignPointingOffsetDE").toDouble(), 12.7);
}

void TestAlignPointingSettings::testOffsetSavedForOpticalTrain()
{
    Ekos::Align align(m_Profile);

    align.setPointingOffset(120.5, -45.2);
    // Flush the debounced write so the assertion does not depend on the timer.
    align.settleSettings();

    const QVariantMap stored = Ekos::OpticalTrainSettings::Instance()->getOneSetting(
                                   Ekos::OpticalTrainSettings::Align).toMap();

    // Before the offset was stored explicitly, syncSettings() had no sender and wrote it under
    // an empty key, so the train's settings never carried the measured values.
    QVERIFY(stored.contains("alignPointingOffsetRA"));
    QVERIFY(stored.contains("alignPointingOffsetDE"));
    QVERIFY(stored.contains("alignApplyPointingOffset"));
    QCOMPARE(stored.value("alignPointingOffsetRA").toDouble(), 120.5);
    QCOMPARE(stored.value("alignPointingOffsetDE").toDouble(), -45.2);
    QCOMPARE(stored.value("alignApplyPointingOffset").toBool(), true);

    // The widgets are blank, and loading the train's settings brings the offset back.
    align.alignPointingOffsetRA->setValue(0.0);
    align.alignPointingOffsetDE->setValue(0.0);
    align.alignApplyPointingOffset->setChecked(false);

    align.setAllSettings(stored);

    QCOMPARE(align.alignPointingOffsetRA->value(), 120.5);
    QCOMPARE(align.alignPointingOffsetDE->value(), -45.2);
    QVERIFY(align.alignApplyPointingOffset->isChecked());

    SkyPoint solution(18.0, 60.0);
    QVERIFY(arcsecSeparation(align.applyPointingOffset(solution), solution) > 1.0);
}

QTEST_MAIN(TestAlignPointingSettings)

#include "test_align_pointing_settings.moc"
