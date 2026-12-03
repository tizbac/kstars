/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QObject>
#include <QRect>
#include <QSharedPointer>
#include <QString>
#include <vector>

#include <opencv2/opencv.hpp>

class FITSData;

namespace Ekos
{

/**
 * @class BahtinovCollimator
 * @short Realtime Bahtinov mask focus error helper for the Ekos Focus module.
 *
 * The line detection and focus-error calculation follow the approach used by
 * SkyCal / Bahtinov-Collimator by Chris Dowd
 * (https://github.com/insertnamehere1/Bahtinov-Collimator): scan the ROI over
 * 180 line angles, find the three brightest diffraction lines, refine their
 * positions to subpixel accuracy, intersect the outer two lines, project that
 * intersection onto the middle line, and report the signed perpendicular
 * distance as the focus error.
 */
class BahtinovCollimator : public QObject
{
        Q_OBJECT

    public:
        struct Result
        {
            bool valid { false };
            double error { 0.0 };
            QString message;
            std::vector<double> angles;
            std::vector<double> offsets;
        };

        explicit BahtinovCollimator(QObject *parent = nullptr);

        Result analyze(const QSharedPointer<FITSData> &imageData, const QRect &roi);

        /** @brief Analyze a single-channel OpenCV image. Used by tests and by analyze(). */
        static Result analyzeMat(const cv::Mat &gray);

        /** @brief Compute the signed focus error from three detected line angles and offsets. */
        static Result focusError(const std::vector<double> &angles, const std::vector<double> &offsets, int width,
                                 int height);

    private:
        static int cvType(const int fitsType);
        static std::vector<int> detectLineAngles(const cv::Mat &gray, int lineCount);
        static void refineLine(const cv::Mat &gray, double angleRadians, double &offset, double &value);
        static double lineAngleDiff(double a, double b);
};

} // namespace Ekos
