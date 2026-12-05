/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "artificialflat.h"

#ifdef WIN32
// This header must be included before fitsio.h to avoid compiler errors with Visual Studio
#include <windows.h>
#endif
#include <fitsio.h>

#include <QFile>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace
{
// Read one sample of a planar buffer: channel planes of width*height samples, row-major.
template <typename T>
double readPlanarSample(const uint8_t *buffer, size_t planeSamples, size_t pixel, uint32_t bytesPerPixel, uint32_t channel)
{
    T value {};
    memcpy(&value, buffer + (channel * planeSamples + pixel) * bytesPerPixel, sizeof(T));
    return static_cast<double>(value);
}

// Mark every cell whose pixel range is touched by a star's exclusion disk.
QVector<bool> markStarCells(uint32_t width, uint32_t height, int gridX, int gridY, const QVector<StarSpot> &stars)
{
    QVector<bool> bad(static_cast<size_t>(gridX) * gridY, false);

    for (const StarSpot &star : stars)
    {
        // Skip stars that do not overlap the frame at all.
        if (star.x + star.radius < 0.0f || star.x - star.radius > static_cast<float>(width) - 1.0f ||
                star.y + star.radius < 0.0f || star.y - star.radius > static_cast<float>(height) - 1.0f)
            continue;

        const int x0 = std::clamp(static_cast<int>(std::ceil(star.x - star.radius)), 0, static_cast<int>(width) - 1);
        const int x1 = std::clamp(static_cast<int>(std::floor(star.x + star.radius)), 0, static_cast<int>(width) - 1);
        const int y0 = std::clamp(static_cast<int>(std::ceil(star.y - star.radius)), 0, static_cast<int>(height) - 1);
        const int y1 = std::clamp(static_cast<int>(std::floor(star.y + star.radius)), 0, static_cast<int>(height) - 1);

        // Pixel -> cell index maps monotonically, so the disk's cell range follows from its pixel range.
        const int i0 = x0 * gridX / static_cast<int>(width);
        const int i1 = x1 * gridX / static_cast<int>(width);
        const int j0 = y0 * gridY / static_cast<int>(height);
        const int j1 = y1 * gridY / static_cast<int>(height);

        for (int j = j0; j <= j1; ++j)
        {
            for (int i = i0; i <= i1; ++i)
                bad[static_cast<size_t>(j) * gridX + i] = true;
        }
    }

    return bad;
}

// Median of a strided sample of the plane — the flat's normalization anchor. Statistically
// identical to the full median on a smooth map and bounded in memory for huge frames.
template <typename T>
float stridedMedian(const uint8_t *buffer, size_t planeSamples, uint32_t bytesPerPixel, uint32_t channel)
{
    QVector<float> sample;
    const size_t step = std::max<size_t>(1, planeSamples / (1 << 20));
    sample.reserve(static_cast<size_t>(planeSamples / step) + 1);
    for (size_t p = 0; p < planeSamples; p += step)
        sample.append(static_cast<float>(readPlanarSample<T>(buffer, planeSamples, p, bytesPerPixel, channel)));

    const int n = sample.size();
    std::nth_element(sample.begin(), sample.begin() + n / 2, sample.end());
    return sample[n / 2];
}

template <typename T>
QVector<float> computeChannelMap(const uint8_t *buffer, uint32_t width, uint32_t height, uint32_t bytesPerPixel,
                                 uint32_t channel, int gridX, int gridY, const QVector<bool> &badCells)
{
    const size_t planeSamples = static_cast<size_t>(width) * height;
    const int cellCount = gridX * gridY;

    // Cell pixel bounds: cell i covers [xb[i], xb[i+1]). With gridX <= width every cell has
    // at least one pixel column.
    QVector<int> xb(static_cast<size_t>(gridX) + 1);
    QVector<int> yb(static_cast<size_t>(gridY) + 1);
    for (int i = 0; i <= gridX; ++i)
        xb[i] = static_cast<int>(static_cast<long long>(i) * width / gridX);
    for (int j = 0; j <= gridY; ++j)
        yb[j] = static_cast<int>(static_cast<long long>(j) * height / gridY);

    // 1. Median of every star-free cell.
    QVector<float> cellValue(static_cast<size_t>(cellCount), 0.0f);
    QVector<float> scratch;
    int goodCells = 0;
    for (int j = 0; j < gridY; ++j)
    {
        for (int i = 0; i < gridX; ++i)
        {
            const int idx = j * gridX + i;
            if (badCells[idx])
                continue;
            ++goodCells;

            scratch.clear();
            const int x1 = xb[i + 1] - 1;
            const int y1 = yb[j + 1] - 1;
            for (int y = yb[j]; y <= y1; ++y)
            {
                const size_t rowBase = static_cast<size_t>(y) * width;
                for (int x = xb[i]; x <= x1; ++x)
                    scratch.append(static_cast<float>(
                                       readPlanarSample<T>(buffer, planeSamples, rowBase + x, bytesPerPixel, channel)));
            }

            const int n = scratch.size();
            std::nth_element(scratch.begin(), scratch.begin() + n / 2, scratch.end());
            cellValue[idx] = scratch[n / 2];
        }
    }

    // 2. Cell centers (used by the interpolation and the upsampling).
    QVector<float> cx(static_cast<size_t>(gridX));
    QVector<float> cy(static_cast<size_t>(gridY));
    for (int i = 0; i < gridX; ++i)
        cx[i] = (xb[i] + xb[i + 1] - 1) * 0.5f;
    for (int j = 0; j < gridY; ++j)
        cy[j] = (yb[j] + yb[j + 1] - 1) * 0.5f;

    // 3. Fill the star-hit cells by inverse-distance weighting from the good ones. The search
    //    window grows until it contains a good cell, so even clustered exclusions get filled.
    if (goodCells == 0)
    {
        // Pathological frame (every cell star-hit): fall back to a uniform flat.
        const float uniform = stridedMedian<T>(buffer, planeSamples, bytesPerPixel, channel);
        cellValue.fill(uniform > 0.0f ? uniform : 1.0f);
    }
    else
    {
        for (int idx = 0; idx < cellCount; ++idx)
        {
            if (!badCells[idx])
                continue;

            const int bi = idx % gridX;
            const int bj = idx / gridX;
            int radius = 4;
            double sumW = 0.0;
            double sumV = 0.0;
            while (radius <= 2 * std::max(gridX, gridY))
            {
                sumW = 0.0;
                sumV = 0.0;
                for (int dj = -radius; dj <= radius; ++dj)
                {
                    const int j = bj + dj;
                    if (j < 0 || j >= gridY)
                        continue;
                    for (int di = -radius; di <= radius; ++di)
                    {
                        const int i = bi + di;
                        if (i < 0 || i >= gridX)
                            continue;
                        const int g = j * gridX + i;
                        if (badCells[g])
                            continue;
                        const double dx = cx[i] - cx[bi];
                        const double dy = cy[j] - cy[bj];
                        const double w = 1.0 / (dx * dx + dy * dy + 1e-6);
                        sumV += w * cellValue[g];
                        sumW += w;
                    }
                }
                if (sumW > 0.0)
                    break;
                radius *= 2;
            }

            // The growing window covers the whole grid once radius >= max(gridX, gridY), so with
            // at least one good cell this fallback is unreachable; keep it harmless anyway.
            cellValue[idx] = (sumW > 0.0) ? static_cast<float>(sumV / sumW) : 1.0f;
        }
    }

    // 4. Bilinear upsample from the cell centers to the full frame. Pixel -> center-index maps
    //    are precomputed per axis so the inner loop is pure arithmetic.
    QVector<float> ux(width);
    QVector<float> uy(height);
    {
        int seg = 0;
        for (int px = 0; px < static_cast<int>(width); ++px)
        {
            if (static_cast<float>(px) <= cx[0])
            {
                ux[px] = 0.0f;
                continue;
            }
            if (static_cast<float>(px) >= cx[gridX - 1])
            {
                ux[px] = gridX - 1;
                continue;
            }
            while (seg < gridX - 2 && static_cast<float>(px) > cx[seg + 1])
                ++seg;
            const float span = cx[seg + 1] - cx[seg];
            ux[px] = seg + (span > 0.0f ? (px - cx[seg]) / span : 0.0f);
        }
    }
    {
        int seg = 0;
        for (int py = 0; py < static_cast<int>(height); ++py)
        {
            if (static_cast<float>(py) <= cy[0])
            {
                uy[py] = 0.0f;
                continue;
            }
            if (static_cast<float>(py) >= cy[gridY - 1])
            {
                uy[py] = gridY - 1;
                continue;
            }
            while (seg < gridY - 2 && static_cast<float>(py) > cy[seg + 1])
                ++seg;
            const float span = cy[seg + 1] - cy[seg];
            uy[py] = seg + (span > 0.0f ? (py - cy[seg]) / span : 0.0f);
        }
    }

    QVector<float> map(planeSamples);
    for (int py = 0; py < static_cast<int>(height); ++py)
    {
        int j0 = static_cast<int>(uy[py]);
        if (gridY < 2)
            j0 = 0;
        else
            j0 = std::clamp(j0, 0, gridY - 2);
        // Recompute the fraction after clamping: at the frame edge u lands exactly on the last
        // center index, and a stale fraction would sample the wrong cell row.
        const float fv = (gridY < 2) ? 0.0f : std::clamp(uy[py] - j0, 0.0f, 1.0f);

        const int rowBase = j0 * gridX;
        const int rowBase1 = (gridY > 1) ? (j0 + 1) * gridX : rowBase;
        float *mapRow = map.data() + static_cast<size_t>(py) * width;

        for (int px = 0; px < static_cast<int>(width); ++px)
        {
            int i0 = static_cast<int>(ux[px]);
            if (gridX < 2)
                i0 = 0;
            else
                i0 = std::clamp(i0, 0, gridX - 2);
            const float fu = (gridX < 2) ? 0.0f : std::clamp(ux[px] - i0, 0.0f, 1.0f);

            const float v00 = cellValue[rowBase + i0];
            const float v01 = cellValue[rowBase1 + i0];
            // Degenerate grids (one cell per axis) have no +1 neighbour; the fractional
            // weights are zero there anyway, so duplicating the edge value is exact.
            const float v10 = (gridX > 1) ? cellValue[rowBase + i0 + 1] : v00;
            const float v11 = (gridX > 1) ? cellValue[rowBase1 + i0 + 1] : v01;
            mapRow[px] = (1.0f - fu) * ((1.0f - fv) * v00 + fv * v01) + fu * ((1.0f - fv) * v10 + fv * v11);
        }
    }

    // 5. Normalize to a median of 1.0 (a flat is a sensitivity map, not an absolute level) and
    //    keep it non-negative.
    float mapMedian = 0.0f;
    {
        QVector<float> sample;
        const size_t step = std::max<size_t>(1, planeSamples / (1 << 20));
        sample.reserve(static_cast<size_t>(planeSamples / step) + 1);
        for (size_t p = 0; p < planeSamples; p += step)
            sample.append(map[p]);
        const int n = sample.size();
        std::nth_element(sample.begin(), sample.begin() + n / 2, sample.end());
        mapMedian = sample[n / 2];
    }

    if (mapMedian > 0.0f)
    {
        for (float &v : map)
            v /= mapMedian;
    }
    for (float &v : map)
        v = std::max(v, 0.0f);

    return map;
}
} // namespace

ArtificialFlatResult ArtificialFlat::compute(const uint8_t *buffer, uint32_t width, uint32_t height, uint32_t channels,
        uint32_t bytesPerPixel, int dataType, int gridX, int gridY,
        const QVector<StarSpot> &stars)
{
    ArtificialFlatResult result;
    result.width = width;
    result.height = height;

    if (buffer == nullptr || width == 0 || height == 0 || channels == 0 || bytesPerPixel == 0)
    {
        result.error = QStringLiteral("No image data to compute a flat from.");
        return result;
    }

    // A grid finer than the frame cannot be resolved; clamp to one cell per pixel.
    gridX = std::clamp(gridX, 1, static_cast<int>(width));
    gridY = std::clamp(gridY, 1, static_cast<int>(height));
    result.gridX = gridX;
    result.gridY = gridY;
    result.totalCells = gridX * gridY;
    result.starCount = stars.size();

    // The star geometry is channel-independent: mark the cells once for all channels.
    const QVector<bool> badCells = markStarCells(width, height, gridX, gridY, stars);
    int excluded = 0;
    for (const bool bad : badCells)
    {
        if (bad)
            ++excluded;
    }
    result.excludedCells = excluded;
    result.uniformFallback = (excluded == result.totalCells);

    result.channels.resize(channels);
    for (uint32_t c = 0; c < channels; ++c)
    {
        switch (dataType)
        {
            case TBYTE:
                result.channels[c] = computeChannelMap<uint8_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TSHORT:
                result.channels[c] = computeChannelMap<int16_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TUSHORT:
                result.channels[c] = computeChannelMap<uint16_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TLONG:
                result.channels[c] = computeChannelMap<int32_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TULONG:
                result.channels[c] = computeChannelMap<uint32_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TFLOAT:
                result.channels[c] = computeChannelMap<float>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TLONGLONG:
                result.channels[c] = computeChannelMap<int64_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            case TDOUBLE:
                result.channels[c] = computeChannelMap<double>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
            default:
                result.channels[c] = computeChannelMap<uint8_t>(buffer, width, height, bytesPerPixel, c, gridX, gridY,
                                     badCells);
                break;
        }
    }

    result.ok = true;
    return result;
}

bool ArtificialFlat::save(const QString &path, const ArtificialFlatResult &result, QString &error)
{
    if (!result.ok || result.channels.isEmpty() || result.width == 0 || result.height == 0)
    {
        error = QStringLiteral("Nothing to save: the flat was not computed.");
        return false;
    }

    const int channels = result.channels.size();
    fitsfile *fptr = nullptr;
    int status = 0;
    long naxis = (channels == 1) ? 2 : 3;
    long naxes[3] = { static_cast<long>(result.width), static_cast<long>(result.height), static_cast<long>(channels) };
    char errStatus[FLEN_STATUS] = {0};

    // fits_create_diskfile() passes the filename straight to fopen(), so there is no "!"
    // clobber prefix: remove an existing file explicitly (same scheme as MasterBuilder).
    QFile::remove(path);
    const QByteArray pathBytes = path.toLocal8Bit();
    if (fits_create_diskfile(&fptr, pathBytes.constData(), &status))
    {
        fits_get_errstatus(status, errStatus);
        error = QStringLiteral("Failed to create %1: %2").arg(path, QString::fromLatin1(errStatus));
        return false;
    }

    if (fits_create_img(fptr, FLOAT_IMG, naxis, naxes, &status))
    {
        fits_get_errstatus(status, errStatus);
        error = QStringLiteral("Failed to create the image in %1: %2").arg(path, QString::fromLatin1(errStatus));
        fits_close_file(fptr, &status);
        return false;
    }

    const char *imageType = "FLAT";
    fits_write_key(fptr, TSTRING, "IMAGETYP", (void *)imageType, (char *)"Artificial flat field (stars removed)",
                   &status);
    const QString comment =
        QStringLiteral("Computed from %1 on a %2x%3 grid with %4 stars excluded; star-hit cells were "
                   "interpolated from neighbouring cells and the map is normalized to a median of 1.0.")
        .arg(result.sourceName.isEmpty() ? QStringLiteral("a single frame") : result.sourceName)
        .arg(result.gridX)
        .arg(result.gridY)
        .arg(result.starCount);
    fits_write_comment(fptr, comment.toLatin1().constData(), &status);

    const size_t total = static_cast<size_t>(result.width) * result.height;
    if (channels == 3)
    {
        // Planar, like the rest of the KStars pipeline: all of channel 0, then 1, then 2.
        std::vector<float> planar(total * 3);
        for (int c = 0; c < 3; ++c)
            memcpy(planar.data() + static_cast<size_t>(c) * total, result.channels[c].constData(),
                   total * sizeof(float));
        fits_write_img(fptr, TFLOAT, 1, static_cast<long>(total * 3), planar.data(), &status);
    }
    else
    {
        // fits_write_img() takes a void*, so write from a local contiguous copy.
        std::vector<float> contiguous(total);
        memcpy(contiguous.data(), result.channels[0].constData(), total * sizeof(float));
        fits_write_img(fptr, TFLOAT, 1, static_cast<long>(total), contiguous.data(), &status);
    }

    fits_close_file(fptr, &status);
    if (status != 0)
    {
        fits_get_errstatus(status, errStatus);
        error = QStringLiteral("Failed to write %1: %2").arg(path, QString::fromLatin1(errStatus));
        return false;
    }

    return true;
}

QImage ArtificialFlat::makePreview(const ArtificialFlatResult &result, int maxWidth)
{
    if (!result.ok || result.channels.isEmpty() || result.width == 0 || result.height == 0)
        return QImage();

    const uint32_t channels = result.channels.size();

    // One global min/max across all channels keeps a colour flat's hues intact.
    float minV = std::numeric_limits<float>::max();
    float maxV = std::numeric_limits<float>::lowest();
    for (const QVector<float> &channel : result.channels)
    {
        for (const float v : channel)
        {
            minV = std::min(minV, v);
            maxV = std::max(maxV, v);
        }
    }
    if (!(maxV > minV))
        maxV = minV + 1.0f;
    const float scale = 255.0f / (maxV - minV);

    auto toByte = [scale, minV](float v)
    {
        return static_cast<uchar>(qBound(0.0f, (v - minV) * scale, 255.0f));
    };

    QImage image(static_cast<int>(result.width), static_cast<int>(result.height),
                 channels == 3 ? QImage::Format_RGB888 : QImage::Format_Grayscale8);
    for (uint32_t y = 0; y < result.height; ++y)
    {
        const size_t rowBase = static_cast<size_t>(y) * result.width;
        if (channels == 3)
        {
            uchar *row = image.scanLine(y);
            for (uint32_t x = 0; x < result.width; ++x)
            {
                const size_t p = rowBase + x;
                row[x * 3 + 0] = toByte(result.channels[0][p]);
                row[x * 3 + 1] = toByte(result.channels[1][p]);
                row[x * 3 + 2] = toByte(result.channels[2][p]);
            }
        }
        else
        {
            uchar *row = image.scanLine(y);
            for (uint32_t x = 0; x < result.width; ++x)
                row[x] = toByte(result.channels[0][rowBase + x]);
        }
    }

    if (maxWidth > 0 && image.width() > maxWidth)
        image = image.scaledToWidth(maxWidth, Qt::SmoothTransformation);
    return image;
}

void ArtificialFlat::sampleSurface(const ArtificialFlatResult &result, int channel, int maxSamplesPerSide,
                                   QVector<int> &columnIndices, QVector<int> &rowIndices,
                                   QVector<QVector<float>> &values)
{
    columnIndices.clear();
    rowIndices.clear();
    values.clear();

    if (!result.ok || result.channels.isEmpty() || result.width == 0 || result.height == 0)
        return;

    const uint32_t w = result.width;
    const uint32_t h = result.height;
    const int limit = std::max(2, maxSamplesPerSide);

    // Evenly spaced indices with a step that keeps the sample count at or below the limit; the
    // last column/row is always sampled so the surface spans the whole frame.
    auto buildIndices = [limit](uint32_t extent, QVector<int> &indices)
    {
        const int step = std::max(1, (static_cast<int>(extent) + limit - 1) / limit);
        for (int i = 0; i < static_cast<int>(extent); i += step)
            indices.append(i);
        if (indices.isEmpty() || indices.last() != static_cast<int>(extent) - 1)
            indices.append(static_cast<int>(extent) - 1);
    };
    buildIndices(w, columnIndices);
    buildIndices(h, rowIndices);

    // A colour flat can be shown per channel or as luminance; a mono flat has one channel.
    const bool colour = (result.channels.size() == 3);
    const int ch = colour ? ((channel >= 0 && channel < 3) ? channel : -1) : 0;

    values.resize(rowIndices.size());
    for (int j = 0; j < rowIndices.size(); ++j)
    {
        values[j].resize(columnIndices.size());
        for (int i = 0; i < columnIndices.size(); ++i)
        {
            const size_t p = static_cast<size_t>(rowIndices[j]) * w + columnIndices[i];
            if (ch == -1)
            {
                values[j][i] = 0.299f * result.channels[0][p] + 0.587f * result.channels[1][p] +
                               0.114f * result.channels[2][p];
            }
            else
            {
                values[j][i] = result.channels[ch][p];
            }
        }
    }
}