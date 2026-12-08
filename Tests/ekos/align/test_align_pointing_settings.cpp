/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "auxiliary/profileinfo.h"
#include "ekos/align/align.h"
#include "ekos/auxiliary/opticaltrainmanager.h"
#include "ekos/auxiliary/opticaltrainsettings.h"
#include "ekos/auxiliary/profilesettings.h"
#include "kstars.h"
#include "kstarsdata.h"
#include "Options.h"
#include "skyobjects/skypoint.h"

#include <QtTest>

#include <QJsonObject>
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

// Create an optical train with just a name — the same minimal shape the train editor uses.
void addTestTrain(const QString &name)
{
    QJsonObject train;
    train["name"] = name;
    Ekos::OpticalTrainManager::Instance()->addOpticalTrain(train);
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

        /** @brief Settings still debounced when the train changes are flushed to the train being left */
        void testPendingSettingsFlushedOnTrainSwitch();

        /** @brief A train that never measured an offset starts from zero instead of inheriting
         * another train's offset, and switching back restores its own */
        void testOffsetIsPerTrainOnSwitch();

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

void TestAlignPointingSettings::testPendingSettingsFlushedOnTrainSwitch()
{
    Ekos::Align align(m_Profile);
    // The train-switch handler writes the profile settings; production initializes them through
    // the Ekos manager, the test has to do it explicitly.
    Ekos::ProfileSettings::Instance()->setProfile(m_Profile);
    Ekos::OpticalTrainManager::Instance()->setProfile(m_Profile);
    addTestTrain("Flush A");
    addTestTrain("Flush B");

    // Load train A like the UI does once a train is selected: point the profile at it and let
    // the manager's updated() signal run the refresh.
    const uint32_t idA = Ekos::OpticalTrainManager::Instance()->id("Flush A");
    Ekos::ProfileSettings::Instance()->setOneSetting(Ekos::ProfileSettings::AlignOpticalTrain, idA);
    addTestTrain("Flush C");
    QCOMPARE(align.opticalTrainCombo->currentText(), QStringLiteral("Flush A"));

    // Measure, but do not settle: the write is debounced by half a second.
    align.setPointingOffset(30.0, -10.0);

    // Switch immediately, like a user who measures and then changes train: the pending value
    // must land in the train being left, not be lost or written to the wrong one.
    align.opticalTrainCombo->setCurrentText("Flush B");

    Ekos::OpticalTrainSettings::Instance()->setOpticalTrainID(idA);
    const QVariantMap stored =
        Ekos::OpticalTrainSettings::Instance()->getOneSetting(Ekos::OpticalTrainSettings::Align).toMap();
    QCOMPARE(stored.value("alignPointingOffsetRA").toDouble(), 30.0);
    QCOMPARE(stored.value("alignPointingOffsetDE").toDouble(), -10.0);
}

void TestAlignPointingSettings::testOffsetIsPerTrainOnSwitch()
{
    Ekos::Align align(m_Profile);
    Ekos::ProfileSettings::Instance()->setProfile(m_Profile);
    Ekos::OpticalTrainManager::Instance()->setProfile(m_Profile);
    addTestTrain("PerTrain A");
    addTestTrain("PerTrain B");

    align.opticalTrainCombo->setCurrentText("PerTrain A");
    align.setPointingOffset(120.5, -45.2);
    // Flush the debounced write so the assertion does not depend on the timer.
    align.settleSettings();

    // Train B never measured an offset: switching to it must show zeros, not the offset another
    // train measured (or a stale global value left behind by earlier tests).
    align.opticalTrainCombo->setCurrentText("PerTrain B");
    QCOMPARE(align.alignPointingOffsetRA->value(), 0.0);
    QCOMPARE(align.alignPointingOffsetDE->value(), 0.0);
    QVERIFY(!align.alignApplyPointingOffset->isChecked());

    // ... and switching back restores train A's measured offset.
    align.opticalTrainCombo->setCurrentText("PerTrain A");
    QCOMPARE(align.alignPointingOffsetRA->value(), 120.5);
    QCOMPARE(align.alignPointingOffsetDE->value(), -45.2);
    QVERIFY(align.alignApplyPointingOffset->isChecked());
}

QTEST_MAIN(TestAlignPointingSettings)

#include "test_align_pointing_settings.moc"
