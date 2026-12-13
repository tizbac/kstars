/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "non_sidereal_rates.h"

namespace ISD
{
namespace TrackRate
{
QPair<double, double> ratesFromMotion(double ra1Hours, double dec1Deg, double ra2Hours, double dec2Deg,
                                      double dtSeconds)
{
    if (dtSeconds <= 0.0)
        return { SIDEREAL_ARCSEC_PER_SECOND, 0.0 };

    // Shortest-path RA difference in hours: RA wraps at 24 h.
    double dRaHours = ra2Hours - ra1Hours;
    if (dRaHours > 12.0)
        dRaHours -= 24.0;
    else if (dRaHours < -12.0)
        dRaHours += 24.0;

    const double dDecDeg = dec2Deg - dec1Deg;

    // One hour of RA is 54000 arcseconds of RA angle, one degree is 3600 arcseconds.
    // The RA axis additionally needs the sidereal rate on top of the object's own drift.
    const double raRate = SIDEREAL_ARCSEC_PER_SECOND + (dRaHours * 54000.0) / dtSeconds;
    const double decRate = (dDecDeg * 3600.0) / dtSeconds;
    return { raRate, decRate };
}
}
}