/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "ekos/focus/bahtinovcollimator.h"

#include <QtGlobal>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtTest/QTest>
#else
#include <QTest>
#endif

#include <cmath>
#include <vector>

#include <opencv2/opencv.hpp>

class TestBahtinovCollimator : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void testZeroError();
        void testSignedErrorMagnitude();
        void testDetectsSyntheticLines();
        void testDetectsRealisticPattern();
        void testRejectsEmptyRegion();
        void testRejectsParallelOuterLines();
};

#include "test_bahtinovcollimator.moc"

static void drawBahtinovLine(cv::Mat &img, double angleRadians, double offset)
{
    const double cx = (img.cols - 1) / 2.0;
    const double cy = (img.rows - 1) / 2.0;
    const double radius = std::min(cx, cy);
    const double s = std::sin(angleRadians);
    const double c = std::cos(angleRadians);

    cv::Point p1(static_cast<int>(cx - offset * s - radius * c),
                 static_cast<int>(cy + offset * c - radius * s));
    cv::Point p2(static_cast<int>(cx - offset * s + radius * c),
                 static_cast<int>(cy + offset * c + radius * s));

    cv::line(img, p1, p2, 255, 3);
}

void TestBahtinovCollimator::testZeroError()
{
    const double pi = std::acos(-1.0);
    std::vector<double> angles = {pi / 6.0, pi / 3.0, pi / 2.0};
    std::vector<double> offsets = {0.0, 0.0, 0.0};

    auto result = Ekos::BahtinovCollimator::focusError(angles, offsets, 128, 128);

    QVERIFY(result.valid);
    QVERIFY(qAbs(result.error) < 1e-6);
}

void TestBahtinovCollimator::testSignedErrorMagnitude()
{
    const double pi = std::acos(-1.0);
    std::vector<double> angles = {pi / 6.0, pi / 3.0, pi / 2.0};
    std::vector<double> offsets = {0.0, 10.0, 0.0};

    auto result = Ekos::BahtinovCollimator::focusError(angles, offsets, 128, 128);

    QVERIFY(result.valid);
    QVERIFY(qAbs(qAbs(result.error) - 10.0) < 1e-6);
}

void TestBahtinovCollimator::testDetectsSyntheticLines()
{
    const double pi = std::acos(-1.0);
    cv::Mat img(128, 128, CV_8UC1, cv::Scalar(0));

    drawBahtinovLine(img, pi / 6.0, 0.0);
    drawBahtinovLine(img, pi / 3.0, 10.0);
    drawBahtinovLine(img, pi / 2.0, 0.0);

    auto result = Ekos::BahtinovCollimator::analyzeMat(img);

    QVERIFY2(result.valid, result.message.toStdString().c_str());
    QVERIFY(result.angles.size() == 3);
    QVERIFY(qAbs(qAbs(result.error) - 10.0) < 2.0);
}

void TestBahtinovCollimator::testDetectsRealisticPattern()
{
    const double pi = std::acos(-1.0);
    const int size = 256;
    cv::Mat img(size, size, CV_8UC1, cv::Scalar(0));

    // A saturated star core, like a real Bahtinov frame.
    cv::circle(img, cv::Point(size / 2, size / 2), 8, cv::Scalar(255), -1);

    // The three diffraction lines of a Bahtinov mask. The middle line is the one
    // whose angle lies between the other two, and it is displaced by 12 pixels.
    drawBahtinovLine(img, 45.0 * pi / 180.0, 0.0);
    drawBahtinovLine(img, 28.0 * pi / 180.0, 12.0);
    drawBahtinovLine(img, 8.0 * pi / 180.0, 0.0);

    auto result = Ekos::BahtinovCollimator::analyzeMat(img);

    QVERIFY2(result.valid, result.message.toStdString().c_str());
    QVERIFY(result.angles.size() == 3);
    QVERIFY(qAbs(qAbs(result.error) - 12.0) < 3.0);
}

void TestBahtinovCollimator::testRejectsEmptyRegion()
{
    cv::Mat img(64, 64, CV_8UC1, cv::Scalar(0));
    auto result = Ekos::BahtinovCollimator::analyzeMat(img);

    QVERIFY(!result.valid);
    QVERIFY(!result.message.isEmpty());
}

void TestBahtinovCollimator::testRejectsParallelOuterLines()
{
    std::vector<double> angles = {0.0, 30.0, 0.0};
    std::vector<double> offsets = {0.0, 10.0, 0.0};

    auto result = Ekos::BahtinovCollimator::focusError(angles, offsets, 128, 128);

    QVERIFY(!result.valid);
    QVERIFY(!result.message.isEmpty());
}

QTEST_GUILESS_MAIN(TestBahtinovCollimator)
