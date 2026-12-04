/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>

class TestPointingOffset : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief A zero offset leaves the coordinate untouched */
        void testZeroOffset();

        /** @brief RA and DE offsets are applied in arcseconds */
        void testAppliedOffset();

        /** @brief The RA wrap at 0h/24h is handled */
        void testRARollOver();

        /** @brief Measuring the offset of an offsetted coordinate gives back the offset */
        void testMeasureRoundTrip();

        /** @brief The sign convention: the offset is mount axis minus solver axis */
        void testSignConvention();

        /** @brief A disabled offset leaves the solution untouched */
        void testApplyPointingOffsetDisabled();

        /** @brief Applying the measured offset lands the mount axis on the solver axis */
        void testApplyPointingOffsetEnabled();
};
