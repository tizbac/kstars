/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>

class TestMountModelManualDome : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief The manual dome option starts off and the [Dome Aligned] button is disabled */
        void testDefaults();

        /** @brief A slew puts the point on hold, pressing [Dome Aligned] releases it */
        void testHoldAndRelease();

        /** @brief Clearing the option while a point is on hold releases it immediately */
        void testUncheckingReleasesHold();

        /** @brief Resetting the run drops the hold */
        void testResetDropsHold();

        /** @brief A stale [Dome Aligned] press with no run behind it clears the hold silently */
        void testDomeAlignedWithoutRunDoesNotLog();

        /** @brief The manual dome option is saved in the KStars configuration */
        void testOptionIsSaved();

        /** @brief The option and the hold state survive the settings round trip */
        void testSettingsRoundTrip();
};
