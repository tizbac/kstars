/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "fitsviewer/artificialflat.h"
#include "fitsviewer/flat3dviewer.h"

#include <fitsio.h>

#include <QtGraphs/QSurface3DSeries>
#include <QtGraphs/QSurfaceDataProxy>
#include <QtGraphsWidgets/Q3DSurfaceWidgetItem>
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPointF>
#include <QQuickWidget>
#include <QSet>
#include <QTemporaryDir>
#include <QVector>

#include <algorithm>
#include <cmath>

/**
 * ArtificialFlat::compute() builds an "image with the stars removed": a grid of cells, star-hit
 * cells excluded, the rest contributing their median, gaps interpolated and the coarse map
 * upsampled to the full frame and normalized to a median of 1.0 — a master-flat-shaped output.
 * These tests run the pure core on synthetic buffers with known illumination ramps and injected
 * star cones, and check the flat's shape, exclusion counts, normalization, colour handling,
 * fallbacks, FITS writer and preview.
 */

namespace
{
/// Number of distinct colors in a sampled scan of the image; a rendered surface has many.
int countDistinctColors(const QImage &image)
{
    QSet<QRgb> colors;
    for (int y = 0; y < image.height(); y += 4)
    {
        for (int x = 0; x < image.width(); x += 4)
            colors.insert(image.pixel(x, y));
    }
    return colors.size();
}
} // namespace

class TestArtificialFlat : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        /** @brief Without stars the flat reproduces the illumination ramp */
        void testNoStarsReproducesIllumination();

        /** @brief Star-hit cells are excluded and filled with interpolated values */
        void testStarCellsAreExcludedAndFilled();

        /** @brief The flat is normalized to a median of 1.0 and stays non-negative */
        void testNormalization();

        /** @brief Each colour plane becomes its own independent flat */
        void testRgbChannelsAreIndependent();

        /** @brief When every cell is star-hit, a uniform flat is used */
        void testUniformFallback();

        /** @brief Degenerate grids (1x1, one pixel per cell) and over-fine grids behave */
        void testSmallGrids();

        /** @brief Float buffers are sampled with their native type */
        void testFloatBuffers();

        /** @brief The writer produces a readable float FITS with IMAGETYP=FLAT */
        void testSaveWritesFits();

        /** @brief sampleSurface() downsamples evenly, keeps the edges and picks the channel */
        void testSurfaceSampling();

        /** @brief The 3D viewer fills its surface from the flat and renders it */
        void testFlat3DViewerShowsSurface();

        /** @brief The preview is a stretched 8-bit image of the right format and size */
        void testPreview();

        /** @brief Bad input yields ok=false with an error message */
        void testBadInput();
};

namespace
{
// A mono uint16 planar buffer with a linear illumination ramp: base + slope * x/(w-1).
QVector<uint16_t> makeRampBuffer(uint32_t w, uint32_t h, float base = 1000.0f, float slope = 3000.0f)
{
    QVector<uint16_t> buffer(static_cast<size_t>(w) * h);
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
            buffer[static_cast<size_t>(y) * w + x] =
                static_cast<uint16_t>(base + slope * x / std::max(1u, w - 1));
    }
    return buffer;
}

// Add a cone-shaped "star": peak brightness at the center fading to zero at the radius.
void addStar(QVector<uint16_t> &buffer, uint32_t w, uint32_t h, float cx, float cy, float radius, float peak)
{
    const int x0 = std::max(0, static_cast<int>(cx - radius));
    const int x1 = std::min(static_cast<int>(w) - 1, static_cast<int>(cx + radius));
    const int y0 = std::max(0, static_cast<int>(cy - radius));
    const int y1 = std::min(static_cast<int>(h) - 1, static_cast<int>(cy + radius));
    for (int y = y0; y <= y1; ++y)
    {
        for (int x = x0; x <= x1; ++x)
        {
            const float d = std::hypot(x - cx, y - cy);
            if (d <= radius)
                buffer[static_cast<size_t>(y) * w + x] += static_cast<uint16_t>(peak * (1.0f - d / radius));
        }
    }
}

float rampValue(uint32_t x, float base, float slope, uint32_t w)
{
    return base + slope * x / std::max(1u, w - 1);
}

// Exact median of a copy of the vector (lower-middle convention, like the core).
float medianOf(QVector<float> v)
{
    if (v.isEmpty())
        return 0.0f;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Median of the ramp illumination over a whole frame.
float rampMedian(uint32_t w, uint32_t h, float base, float slope)
{
    QVector<float> values(static_cast<size_t>(w) * h);
    for (uint32_t x = 0; x < w; ++x)
    {
        const float v = rampValue(x, base, slope, w);
        for (uint32_t y = 0; y < h; ++y)
            values[static_cast<size_t>(y) * w + x] = v;
    }
    return medianOf(values);
}
} // namespace

void TestArtificialFlat::testNoStarsReproducesIllumination()
{
    const uint32_t w = 64;
    const uint32_t h = 48;
    const float base = 1000.0f;
    const float slope = 3000.0f;
    const auto buffer = makeRampBuffer(w, h, base, slope);
    const float medianRamp = rampMedian(w, h, base, slope);

    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 8, 6, {});

    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.channels.size(), 1);
    QCOMPARE(result.totalCells, 48);
    QCOMPARE(result.excludedCells, 0);
    QCOMPARE(result.uniformFallback, false);
    QCOMPARE(static_cast<uint32_t>(result.channels[0].size()), w * h);

    // Interior pixels (one cell margin): the bilinear reconstruction of cell medians must
    // reproduce the linear ramp. uint16 quantization keeps this well within 1%.
    const int marginX = w / 8; // one cell of the 8-wide grid
    const int marginY = h / 6;
    for (uint32_t y = marginY; y < h - marginY; ++y)
    {
        for (uint32_t x = marginX; x < w - marginX; ++x)
        {
            const float flat = result.channels[0][static_cast<size_t>(y) * w + x];
            const float ideal = rampValue(x, base, slope, w) / medianRamp;
            QVERIFY2(std::abs(flat - ideal) < 0.01f * ideal,
                     qPrintable(QString("(%1,%2): flat %3 vs ideal %4").arg(x).arg(y).arg(flat).arg(ideal)));
        }
    }
}

void TestArtificialFlat::testStarCellsAreExcludedAndFilled()
{
    const uint32_t w = 64;
    const uint32_t h = 48;
    auto buffer = makeRampBuffer(w, h);

    // Grid 8x6 -> 8x8 pixel cells. Stars with radius 3 at cell centers touch exactly one cell
    // each: (4,4) in cell (0,0), (20,12) in cell (2,1), (52,36) in cell (6,4).
    addStar(buffer, w, h, 4.0f, 4.0f, 3.0f, 300.0f);
    addStar(buffer, w, h, 20.0f, 12.0f, 3.0f, 300.0f);
    addStar(buffer, w, h, 52.0f, 36.0f, 3.0f, 300.0f);
    // A star entirely outside the frame must not mark anything.
    const QVector<StarSpot> stars = {StarSpot{4.0f, 4.0f, 3.0f},   StarSpot{20.0f, 12.0f, 3.0f},
                                     StarSpot{52.0f, 36.0f, 3.0f}, StarSpot{-100.0f, -100.0f, 5.0f}
                                    };

    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 8, 6, stars);

    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.starCount, 4);
    QCOMPARE(result.excludedCells, 3);
    QCOMPARE(result.uniformFallback, false);

    // The filled values at the two interior stars follow the ramp: no bright spike from the
    // star cone and no dark hole from the exclusion.
    const float medianRamp = rampMedian(w, h, 1000.0f, 3000.0f);
    const QVector<QPointF> starPositions = {QPointF(20, 12), QPointF(52, 36)};
    for (const QPointF &p : starPositions)
    {
        const float flat = result.channels[0][static_cast<size_t>(p.y()) * w + p.x()];
        const float ideal = rampValue(static_cast<uint32_t>(p.x()), 1000.0f, 3000.0f, w) / medianRamp;
        QVERIFY2(std::abs(flat - ideal) < 0.10f * ideal,
                 qPrintable(QString("star at (%1,%2): flat %3 vs ideal %4")
                            .arg(p.x())
                            .arg(p.y())
                            .arg(flat)
                            .arg(ideal)));
    }
}

void TestArtificialFlat::testNormalization()
{
    const uint32_t w = 64;
    const uint32_t h = 48;
    auto buffer = makeRampBuffer(w, h);
    addStar(buffer, w, h, 30.0f, 24.0f, 4.0f, 500.0f);

    const QVector<StarSpot> stars = {StarSpot{30.0f, 24.0f, 4.0f}};
    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 8, 6, stars);

    QVERIFY2(result.ok, qPrintable(result.error));
    // Median-normalized to 1.0 (the core uses a strided median; allow for the sampling).
    QVERIFY2(std::abs(medianOf(result.channels[0]) - 1.0f) < 0.05f,
             qPrintable(QString("median %1").arg(medianOf(result.channels[0]))));
    for (const float v : result.channels[0])
        QVERIFY2(v >= 0.0f, "flat values must be non-negative");
}

void TestArtificialFlat::testRgbChannelsAreIndependent()
{
    const uint32_t w = 32;
    const uint32_t h = 32;
    // Planar RGB: each channel has its own ramp (500+500c) * (1 + x/(w-1)).
    QVector<uint16_t> buffer(static_cast<size_t>(w) * h * 3);
    QVector<float> medians(3);
    for (uint32_t c = 0; c < 3; ++c)
    {
        const float base = 500.0f * (c + 1);
        const float slope = 500.0f * (c + 1);
        for (uint32_t y = 0; y < h; ++y)
        {
            for (uint32_t x = 0; x < w; ++x)
                buffer[static_cast<size_t>(c) * w * h + static_cast<size_t>(y) * w + x] =
                    static_cast<uint16_t>(base + slope * x / (w - 1));
        }
        medians[c] = rampMedian(w, h, base, slope);
    }

    const ArtificialFlatResult result = ArtificialFlat::compute(
                                            reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 3, sizeof(uint16_t), TUSHORT, 4, 4, {});

    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.channels.size(), 3);

    for (uint32_t c = 0; c < 3; ++c)
    {
        QVERIFY2(std::abs(medianOf(result.channels[c]) - 1.0f) < 0.05f,
                 qPrintable(QString("channel %1 median %2").arg(c).arg(medianOf(result.channels[c]))));
        for (uint32_t y = 8; y < h - 8; ++y)
        {
            for (uint32_t x = 8; x < w - 8; ++x)
            {
                const float flat = result.channels[c][static_cast<size_t>(y) * w + x];
                const float ideal = rampValue(x, 500.0f * (c + 1), 500.0f * (c + 1), w) / medians[c];
                QVERIFY2(std::abs(flat - ideal) < 0.02f * ideal,
                         qPrintable(QString("ch%1 (%2,%3): flat %4 vs ideal %5")
                                    .arg(c)
                                    .arg(x)
                                    .arg(y)
                                    .arg(flat)
                                    .arg(ideal)));
            }
        }
    }
}

void TestArtificialFlat::testUniformFallback()
{
    const uint32_t w = 32;
    const uint32_t h = 32;
    auto buffer = makeRampBuffer(w, h);

    // Grid 4x4 -> 8x8 pixel cells; a star at every cell center with radius 6 overlaps its
    // neighbours too, so every cell ends up excluded.
    QVector<StarSpot> stars;
    for (int j = 0; j < 4; ++j)
    {
        for (int i = 0; i < 4; ++i)
        {
            const float cx = (i * 8 + 4.0f);
            const float cy = (j * 8 + 4.0f);
            addStar(buffer, w, h, cx, cy, 6.0f, 200.0f);
            stars.append(StarSpot{cx, cy, 6.0f});
        }
    }

    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 4, 4, stars);

    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(result.excludedCells, 16);
    QVERIFY(result.uniformFallback);
    // A uniform flat normalized to its median is exactly 1.0 everywhere.
    for (const float v : result.channels[0])
        QVERIFY2(std::abs(v - 1.0f) < 1e-4f, qPrintable(QString("value %1").arg(v)));
}

void TestArtificialFlat::testSmallGrids()
{
    const uint32_t w = 16;
    const uint32_t h = 16;
    const auto buffer = makeRampBuffer(w, h, 1000.0f, 1000.0f);

    // 1x1 grid: a single cell, so the flat is uniform and normalizes to 1.0.
    {
        const ArtificialFlatResult result =
            ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1,
                                    sizeof(uint16_t), TUSHORT, 1, 1, {});
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.totalCells, 1);
        for (const float v : result.channels[0])
            QVERIFY2(std::abs(v - 1.0f) < 1e-6f, qPrintable(QString("value %1").arg(v)));
    }

    // One pixel per cell: cell medians are the pixel values, so the flat is the ramp itself,
    // normalized. The ideal uses the quantized buffer values, so the comparison is exact.
    {
        const ArtificialFlatResult result =
            ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1,
                                    sizeof(uint16_t), TUSHORT, 16, 16, {});
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.totalCells, 256);
        QCOMPARE(result.excludedCells, 0);

        QVector<float> quantized(static_cast<size_t>(w) * h);
        for (qsizetype p = 0; p < quantized.size(); ++p)
            quantized[p] = static_cast<float>(buffer[static_cast<size_t>(p)]);
        const float medianQuantized = medianOf(quantized);

        for (uint32_t y = 0; y < h; ++y)
        {
            for (uint32_t x = 0; x < w; ++x)
            {
                const size_t p = static_cast<size_t>(y) * w + x;
                const float flat = result.channels[0][p];
                const float ideal = quantized[p] / medianQuantized;
                QVERIFY2(std::abs(flat - ideal) < 1e-5f,
                         qPrintable(QString("(%1,%2): flat %3 vs ideal %4").arg(x).arg(y).arg(flat).arg(ideal)));
            }
        }
    }

    // A grid finer than the frame is clamped to one cell per pixel.
    {
        const ArtificialFlatResult result =
            ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1,
                                    sizeof(uint16_t), TUSHORT, 1000, 1000, {});
        QVERIFY2(result.ok, qPrintable(result.error));
        QCOMPARE(result.gridX, static_cast<int>(w));
        QCOMPARE(result.gridY, static_cast<int>(h));
    }
}

void TestArtificialFlat::testFloatBuffers()
{
    const uint32_t w = 32;
    const uint32_t h = 32;
    QVector<float> buffer(static_cast<size_t>(w) * h);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            buffer[static_cast<size_t>(y) * w + x] = 1.0f + 2.0f * x / (w - 1);

    const QVector<StarSpot> stars = {StarSpot{12.0f, 12.0f, 3.0f}};
    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(float),
                                TFLOAT, 4, 4, stars);

    QVERIFY2(result.ok, qPrintable(result.error));
    // The star sits inside one 8x8 cell (cell 1 spans pixels 8..15).
    QCOMPARE(result.excludedCells, 1);
    QVERIFY2(std::abs(medianOf(result.channels[0]) - 1.0f) < 0.05f, "float flat must be median-normalized");
    // The star cell is filled by interpolation: the value stays on the ramp.
    const float flat = result.channels[0][12 * w + 12];
    const float ideal = (1.0f + 2.0f * 12 / (w - 1)) / 2.0f;
    QVERIFY2(std::abs(flat - ideal) < 0.05f * ideal,
             qPrintable(QString("star fill %1 vs ideal %2").arg(flat).arg(ideal)));
}

void TestArtificialFlat::testSaveWritesFits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const uint32_t w = 16;
    const uint32_t h = 16;
    const auto buffer = makeRampBuffer(w, h);
    ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 4, 4, {});
    QVERIFY(result.ok);
    result.sourceName = QStringLiteral("test_frame.fits");

    // Nothing computed -> no save.
    {
        const ArtificialFlatResult empty;
        QString error;
        QVERIFY(!ArtificialFlat::save(dir.filePath("none.fits"), empty, error));
        QVERIFY(!error.isEmpty());
    }

    const QString monoPath = dir.filePath("flat_mono.fits");
    QString error;
    QVERIFY2(ArtificialFlat::save(monoPath, result, error), qPrintable(error));

    QFile file(monoPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray head = file.read(2880);
    QVERIFY(head.startsWith("SIMPLE  "));
    QVERIFY(head.contains("IMAGETYP"));
    QVERIFY(head.contains("FLAT"));
    QVERIFY(head.contains("test_frame.fits"));
    const long long fileSize = file.size();
    file.close();
    // 2880-byte FITS header block plus w*h float32 samples.
    QVERIFY2(fileSize >= 2880 + static_cast<long long>(w) * h * 4,
             qPrintable(QString("file size %1").arg(fileSize)));

    // Colour flats are written planar (3x the samples).
    result.channels.resize(3);
    result.channels[1] = result.channels[0];
    result.channels[2] = result.channels[0];
    const QString rgbPath = dir.filePath("flat_rgb.fits");
    QVERIFY2(ArtificialFlat::save(rgbPath, result, error), qPrintable(error));
    QFile rgbFile(rgbPath);
    QVERIFY(rgbFile.open(QIODevice::ReadOnly));
    QVERIFY2(rgbFile.size() >= 2880 + 3LL * w * h * 4, qPrintable(QString("size %1").arg(rgbFile.size())));
    rgbFile.close();
}

void TestArtificialFlat::testSurfaceSampling()
{
    // A fake computed result — sampleSurface() only reads the fields.
    ArtificialFlatResult result;
    result.ok = true;
    result.width = 300;
    result.height = 200;
    result.channels.resize(1);
    result.channels[0].resize(300 * 200);
    for (uint32_t y = 0; y < 200; ++y)
    {
        for (uint32_t x = 0; x < 300; ++x)
            result.channels[0][static_cast<size_t>(y) * 300 + x] = static_cast<float>(x) + 0.001f * y;
    }

    QVector<int> columns;
    QVector<int> rows;
    QVector<QVector<float>> values;
    ArtificialFlat::sampleSurface(result, -1, 128, columns, rows, values);

    // Step = ceil(300/128) = 3: columns 0,3,...,297 plus the last column 299;
    // rows: step = ceil(200/128) = 2: 0,2,...,198 plus the last row 199.
    QCOMPARE(columns.first(), 0);
    QCOMPARE(columns.last(), 299);
    QCOMPARE(columns.size(), 101);
    QCOMPARE(rows.first(), 0);
    QCOMPARE(rows.last(), 199);
    QCOMPARE(rows.size(), 101);

    QCOMPARE(values.size(), rows.size());
    for (int j = 0; j < rows.size(); ++j)
    {
        QCOMPARE(values[j].size(), columns.size());
        for (int i = 0; i < columns.size(); ++i)
        {
            const float expected = static_cast<float>(columns[i]) + 0.001f * static_cast<float>(rows[j]);
            QVERIFY2(std::abs(values[j][i] - expected) < 1e-4f,
                     qPrintable(QString("(%1,%2): %3 vs %4")
                                .arg(columns[i])
                                .arg(rows[j])
                                .arg(values[j][i])
                                .arg(expected)));
        }
    }

    // A small limit downsamples further and still spans the frame.
    ArtificialFlat::sampleSurface(result, 0, 4, columns, rows, values);
    QCOMPARE(columns.size(), 5); // step 75: 0,75,150,225 + 299
    QCOMPARE(columns.last(), 299);
    QCOMPARE(rows.size(), 5); // step 50: 0,50,100,150 + 199
    QCOMPARE(rows.last(), 199);

    // Colour flats: per-channel selection and Rec. 601 luminance.
    ArtificialFlatResult colour;
    colour.ok = true;
    colour.width = 4;
    colour.height = 4;
    colour.channels.resize(3);
    for (auto &channel : colour.channels)
        channel.resize(16);
    for (int p = 0; p < 16; ++p)
    {
        colour.channels[0][p] = 100.0f;
        colour.channels[1][p] = 50.0f;
        colour.channels[2][p] = 25.0f;
    }

    const float luma = 0.299f * 100.0f + 0.587f * 50.0f + 0.114f * 25.0f;
    ArtificialFlat::sampleSurface(colour, -1, 128, columns, rows, values);
    QCOMPARE(columns.size(), 4);
    QCOMPARE(rows.size(), 4);
    QVERIFY2(std::abs(values[0][0] - luma) < 1e-4f, qPrintable(QString("luma %1").arg(values[0][0])));

    ArtificialFlat::sampleSurface(colour, 1, 128, columns, rows, values);
    QCOMPARE(values[0][0], 50.0f);

    // An out-of-range channel on a colour flat falls back to luminance.
    ArtificialFlat::sampleSurface(colour, 7, 128, columns, rows, values);
    QVERIFY2(std::abs(values[0][0] - luma) < 1e-4f, qPrintable(QString("luma %1").arg(values[0][0])));

    // An uncomputed result yields nothing.
    const ArtificialFlatResult bad;
    ArtificialFlat::sampleSurface(bad, -1, 128, columns, rows, values);
    QVERIFY(columns.isEmpty());
    QVERIFY(rows.isEmpty());
    QVERIFY(values.isEmpty());
}

void TestArtificialFlat::testPreview()
{
    const uint32_t w = 64;
    const uint32_t h = 48;
    const auto buffer = makeRampBuffer(w, h);
    const ArtificialFlatResult result =
        ArtificialFlat::compute(reinterpret_cast<const uint8_t *>(buffer.constData()), w, h, 1, sizeof(uint16_t),
                                TUSHORT, 4, 4, {});
    QVERIFY(result.ok);

    const QImage mono = ArtificialFlat::makePreview(result, 32);
    QCOMPARE(mono.format(), QImage::Format_Grayscale8);
    QCOMPARE(mono.width(), 32);
    QCOMPARE(mono.height(), 24);

    ArtificialFlatResult rgbResult = result;
    rgbResult.channels.resize(3);
    rgbResult.channels[1] = result.channels[0];
    rgbResult.channels[2] = result.channels[0];
    const QImage color = ArtificialFlat::makePreview(rgbResult);
    QCOMPARE(color.format(), QImage::Format_RGB888);
    QCOMPARE(color.width(), static_cast<int>(w));

    const ArtificialFlatResult empty;
    QVERIFY(ArtificialFlat::makePreview(empty).isNull());
}

void TestArtificialFlat::testBadInput()
{
    const uint32_t w = 16;
    const uint32_t h = 16;
    const auto buffer = makeRampBuffer(w, h);
    const uint8_t *data = reinterpret_cast<const uint8_t *>(buffer.constData());

    QVERIFY(!ArtificialFlat::compute(nullptr, w, h, 1, sizeof(uint16_t), TUSHORT, 4, 4, {}).ok);
    QVERIFY(!ArtificialFlat::compute(data, 0, h, 1, sizeof(uint16_t), TUSHORT, 4, 4, {}).ok);
    QVERIFY(!ArtificialFlat::compute(data, w, 0, 1, sizeof(uint16_t), TUSHORT, 4, 4, {}).ok);
    QVERIFY(!ArtificialFlat::compute(data, w, h, 0, sizeof(uint16_t), TUSHORT, 4, 4, {}).ok);
    QVERIFY(!ArtificialFlat::compute(data, w, h, 1, 0, TUSHORT, 4, 4, {}).ok);

    const ArtificialFlatResult failed = ArtificialFlat::compute(nullptr, w, h, 1, sizeof(uint16_t), TUSHORT, 4, 4, {});
    QVERIFY(!failed.error.isEmpty());
}


void TestArtificialFlat::testFlat3DViewerShowsSurface()
{
    // A synthetic flat: a bump on a 1.0 pedestal.
    ArtificialFlatResult result;
    result.ok = true;
    result.width = 64;
    result.height = 64;
    result.channels = { QVector<float>(64 * 64, 1.0f) };
    for (int y = 16; y < 48; ++y)
    {
        for (int x = 16; x < 48; ++x)
            result.channels[0][y * 64 + x] = 1.5f;
    }

    Flat3DViewer viewer;
    viewer.setFlat(result);

    // The graph item must own a series filled from the result, whatever the platform can render.
    // (The series is reparented into the QML scene by addSeries(), so it is not a direct child
    // of the dialog — go through the widget item's public seriesList().)
    auto *graphItem = viewer.findChild<Q3DSurfaceWidgetItem *>();
    QVERIFY(graphItem != nullptr);
    const QList<QSurface3DSeries *> seriesList = graphItem->seriesList();
    QVERIFY(!seriesList.isEmpty());
    auto *proxy = qobject_cast<QSurfaceDataProxy *>(seriesList.first()->dataProxy());
    QVERIFY(proxy != nullptr);
    QVERIFY(proxy->rowCount() > 0);
    QVERIFY(proxy->columnCount() > 0);

    // Rendering needs a real GL platform; under the offscreen CI platform the QML scene never
    // draws, so only the data assertions above are checked there.
    if (QGuiApplication::platformName() == QLatin1String("offscreen"))
        return;

    viewer.show();
    QVERIFY(viewer.isVisible());

    // Pump the loop until the scene has drawn something non-uniform, or give up after 5 s.
    // Grab the QQuickWidget only — the dialog chrome (combo, labels) alone would pass any
    // distinct-colour count even with an empty surface.
    auto *container = viewer.findChild<QQuickWidget *>();
    QVERIFY(container != nullptr);
    QImage shot;
    for (int i = 0; i < 50; ++i)
    {
        shot = container->grab().toImage();
        shot.save(QStringLiteral("flat3d-repro.png"));
        if (countDistinctColors(shot) > 8)
            break;
        QTest::qWait(100);
    }

    QVERIFY2(countDistinctColors(shot) > 8,
             qPrintable(QStringLiteral("the 3D surface rendered empty; shot saved to %1")
                        .arg(QDir::currentPath() + "/flat3d-repro.png")));
}


QTEST_MAIN(TestArtificialFlat)

#include "testartificialflat.moc"