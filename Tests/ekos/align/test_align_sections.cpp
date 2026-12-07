/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "auxiliary/minimizewidget.h"
#include "auxiliary/profileinfo.h"
#include "ekos/align/align.h"
#include "kstars.h"
#include "kstarsdata.h"
#include "Options.h"

#include <QtTest>

/**
 * The plate solve panel's sections collapse independently (accordion style) and their state is
 * kept in the settings: the Align constructor wires each MinimizeWidget's minimized flag to an
 * Options entry, so a fresh module restores the saved states and toggling writes them back. By
 * default only the Solution Coordinates section starts expanded. The whole left panel lives in
 * a resizable scroll area so tall configurations stay reachable.
 */
class TestAlignSections : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief By default only the Solution Coordinates section starts expanded */
        void testDefaultSectionStates();

        /** @brief Collapsing or expanding a section writes its state to the settings */
        void testTogglePersistsToOptions();

        /** @brief A newly created Align module restores the saved section states */
        void testStateRestoredFromOptions();

        /** @brief The left panel is a resizable, frameless scroll area around its content */
        void testLeftPanelScrolls();

    private:
        QSharedPointer<ProfileInfo> m_Profile;
};

void TestAlignSections::initTestCase()
{
    KTEST_BEGIN();

    // The Align module needs the sky data and the action collection of the main window.
    QVERIFY(KStars::createInstance(false, false, "", true) != nullptr);
    QVERIFY(KStarsData::Instance() != nullptr);

    m_Profile.reset(new ProfileInfo(1, "Test Profile"));
}

void TestAlignSections::cleanupTestCase()
{
    KTEST_END();
}

void TestAlignSections::testDefaultSectionStates()
{
    // Fresh settings: the defaults collapse Telescope Coordinates, Plate Solve Capture Options
    // and Solver Mode, and keep Solution Coordinates expanded.
    QCOMPARE(Options::alignHideTelescopeCoordinates(), true);
    QCOMPARE(Options::alignHideSolutionCoordinates(), false);
    QCOMPARE(Options::alignHidePlateSolveOptions(), true);
    QCOMPARE(Options::alignHideSolverMode(), true);

    Ekos::Align align(m_Profile);

    QVERIFY(align.TelescopeCoordMinimizeWidget->isMinimized());
    QVERIFY(!align.SolutionCoordMinimizeWidget->isMinimized());
    QVERIFY(align.PlateSolveOptionsMinimizeWidget->isMinimized());
    QVERIFY(align.SolverModeMinimizeWidget->isMinimized());
}

void TestAlignSections::testTogglePersistsToOptions()
{
    Ekos::Align align(m_Profile);

    align.SolverModeMinimizeWidget->setMinimized(false);
    QCOMPARE(Options::alignHideSolverMode(), false);

    align.SolutionCoordMinimizeWidget->setMinimized(true);
    QCOMPARE(Options::alignHideSolutionCoordinates(), true);

    // Put the defaults back for the following tests.
    Options::setAlignHideSolverMode(true);
    Options::setAlignHideSolutionCoordinates(false);
}

void TestAlignSections::testStateRestoredFromOptions()
{
    Options::setAlignHideTelescopeCoordinates(false);
    Options::setAlignHideSolverMode(false);

    {
        Ekos::Align align(m_Profile);
        QVERIFY(!align.TelescopeCoordMinimizeWidget->isMinimized());
        QVERIFY(!align.SolverModeMinimizeWidget->isMinimized());
        QVERIFY(align.PlateSolveOptionsMinimizeWidget->isMinimized());
    }

    Options::setAlignHideTelescopeCoordinates(true);
    Options::setAlignHideSolverMode(true);
}

void TestAlignSections::testLeftPanelScrolls()
{
    Ekos::Align align(m_Profile);
    align.resize(1000, 700);
    align.show();
    // Let the first layout pass and the deferred splitter seeding run.
    QTest::qWait(50);

    QVERIFY(align.leftScrollArea != nullptr);
    QVERIFY(align.leftScrollArea->widgetResizable());
    QCOMPARE(align.leftScrollArea->frameShape(), QFrame::NoFrame);
    QCOMPARE(align.leftScrollArea->widget(), align.layoutWidget);

    // The splitter is seeded with the panel's natural width on first show — not with the
    // scroll area's tiny content-independent size hint, which would squeeze the panel.
    QVERIFY2(align.mainSplitter->sizes().value(0) >= 200,
             qPrintable(QString("left pane squeezed to %1").arg(align.mainSplitter->sizes().value(0))));
}

QTEST_MAIN(TestAlignSections)

#include "test_align_sections.moc"