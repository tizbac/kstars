/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef KSTARS_NONSIDEREAL_RATES_H
#define KSTARS_NONSIDEREAL_RATES_H

#include <QPair>

namespace ISD
{
/**
 * @brief Pure computation of the custom tracking rates (TELESCOPE_TRACK_RATE) used for
 * non-sidereal targets such as comets, asteroids and planets.
 *
 * Kept free of INDI and KStars dependencies so it can be unit-tested in isolation; the
 * integration lives in ISD::Mount.
 */
namespace TrackRate
{
/// Sidereal tracking rate in arcseconds per SI second (360° over one sidereal day).
constexpr double SIDEREAL_ARCSEC_PER_SECOND = 360.0 * 3600.0 / 86164.0905;

/**
 * @brief Absolute equatorial tracking rates for an object moving between two
 * equatorial positions, in arcseconds per second.
 *
 * The RA rate includes the sidereal component — a stationary star yields
 * (SIDEREAL_ARCSEC_PER_SECOND, 0.0) — matching the INDI TELESCOPE_TRACK_RATE
 * contract; drivers convert to their own offset conventions (e.g. LX200 OnStep
 * subtracts the sidereal rate to obtain the OnStepX rate offsets).
 *
 * @param ra1Hours RA of the object at the first epoch, in hours (0..24)
 * @param dec1Deg Dec of the object at the first epoch, in degrees (-90..90)
 * @param ra2Hours RA of the object at the second epoch, in hours (0..24)
 * @param dec2Deg Dec of the object at the second epoch, in degrees (-90..90)
 * @param dtSeconds elapsed time between the two epochs; rates fall back to plain
 *        sidereal when it is not positive
 * @return the (RA rate, Dec rate) pair in arcseconds per second
 */
QPair<double, double> ratesFromMotion(double ra1Hours, double dec1Deg, double ra2Hours, double dec2Deg,
                                      double dtSeconds);
}
}

#endif // KSTARS_NONSIDEREAL_RATES_H