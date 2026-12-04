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

void TestMainWindowTabManager::testCloseTabHidesTool()
{
    MainWindowTabManager manager;
    manager.enable();

    QWidget skyMap;
    QWidget ekos;

    manager.addTab(&skyMap, "Sky Map", false, false);
    manager.addTab(&ekos, "Ekos", true, true);

    QVERIFY(manager.closeTab(&ekos));
    QVERIFY(!manager.hasTab(&ekos));
    QVERIFY(manager.tabWidget()->count() == 1);
    QVERIFY(ekos.parent() == nullptr);
    QVERIFY(!ekos.isVisible());
    QVERIFY(ekos.property("embeddedInMainWindow").toBool() == false);

    // The Sky Map page is not closeable.
    QVERIFY(!manager.closeTab(&skyMap));
}

void TestMainWindowTabManager::testEmbeddedToolsAreNotTopLevelWindows()
{
    MainWindowTabManager manager;
    manager.enable();

    // The INDI Control Panel, Ekos and the FITS Viewer are created as top level widgets.
    QWidget container;
    QWidget indiPanel(&container, Qt::Window);
    indiPanel.setWindowTitle("INDI Control Panel");

    manager.addTab(&indiPanel, "INDI Control Panel", true, true);

    // Embedded tools must become plain pages, otherwise Qt pops them out as separate windows.
    QVERIFY(!(indiPanel.windowFlags() & Qt::Window));
    QVERIFY(indiPanel.parent() != nullptr);

    // Detaching gives the tool back its own window.
    QVERIFY(manager.detachTab(&indiPanel));
    QVERIFY(indiPanel.windowFlags() & Qt::Window);
    QVERIFY(indiPanel.parent() == nullptr);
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

void TestMainWindowTabManager::testReattachAfterClose()
{
    MainWindowTabManager manager;
    manager.enable();
    // The main window is on screen in the real application; visibility of an embedded tool is
    // only meaningful once the tab container itself is shown.
    manager.tabWidget()->show();

    // The INDI Control Panel is created as a top level window, like the panel itself.
    QWidget indiPanel(nullptr, Qt::Window);
    indiPanel.setWindowTitle("INDI Control Panel");

    // A device connects: the panel becomes a tab of the main window.
    manager.addTab(&indiPanel, "INDI Control Panel", true, true);
    QVERIFY(manager.tabWidget()->count() == 1);
    QVERIFY(indiPanel.isVisible());

    // The user closes the tab, which hides the panel.
    QVERIFY(manager.closeTab(&indiPanel));
    QVERIFY(!manager.hasTab(&indiPanel));
    QVERIFY(!indiPanel.isVisible());

    // Another device connects later: the panel is embedded again, and only once.
    manager.addTab(&indiPanel, "INDI Control Panel", true, true);
    QVERIFY(manager.tabWidget()->count() == 1);
    QVERIFY(manager.hasTab(&indiPanel));
    QVERIFY(indiPanel.isVisible());
    QVERIFY(!(indiPanel.windowFlags() & Qt::Window));

    // Detaching and re-attaching works the same way.
    QVERIFY(manager.detachTab(&indiPanel));
    QVERIFY(indiPanel.parent() == nullptr);
    QVERIFY(indiPanel.windowFlags() & Qt::Window);

    manager.addTab(&indiPanel, "INDI Control Panel", true, true);
    QVERIFY(manager.tabWidget()->count() == 1);
    QVERIFY(!(indiPanel.windowFlags() & Qt::Window));
}

QTEST_MAIN(TestMainWindowTabManager)
