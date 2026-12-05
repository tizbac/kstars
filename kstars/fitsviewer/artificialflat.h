/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QImage>
#include <QString>
#include <QVector>

/** A star to keep out of the artificial flat: image-pixel position and exclusion radius. */
struct StarSpot
{
    float x { 0 };
    float y { 0 };
    float radius { 3 };
};

/** Result of ArtificialFlat::compute(): a normalized flat plus diagnostics. */
struct ArtificialFlatResult
{
    bool ok { false };
    QString error;
    QString sourceName;
    ///< Per-channel full-resolution maps (planar order), median-normalized to 1.0
    QVector<QVector<float>> channels;
    uint32_t width { 0 };
    uint32_t height { 0 };
    int gridX { 0 };
    int gridY { 0 };
    int totalCells { 0 };
    int starCount { 0 };
    ///< Cells hit by at least one star (the star geometry is channel-independent)
    int excludedCells { 0 };
    /** True when no star-free cell existed and a uniform flat was used instead. */
    bool uniformFallback { false };
};

/**
 * @brief Builds an artificial flat field from a single frame: an image with the stars removed.
 *
 * The frame is divided into a grid of cells; every cell whose area is touched by a star is
 * excluded, the remaining cells contribute their median pixel value, excluded cells are filled
 * by inverse-distance interpolation from the good ones, and the coarse map is upsampled to the
 * full frame and normalized to a median of 1.0. The result behaves like a master flat: it can
 * be written to a FITS file (IMAGETYP=FLAT) and used by the Live Stacker's master-flat fields,
 * which match the frame size and channel count of the source image.
 *
 * The method assumes every smooth structure in the frame is illumination or pixel sensitivity,
 * so the source photo must be taken where there are no known nebulae.
 */
class ArtificialFlat
{
    public:
        /**
         * @brief Compute the flat from a planar, typed pixel buffer.
         * @param buffer Pixel data (planar channels, row-major), as returned by FITSData::getImageBuffer()
         * @param width Frame width in pixels
         * @param height Frame height in pixels
         * @param channels Number of planar channels (1 = mono, 3 = RGB)
         * @param bytesPerPixel Size of one sample in bytes
         * @param dataType fitsio data type of the samples (TBYTE, TUSHORT, ...)
         * @param gridX Number of grid points across the frame (clamped to [1, width])
         * @param gridY Number of grid points down the frame (clamped to [1, height])
         * @param stars Stars to exclude, in image-pixel coordinates
         * @return The normalized flat plus diagnostics; ok=false and error set on bad input
         */
        static ArtificialFlatResult compute(const uint8_t *buffer, uint32_t width, uint32_t height, uint32_t channels,
                                            uint32_t bytesPerPixel, int dataType, int gridX, int gridY,
                                            const QVector<StarSpot> &stars);

        /**
         * @brief Write the result as a 32-bit float FITS file (IMAGETYP=FLAT).
         * @param path Destination file; an existing file is replaced
         * @param result A computed flat
         * @param error Human-readable failure reason on false
         */
        static bool save(const QString & path, const ArtificialFlatResult & result, QString & error);

        /**
         * @brief A stretched 8-bit preview of the flat, for showing it next to the source image.
         * @param result A computed flat
         * @param maxWidth The preview is scaled down to this width, keeping the aspect ratio
         */
        static QImage makePreview(const ArtificialFlatResult & result, int maxWidth = 900);

        /**
         * @brief Downsample a flat for surface/3D plotting: evenly spaced sample indices per axis
         *        (the last column/row is always included) plus the selected channel's values at
         *        those samples.
         * @param result A computed flat
         * @param channel For a colour flat: 0..2 selects R/G/B, -1 combines the planes to Rec. 601
         *        luminance; for a mono flat any value selects the only channel
         * @param maxSamplesPerSide Upper bound for the number of samples per axis (at least 2)
         * @param columnIndices Sampled column (x) indices, out
         * @param rowIndices Sampled row (y) indices, out
         * @param values values[j][i] is the intensity of column columnIndices[i], row rowIndices[j], out
         */
        static void sampleSurface(const ArtificialFlatResult & result, int channel, int maxSamplesPerSide,
                                  QVector<int>  &columnIndices, QVector<int>  &rowIndices,
                                  QVector<QVector<float>> & values);
};