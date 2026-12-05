/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "fitsviewer/fitsdata.h"

#include <QtTest>

#include <QVector>

#include <functional>

/**
 * FITSData::sampleLineProfile() is the pure core of the FITS viewer line-profile tool
 * (drag a line on the image, get its intensity profile — for quick uncalibrated
 * spectroscopy). It reads a planar, typed pixel buffer along a line, one sample per
 * pixel of arc length, start mapped to the first sample and end to the last. These
 * tests build synthetic buffers and check values, counts, direction and clamping.
 */
class TestLineProfile : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        /** @brief A horizontal line samples the row exactly, start to end */
        void testHorizontalLine();

        /** @brief A vertical line samples the column exactly */
        void testVerticalLine();

        /** @brief A diagonal line has one sample per pixel of length and hits both endpoints */
        void testDiagonalLine();

        /** @brief A single-point "line" yields exactly one sample */
        void testSinglePoint();

        /** @brief Coordinates outside the image are clamped to its bounds */
        void testClamping();

        /** @brief Colour planes are combined to Rec. 601 luminance */
        void testRgbLuminance();

        /** @brief Float buffers are read with their native type */
        void testFloatType();

        /** @brief Null buffer or zero geometry yields no samples */
        void testEmptyInput();
};

namespace
{
// Build a planar single-channel buffer whose sample at (x, y) is f(x, y).
template <typename T>
QVector<T> makeBuffer(uint32_t width, uint32_t height, const std::function<T(uint32_t, uint32_t)> &f)
{
    QVector<T> buffer(static_cast<size_t>(width) * height);
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
            buffer[static_cast<size_t>(y) * width + x] = f(x, y);
    }
    return buffer;
}
} // namespace

void TestLineProfile::testHorizontalLine()
{
    const uint32_t w = 16;
    const uint32_t h = 10;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<uint16_t>(x * 100 + y);
    });

    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(uint16_t), TUSHORT,
                                    QPoint(2, 4), QPoint(9, 4), &pixels);

    QCOMPARE(samples.size(), 8);
    QCOMPARE(pixels.size(), 8);
    for (int i = 0; i < 8; ++i)
    {
        QCOMPARE(pixels.at(i), QPoint(2 + i, 4));
        QCOMPARE(samples.at(i), static_cast<double>((2 + i) * 100 + 4));
    }
}

void TestLineProfile::testVerticalLine()
{
    const uint32_t w = 16;
    const uint32_t h = 10;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<uint16_t>(x * 100 + y);
    });

    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(uint16_t), TUSHORT,
                                    QPoint(5, 1), QPoint(5, 7), &pixels);

    QCOMPARE(samples.size(), 7);
    for (int i = 0; i < 7; ++i)
    {
        QCOMPARE(pixels.at(i), QPoint(5, 1 + i));
        QCOMPARE(samples.at(i), static_cast<double>(5 * 100 + 1 + i));
    }
}

void TestLineProfile::testDiagonalLine()
{
    const uint32_t w = 16;
    const uint32_t h = 10;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<uint16_t>(x * 100 + y);
    });

    // (0,0) -> (3,4): arc length 5, so 6 samples evenly spread along the line.
    const QVector<QPoint> expectedPixels = {QPoint(0, 0), QPoint(1, 1), QPoint(1, 2),
                                            QPoint(2, 2), QPoint(2, 3), QPoint(3, 4)
                                           };
    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(uint16_t), TUSHORT,
                                    QPoint(0, 0), QPoint(3, 4), &pixels);

    QCOMPARE(samples.size(), expectedPixels.size());
    QCOMPARE(pixels, expectedPixels);
    for (int i = 0; i < expectedPixels.size(); ++i)
        QCOMPARE(samples.at(i), static_cast<double>(expectedPixels[i].x() * 100 + expectedPixels[i].y()));
}

void TestLineProfile::testSinglePoint()
{
    const uint32_t w = 16;
    const uint32_t h = 10;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<uint16_t>(x * 100 + y);
    });

    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(uint16_t), TUSHORT,
                                    QPoint(7, 3), QPoint(7, 3), &pixels);

    QCOMPARE(samples.size(), 1);
    QCOMPARE(pixels.size(), 1);
    QCOMPARE(pixels.at(0), QPoint(7, 3));
    QCOMPARE(samples.at(0), static_cast<double>(7 * 100 + 3));
}

void TestLineProfile::testClamping()
{
    const uint32_t w = 8;
    const uint32_t h = 8;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<uint16_t>(x * 100 + y);
    });

    // A line that starts far outside the image and ends outside it too.
    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(uint16_t), TUSHORT,
                                    QPoint(-10, -10), QPoint(20, 3), &pixels);

    QVERIFY(!samples.isEmpty());
    QCOMPARE(samples.size(), pixels.size());
    QCOMPARE(pixels.first(), QPoint(0, 0));
    QCOMPARE(pixels.last(), QPoint(7, 3));
    for (int i = 0; i < pixels.size(); ++i)
    {
        QVERIFY2(pixels[i].x() >= 0 && pixels[i].x() < static_cast<int>(w) &&
                 pixels[i].y() >= 0 && pixels[i].y() < static_cast<int>(h),
                 qPrintable(QString("Sample %1 out of bounds: (%2, %3)").arg(i).arg(pixels[i].x()).arg(pixels[i].y())));
        // Self-consistency: the value must be the buffer value at the reported pixel.
        QCOMPARE(samples.at(i), static_cast<double>(buffer[static_cast<size_t>(pixels[i].y()) * w + pixels[i].x()]));
    }
}

void TestLineProfile::testRgbLuminance()
{
    const uint32_t w = 4;
    const uint32_t h = 4;
    // Planar RGB uint8: all planes zero except (2,2) with R=100, G=50, B=25.
    QVector<uint8_t> buffer(static_cast<size_t>(w) * h * 3, 0);
    const size_t pixel = 2 * w + 2;
    buffer[pixel]          = 100; // R plane
    buffer[w * h + pixel]  = 50;  // G plane
    buffer[2 * w * h + pixel] = 25; // B plane

    const QVector<double> samples = FITSData::sampleLineProfile(buffer.constData(), w, h, 3, sizeof(uint8_t), TBYTE,
                                    QPoint(0, 2), QPoint(3, 2));

    QCOMPARE(samples.size(), 4);
    const double expected = 0.299 * 100.0 + 0.587 * 50.0 + 0.114 * 25.0;
    QVERIFY2(qAbs(samples.at(2) - expected) < 1e-9,
             qPrintable(QString("Expected %1, got %2").arg(expected).arg(samples.at(2))));
    // Every other sample sits on zeroed pixels.
    QCOMPARE(samples.at(0), 0.0);
    QCOMPARE(samples.at(1), 0.0);
    QCOMPARE(samples.at(3), 0.0);
}

void TestLineProfile::testFloatType()
{
    const uint32_t w = 8;
    const uint32_t h = 8;
    const auto buffer = makeBuffer<float>(w, h, [](uint32_t x, uint32_t y)
    {
        return static_cast<float>(x * 1.5f + y * 0.25f);
    });

    QVector<QPoint> pixels;
    const QVector<double> samples = FITSData::sampleLineProfile(reinterpret_cast<const uint8_t *>(buffer.constData()),
                                    w, h, 1, sizeof(float), TFLOAT,
                                    QPoint(1, 1), QPoint(6, 1), &pixels);

    QCOMPARE(samples.size(), 6);
    for (int i = 0; i < 6; ++i)
    {
        // Line runs along y = 1, x = 1..6: buffer index is y * w + x.
        const size_t idx = static_cast<size_t>(w) + 1 + i;
        QCOMPARE(samples.at(i), static_cast<double>(buffer.at(idx)));
    }
}

void TestLineProfile::testEmptyInput()
{
    const uint32_t w = 8;
    const uint32_t h = 8;
    const auto buffer = makeBuffer<uint16_t>(w, h, [](uint32_t, uint32_t)
    {
        return static_cast<uint16_t>(0);
    });
    const uint8_t *data = reinterpret_cast<const uint8_t *>(buffer.constData());

    QVERIFY(FITSData::sampleLineProfile(nullptr, w, h, 1, sizeof(uint16_t), TUSHORT, QPoint(0, 0), QPoint(3, 3)).isEmpty());
    QVERIFY(FITSData::sampleLineProfile(data, 0, h, 1, sizeof(uint16_t), TUSHORT, QPoint(0, 0), QPoint(3, 3)).isEmpty());
    QVERIFY(FITSData::sampleLineProfile(data, w, 0, 1, sizeof(uint16_t), TUSHORT, QPoint(0, 0), QPoint(3, 3)).isEmpty());
    QVERIFY(FITSData::sampleLineProfile(data, w, h, 0, sizeof(uint16_t), TUSHORT, QPoint(0, 0), QPoint(3, 3)).isEmpty());
    QVERIFY(FITSData::sampleLineProfile(data, w, h, 1, 0, TUSHORT, QPoint(0, 0), QPoint(3, 3)).isEmpty());
}

QTEST_GUILESS_MAIN(TestLineProfile)

#include "testlineprofile.moc"