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
