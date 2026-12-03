/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test_mainwindowtabmanager.h"
#include "../testhelpers.h"

#include "mainwindowtabmanager.h"

#include <QtTest>

void TestMainWindowTabManager::initTestCase()
{
    KTEST_BEGIN();
}

void TestMainWindowTabManager::cleanupTestCase()
{
    KTEST_END();
}

void TestMainWindowTabManager::testEnableAddsNoTabsUntilToolsAreAdded()
{
    MainWindowTabManager manager;
    manager.enable();

    QVERIFY(manager.isEnabled());
    QVERIFY(manager.tabWidget() != nullptr);
    QVERIFY(manager.tabWidget()->count() == 0);
}

void TestMainWindowTabManager::testAddAndActivateTab()
{
    MainWindowTabManager manager;
    manager.enable();

    QWidget skyMap;
    QWidget ekos;
    ekos.setWindowTitle("Ekos");

    int skyIndex = manager.addTab(&skyMap, "Sky Map", false);
    int ekosIndex = manager.addTab(&ekos, "Ekos", true);

    QVERIFY(skyIndex == 0);
    QVERIFY(ekosIndex == 1);
    QVERIFY(manager.hasTab(&skyMap));
    QVERIFY(manager.hasTab(&ekos));
    QVERIFY(manager.tabWidget()->currentIndex() == ekosIndex);

    QVERIFY(manager.activateTab(&skyMap));
    QVERIFY(manager.tabWidget()->currentIndex() == skyIndex);

    // Adding the same tool again activates it instead of creating a second tab.
    manager.addTab(&ekos, "Ekos", true);
    QVERIFY(manager.tabWidget()->count() == 2);
    QVERIFY(manager.tabWidget()->currentIndex() == ekosIndex);
}

void TestMainWindowTabManager::testDetachReturnsIndependentWindow()
{
    MainWindowTabManager manager;
    manager.enable();

    QWidget skyMap;
    QWidget ekos;

    manager.addTab(&skyMap, "Sky Map", false);
    manager.addTab(&ekos, "Ekos", true);

    QVERIFY(manager.detachTab(&ekos));
    QVERIFY(!manager.hasTab(&ekos));
    QVERIFY(manager.tabWidget()->count() == 1);
    QVERIFY(ekos.parent() == nullptr);
    QVERIFY(ekos.property("embeddedInMainWindow").toBool() == false);

    // The Sky Map page is not detachable.
    QVERIFY(!manager.detachTab(&skyMap));
}

void TestMainWindowTabManager::testDisableDetachesAllTools()
{
    MainWindowTabManager manager;
    manager.enable();

    QWidget skyMap;
    QWidget ekos;
    QWidget indiPanel;

    manager.addTab(&skyMap, "Sky Map", false);
    manager.addTab(&ekos, "Ekos", true);
    manager.addTab(&indiPanel, "INDI Control Panel", true);

    manager.disable();

    QVERIFY(!manager.isEnabled());
    QVERIFY(skyMap.parent() == nullptr);
    QVERIFY(ekos.parent() == nullptr);
    QVERIFY(indiPanel.parent() == nullptr);
    QVERIFY(skyMap.property("embeddedInMainWindow").toBool() == false);
    QVERIFY(ekos.property("embeddedInMainWindow").toBool() == false);
    QVERIFY(indiPanel.property("embeddedInMainWindow").toBool() == false);
}

QTEST_MAIN(TestMainWindowTabManager)
