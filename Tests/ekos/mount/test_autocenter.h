/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>

class TestAutoCenter : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief A GOTO is auto centered only when it is larger than the threshold */
        void testThreshold();

        /** @brief The separation is the great-circle distance, including the RA wrap */
        void testSeparation();

        /** @brief A mount that has not reported a position is never auto centered */
        void testInvalidPosition();
};
