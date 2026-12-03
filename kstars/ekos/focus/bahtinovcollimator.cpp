/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "bahtinovcollimator.h"

#include "fitsviewer/fitsdata.h"

#include <KLocalizedString>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

#include <fitsio.h>

namespace Ekos
{

static const double PI = std::acos(-1.0);

BahtinovCollimator::BahtinovCollimator(QObject *parent) : QObject(parent)
{
}

int BahtinovCollimator::cvType(const int fitsType)
{
    switch (fitsType)
    {
        case TBYTE:
            return CV_8U;
        case TSHORT:
            return CV_16S;
        case TUSHORT:
            return CV_16U;
        case TLONG:
            return CV_32S;
        case TFLOAT:
            return CV_32F;
        case TLONGLONG:
            return CV_64F;
        case TDOUBLE:
            return CV_64F;
        default:
            return -1;
    }
}

double BahtinovCollimator::lineAngleDiff(double a, double b)
{
    double diff = std::fabs(a - b);

    while (diff >= PI)
        diff -= PI;

    return std::min(diff, PI - diff);
}

BahtinovCollimator::Result BahtinovCollimator::analyze(const QSharedPointer<FITSData> &imageData, const QRect &roi)
{
    Result result;

    if (imageData.isNull())
    {
        result.message = i18n("No focus image is available.");
        return result;
    }

    auto stats = imageData->getStatistics();
    int baseType = cvType(stats.dataType);

    if (baseType < 0)
    {
        result.message = i18n("The focus image data type is not supported by the Bahtinov Collimator.");
        return result;
    }

    int channels = std::max(1, static_cast<int>(stats.channels));
    cv::Mat img(stats.height, stats.width, CV_MAKETYPE(baseType, channels),
                const_cast<void *>(reinterpret_cast<const void *>(imageData->getImageBuffer())),
                static_cast<size_t>(stats.width) * stats.bytesPerPixel);

    if (img.empty())
    {
        result.message = i18n("The focus image is empty.");
        return result;
    }

    if (channels != 1)
        cv::cvtColor(img, img, cv::COLOR_BGR2GRAY);

    if (roi.isValid() && roi.width() > 0 && roi.height() > 0)
    {
        int x = std::max(0, roi.x());
        int y = std::max(0, roi.y());
        int w = std::min(roi.width(), stats.width - x);
        int h = std::min(roi.height(), stats.height - y);

        if (w > 0 && h > 0)
            img = img(cv::Rect(x, y, w, h));
    }

    return analyzeMat(img);
}

BahtinovCollimator::Result BahtinovCollimator::analyzeMat(const cv::Mat &gray)
{
    Result result;

    if (gray.empty() || gray.cols < 32 || gray.rows < 32)
    {
        result.message = i18n("The selected region is too small for Bahtinov line detection.");
        return result;
    }

    cv::Mat work;
    gray.convertTo(work, CV_32F);

    double maxVal = 0.0;
    cv::minMaxIdx(work, nullptr, &maxVal);

    if (maxVal <= 0.0)
    {
        result.message = i18n("The selected region is empty.");
        return result;
    }

    cv::Mat star(work.size(), CV_32F);
    const double scale = 1.0 / maxVal;

    for (int y = 0; y < work.rows; ++y)
    {
        const float *row = work.ptr<float>(y);
        float *outRow = star.ptr<float>(y);

        for (int x = 0; x < work.cols; ++x)
        {
            double v = row[x] * scale;

            if (v < 0.0)
                v = 0.0;

            outRow[x] = static_cast<float>(std::sqrt(v));
        }
    }

    std::vector<int> angleDegrees = detectLineAngles(star, 3);

    if (angleDegrees.size() < 3)
    {
        result.message = i18n("No Bahtinov diffraction lines were detected in the selected region.");
        return result;
    }

    std::vector<double> angles;
    std::vector<double> offsets;

    for (int angle : angleDegrees)
    {
        double rad = angle * PI / 180.0;
        double offset = 0.0;
        double value = 0.0;

        refineLine(star, rad, offset, value);

        if (value <= 0.0)
            continue;

        angles.push_back(rad);
        offsets.push_back(offset);
    }

    if (angles.size() < 3)
    {
        result.message = i18n("No Bahtinov diffraction lines were detected in the selected region.");
        return result;
    }

    int middle = -1;

    for (int i = 0; i < 3; ++i)
    {
        int j = (i + 1) % 3;
        int k = (i + 2) % 3;

        double dij = lineAngleDiff(angles[i], angles[j]);
        double dik = lineAngleDiff(angles[i], angles[k]);
        double djk = lineAngleDiff(angles[j], angles[k]);

        if (std::fabs(dij + dik - djk) < 5.0 * PI / 180.0)
        {
            middle = i;
            break;
        }
    }

    if (middle < 0)
    {
        result.message = i18n("The detected lines do not look like a Bahtinov pattern.");
        result.angles = angles;
        result.offsets = offsets;
        return result;
    }

    std::vector<int> outer;

    for (int i = 0; i < 3; ++i)
    {
        if (i != middle)
            outer.push_back(i);
    }

    const double outerDiff = lineAngleDiff(angles[outer[0]], angles[outer[1]]);
    const double leftDiff = lineAngleDiff(angles[outer[0]], angles[middle]);
    const double rightDiff = lineAngleDiff(angles[middle], angles[outer[1]]);

    const double outerMin = 20.0 * PI / 180.0;
    const double outerMax = 70.0 * PI / 180.0;
    const double sideMin = 10.0 * PI / 180.0;
    const double sideMax = 35.0 * PI / 180.0;

    if (outerDiff < outerMin || outerDiff > outerMax || leftDiff < sideMin || leftDiff > sideMax ||
            rightDiff < sideMin || rightDiff > sideMax || std::fabs(leftDiff - rightDiff) > 6.0 * PI / 180.0)
    {
        result.message = i18n("The detected lines do not look like a Bahtinov pattern.");
        result.angles = {angles[outer[0]], angles[middle], angles[outer[1]]};
        result.offsets = {offsets[outer[0]], offsets[middle], offsets[outer[1]]};
        return result;
    }

    return focusError({angles[outer[0]], angles[middle], angles[outer[1]]},
    {offsets[outer[0]], offsets[middle], offsets[outer[1]]}, gray.cols, gray.rows);
}

std::vector<int> BahtinovCollimator::detectLineAngles(const cv::Mat &gray, int lineCount)
{
    const int w = gray.cols;
    const int h = gray.rows;

    const double cx = (w - 1) / 2.0;
    const double cy = (h - 1) / 2.0;

    const int maxOffset = std::max(8, std::min(w, h) / 2);
    const int histSize = 2 * maxOffset + 1;

    std::vector<double> bestValue(180, -1.0);
    std::vector<double> hist(histSize, 0.0);

    for (int angle = 0; angle < 180; ++angle)
    {
        const double rad = angle * PI / 180.0;
        const double s = std::sin(rad);
        const double c = std::cos(rad);

        std::fill(hist.begin(), hist.end(), 0.0);

        for (int y = 0; y < h; ++y)
        {
            const float *row = gray.ptr<float>(y);

            for (int x = 0; x < w; ++x)
            {
                const double projection = -s * (x - cx) + c * (y - cy);
                const int bin = static_cast<int>(std::floor(projection + maxOffset + 0.5));

                if (bin >= 0 && bin < histSize)
                    hist[bin] += row[x];
            }
        }

        double maxValue = -1.0;
        int peak = 0;

        for (int i = 0; i < histSize; ++i)
        {
            if (hist[i] > maxValue)
            {
                maxValue = hist[i];
                peak = i;
            }
        }

        bestValue[angle] = maxValue;
    }

    std::vector<double> values = bestValue;
    std::vector<int> angles;

    for (int i = 0; i < lineCount; ++i)
    {
        int bestAngle = -1;
        double maxValue = -1.0;

        for (int angle = 0; angle < 180; ++angle)
        {
            if (values[angle] > maxValue)
            {
                maxValue = values[angle];
                bestAngle = angle;
            }
        }

        if (bestAngle < 0 || maxValue <= 0.0)
            break;

        angles.push_back(bestAngle);

        for (int delta = -8; delta <= 8; ++delta)
            values[(bestAngle + delta + 180) % 180] = -1.0;
    }

    return angles;
}

void BahtinovCollimator::refineLine(const cv::Mat &gray, double angleRadians, double &offset, double &value)
{
    const int w = gray.cols;
    const int h = gray.rows;

    const double cx = (w - 1) / 2.0;
    const double cy = (h - 1) / 2.0;

    const int maxOffset = std::max(8, std::min(w, h) / 2);
    const int histSize = 2 * maxOffset + 1;

    std::vector<double> hist(histSize, 0.0);

    const double s = std::sin(angleRadians);
    const double c = std::cos(angleRadians);

    for (int y = 0; y < h; ++y)
    {
        const float *row = gray.ptr<float>(y);

        for (int x = 0; x < w; ++x)
        {
            const double projection = -s * (x - cx) + c * (y - cy);
            const int bin = static_cast<int>(std::floor(projection + maxOffset + 0.5));

            if (bin >= 0 && bin < histSize)
                hist[bin] += row[x];
        }
    }

    double maxValue = -1.0;
    int peak = 0;

    for (int i = 0; i < histSize; ++i)
    {
        if (hist[i] > maxValue)
        {
            maxValue = hist[i];
            peak = i;
        }
    }

    value = maxValue;
    offset = peak - maxOffset;

    if (peak > 0 && peak < histSize - 1)
    {
        const double a = hist[peak - 1];
        const double b = hist[peak];
        const double c2 = hist[peak + 1];
        const double denom = a - 2.0 * b + c2;

        if (std::fabs(denom) > 1e-12 && denom < 0.0)
        {
            double delta = 0.5 * (a - c2) / denom;
            delta = std::max(-0.5, std::min(0.5, delta));
            offset += delta;
        }
    }
}

BahtinovCollimator::Result BahtinovCollimator::focusError(const std::vector<double> &angles,
        const std::vector<double> &offsets, int width, int height)
{
    Result result;

    if (angles.size() != 3 || offsets.size() != 3)
    {
        result.message = i18n("Three Bahtinov lines are required to calculate a focus error.");
        return result;
    }

    const double cx = (width - 1) / 2.0;
    const double cy = (height - 1) / 2.0;
    const double radius = std::min(cx, cy);

    struct Line
    {
        double x1;
        double y1;
        double x2;
        double y2;
    };

    std::vector<Line> lines;

    for (int i = 0; i < 3; ++i)
    {
        const double angle = angles[i];
        const double s = std::sin(angle);
        const double c = std::cos(angle);
        const double d = offsets[i];

        Line line;
        line.x1 = cx - d * s - radius * c;
        line.y1 = cy + d * c - radius * s;
        line.x2 = cx - d * s + radius * c;
        line.y2 = cy + d * c + radius * s;
        lines.push_back(line);
    }

    const double r1x = lines[0].x2 - lines[0].x1;
    const double r1y = lines[0].y2 - lines[0].y1;
    const double r2x = lines[2].x2 - lines[2].x1;
    const double r2y = lines[2].y2 - lines[2].y1;

    const double denom = r1x * r2y - r1y * r2x;

    if (std::fabs(denom) < 1e-12)
    {
        result.message = i18n("The outer Bahtinov lines are parallel, so no focus error can be calculated.");
        return result;
    }

    const double px = lines[2].x1 - lines[0].x1;
    const double py = lines[2].y1 - lines[0].y1;
    const double t = (px * r2y - py * r2x) / denom;

    const double ix = lines[0].x1 + t * r1x;
    const double iy = lines[0].y1 + t * r1y;

    const double mx = lines[1].x2 - lines[1].x1;
    const double my = lines[1].y2 - lines[1].y1;
    const double len2 = mx * mx + my * my;

    if (len2 < 1e-12)
    {
        result.message = i18n("The middle Bahtinov line is degenerate.");
        return result;
    }

    const double u = ((ix - lines[1].x1) * mx + (iy - lines[1].y1) * my) / len2;
    const double projX = lines[1].x1 + u * mx;
    const double projY = lines[1].y1 + u * my;

    const double dxErr = ix - projX;
    const double dyErr = iy - projY;

    const double distance = std::sqrt(dxErr * dxErr + dyErr * dyErr);
    const double cross = mx * dyErr - my * dxErr;
    const double sign = (cross >= 0.0) ? 1.0 : -1.0;

    result.valid = true;
    result.error = (distance < 1e-9) ? 0.0 : sign * distance;
    result.angles = angles;
    result.offsets = offsets;
    result.message = i18n("Focus error: %1 px", QString::number(result.error, 'f', 1));

    return result;
}

} // namespace Ekos
