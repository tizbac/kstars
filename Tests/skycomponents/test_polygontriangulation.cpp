/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "skyglpainter.h"

#include <QtTest>

#include <QPointF>
#include <QVector>

/**
 * The OpenGL skymap backend has no fixed-function polygon filling, so concave regions such as
 * the ground below the horizon are ear-clipped on the CPU. These tests check that the
 * triangulation preserves the polygon area and produces the expected number of triangles for
 * convex, concave and degenerate input, in both windings.
 */
class TestPolygonTriangulation : public QObject
{
        Q_OBJECT

    private slots:
        void testTriangle();
        void testConvexSquare();
        void testConcaveLShape();
        void testWindingDirection();
        void testDegenerateInput();
        void testAreaPreservation_data();
        void testAreaPreservation();

    private:
        /// Absolute shoelace area of a simple polygon.
        static double polygonArea(const QVector<QPointF> &polygon);
        /// Total area of a triangle list.
        static double triangulationArea(const QVector<QVector<QPointF>> &triangles);
};

double TestPolygonTriangulation::polygonArea(const QVector<QPointF> &polygon)
{
    double area2 = 0.0;
    const int count = polygon.size();
    for (int i = 0; i < count; ++i)
    {
        const QPointF &a = polygon[i];
        const QPointF &b = polygon[(i + 1) % count];
        area2 += a.x() * b.y() - b.x() * a.y();
    }
    return std::fabs(area2) / 2.0;
}

double TestPolygonTriangulation::triangulationArea(const QVector<QVector<QPointF>> &triangles)
{
    double area = 0.0;
    for (const QVector<QPointF> &triangle : triangles)
    {
        if (triangle.size() != 3)
            continue;

        const QPointF &a = triangle[0];
        const QPointF &b = triangle[1];
        const QPointF &c = triangle[2];
        area += std::fabs((b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x())) / 2.0;
    }
    return area;
}

void TestPolygonTriangulation::testTriangle()
{
    const QVector<QPointF> polygon { { 0, 0 }, { 10, 0 }, { 0, 10 } };
    const QVector<QVector<QPointF>> triangles = triangulatePolygon(polygon);

    QCOMPARE(triangles.size(), 1);
    QVERIFY(qAbs(triangulationArea(triangles) - polygonArea(polygon)) < 1e-6);
}

void TestPolygonTriangulation::testConvexSquare()
{
    const QVector<QPointF> polygon { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    const QVector<QVector<QPointF>> triangles = triangulatePolygon(polygon);

    QCOMPARE(triangles.size(), 2);
    QVERIFY(qAbs(triangulationArea(triangles) - polygonArea(polygon)) < 1e-6);
}

void TestPolygonTriangulation::testConcaveLShape()
{
    // A 10x10 square with a 5x5 corner removed: 75 square units, 4 triangles.
    const QVector<QPointF> polygon { { 0, 0 }, { 10, 0 }, { 10, 5 }, { 5, 5 }, { 5, 10 }, { 0, 10 } };
    const QVector<QVector<QPointF>> triangles = triangulatePolygon(polygon);

    QCOMPARE(triangles.size(), 4);
    QVERIFY(qAbs(triangulationArea(triangles) - polygonArea(polygon)) < 1e-6);
}

void TestPolygonTriangulation::testWindingDirection()
{
    const QVector<QPointF> clockwise { { 0, 0 }, { 10, 0 }, { 10, 10 }, { 0, 10 } };
    QVector<QPointF> counterClockwise = clockwise;
    std::reverse(counterClockwise.begin(), counterClockwise.end());

    const QVector<QVector<QPointF>> trianglesCW = triangulatePolygon(clockwise);
    const QVector<QVector<QPointF>> trianglesCCW = triangulatePolygon(counterClockwise);

    QCOMPARE(trianglesCW.size(), 2);
    QCOMPARE(trianglesCCW.size(), 2);
    QVERIFY(qAbs(triangulationArea(trianglesCW) - triangulationArea(trianglesCCW)) < 1e-6);
    QVERIFY(qAbs(triangulationArea(trianglesCW) - polygonArea(clockwise)) < 1e-6);
}

void TestPolygonTriangulation::testDegenerateInput()
{
    // Fewer than three vertices: nothing to triangulate.
    QVERIFY(triangulatePolygon(QVector<QPointF> {}).isEmpty());
    QVERIFY(triangulatePolygon(QVector<QPointF> { { 0, 0 } }).isEmpty());
    QVERIFY(triangulatePolygon(QVector<QPointF> { { 0, 0 }, { 1, 1 } }).isEmpty());

    // Collinear vertices: no crash, and no area is invented.
    const QVector<QPointF> collinear { { 0, 0 }, { 1, 1 }, { 2, 2 }, { 3, 3 } };
    const QVector<QVector<QPointF>> triangles = triangulatePolygon(collinear);
    QVERIFY(triangulationArea(triangles) < 1e-6);
}

void TestPolygonTriangulation::testAreaPreservation_data()
{
    QTest::addColumn<QVector<QPointF>>("polygon");

    // A five-pointed star: strongly concave, star-shaped.
    QVector<QPointF> star;
    for (int i = 0; i < 10; ++i)
    {
        const double angle = i * M_PI / 5.0;
        const double radius = (i % 2 == 0) ? 10.0 : 4.0;
        star << QPointF(radius * std::cos(angle), radius * std::sin(angle));
    }
    QTest::newRow("star") << star;

    // A comb: a base rectangle with eight teeth cut into the top edge.
    const QVector<QPointF> comb { { 0, 0 },
        { 24, 0 },
        { 24, 10 },
        { 21, 4 },
        { 18, 10 },
        { 15, 4 },
        { 12, 10 },
        { 9, 4 },
        { 6, 10 },
        { 3, 4 },
        { 0, 10 } };
    QTest::newRow("comb") << comb;

    // An L shape at an offset, with fractional coordinates.
    const QVector<QPointF> lShape { { 100.5, 200.25 }, { 130.75, 200.5 }, { 130.5, 215.75 },
        { 115.25, 215.5 }, { 115.5, 230.75 }, { 100.25, 230.5 } };
    QTest::newRow("offset L") << lShape;
}

void TestPolygonTriangulation::testAreaPreservation()
{
    QFETCH(QVector<QPointF>, polygon);

    const QVector<QVector<QPointF>> triangles = triangulatePolygon(polygon);

    QCOMPARE(triangles.size(), polygon.size() - 2);
    for (const QVector<QPointF> &triangle : triangles)
        QCOMPARE(triangle.size(), 3);

    QVERIFY2(qAbs(triangulationArea(triangles) - polygonArea(polygon)) < 1e-3,
             qPrintable(QStringLiteral("triangulated area %1 != polygon area %2")
                        .arg(triangulationArea(triangles))
                        .arg(polygonArea(polygon))));
}

QTEST_MAIN(TestPolygonTriangulation)

#include "test_polygontriangulation.moc"