/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>

class TestMainWindowTabManager : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief Enabling the manager creates an empty tab container */
        void testEnableAddsNoTabsUntilToolsAreAdded();

        /** @brief Tools are added as tabs and reopening activates the existing tab */
        void testAddAndActivateTab();

        /** @brief Detaching a tab returns the tool to an independent window */
        void testDetachReturnsIndependentWindow();

        /** @brief Closing a closeable tab removes the tab and hides the tool */
        void testCloseTabHidesTool();

        /** @brief Top level tools are embedded as pages and restored when detached */
        void testEmbeddedToolsAreNotTopLevelWindows();

        /** @brief Disabling tab mode detaches every embedded tool */
        void testDisableDetachesAllTools();

        /** @brief A tool closed and connected again ends up with a single visible tab */
        void testReattachAfterClose();
};
