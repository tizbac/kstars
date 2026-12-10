/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QSharedPointer>

class ProfileInfo;

class TestAlignManualDome : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief Nothing is on hold, so there is nothing to resume */
        void testResumeWithoutHold();

        /** @brief A hold resumes once; a second press while the capture runs must not start another */
        void testResumeStartsOneCapture();

        /** @brief A capture asked for in the Align tab cancels the hold */
        void testManualCaptureCancelsHold();

        /** @brief Stopping the alignment cancels the hold */
        void testStopCancelsHold();

    private:
        QSharedPointer<ProfileInfo> m_Profile;
};