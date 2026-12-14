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
        /// Ground polygons repeat the junction vertices between the horizon arc and the closing
        /// circumference arc; ear clipping used to stall and leave the centre unfilled.
        void testGroundPolygonDuplicateJunction();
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

void TestPolygonTriangulation::testGroundPolygonDuplicateJunction()
{
    // Ground polygon from a low-zoom, tilted-down view: the horizon arc and the closing
    // circumference arc share their junction vertices (duplicated points around the rim).
    const QVector<QPointF> polygon {
        { 101.0, 609.5 }, { 104.9, 616.8 }, { 108.9, 624.1 }, { 113.0, 631.2 }, { 117.2, 638.3 }, { 121.5, 645.3 },
        { 125.9, 652.2 }, { 130.4, 659.0 }, { 135.0, 665.7 }, { 139.8, 672.3 }, { 144.6, 678.8 }, { 149.4, 685.2 },
        { 154.4, 691.6 }, { 159.5, 697.8 }, { 164.7, 704.0 }, { 169.9, 710.1 }, { 175.2, 716.1 }, { 180.6, 722.0 },
        { 186.1, 727.8 }, { 191.7, 733.5 }, { 197.3, 739.2 }, { 203.1, 744.8 }, { 208.9, 750.2 }, { 214.7, 755.6 },
        { 220.7, 760.9 }, { 226.7, 766.1 }, { 232.7, 771.3 }, { 238.9, 776.3 }, { 245.1, 781.3 }, { 251.4, 786.2 },
        { 257.7, 791.0 }, { 264.1, 795.7 }, { 270.5, 800.4 }, { 277.1, 804.9 }, { 283.6, 809.4 }, { 290.3, 813.8 },
        { 296.9, 818.1 }, { 303.7, 822.3 }, { 310.5, 826.4 }, { 317.3, 830.5 }, { 324.2, 834.5 }, { 331.2, 838.4 },
        { 338.1, 842.2 }, { 345.2, 845.9 }, { 352.3, 849.6 }, { 359.4, 853.2 }, { 366.6, 856.7 }, { 373.8, 860.1 },
        { 381.0, 863.4 }, { 388.3, 866.7 }, { 395.7, 869.9 }, { 403.0, 873.0 }, { 410.5, 876.0 }, { 417.9, 878.9 },
        { 425.4, 881.8 }, { 432.9, 884.5 }, { 440.5, 887.2 }, { 448.0, 889.9 }, { 455.7, 892.4 }, { 463.3, 894.9 },
        { 471.0, 897.2 }, { 478.7, 899.5 }, { 486.4, 901.8 }, { 494.2, 903.9 }, { 501.9, 906.0 }, { 509.7, 908.0 },
        { 517.6, 909.9 }, { 525.4, 911.7 }, { 533.3, 913.5 }, { 541.2, 915.1 }, { 549.1, 916.7 }, { 557.0, 918.3 },
        { 565.0, 919.7 }, { 572.9, 921.1 }, { 580.9, 922.4 }, { 588.9, 923.6 }, { 596.9, 924.7 }, { 605.0, 925.7 },
        { 613.0, 926.7 }, { 621.0, 927.6 }, { 629.1, 928.4 }, { 637.2, 929.2 }, { 645.2, 929.8 }, { 653.3, 930.4 },
        { 661.4, 930.9 }, { 669.5, 931.3 }, { 677.6, 931.7 }, { 685.7, 932.0 }, { 693.8, 932.2 }, { 701.9, 932.3 },
        { 710.0, 932.3 }, { 718.1, 932.3 }, { 726.2, 932.2 }, { 734.3, 932.0 }, { 742.4, 931.7 }, { 750.5, 931.3 },
        { 758.6, 930.9 }, { 766.7, 930.4 }, { 774.8, 929.8 }, { 782.8, 929.2 }, { 790.9, 928.4 }, { 799.0, 927.6 },
        { 807.0, 926.7 }, { 815.0, 925.7 }, { 823.1, 924.7 }, { 831.1, 923.6 }, { 839.1, 922.4 }, { 847.1, 921.1 },
        { 855.0, 919.7 }, { 863.0, 918.3 }, { 870.9, 916.7 }, { 878.8, 915.1 }, { 886.7, 913.5 }, { 894.6, 911.7 },
        { 902.4, 909.9 }, { 910.3, 908.0 }, { 918.1, 906.0 }, { 925.8, 903.9 }, { 933.6, 901.8 }, { 941.3, 899.5 },
        { 949.0, 897.2 }, { 956.7, 894.9 }, { 964.3, 892.4 }, { 972.0, 889.9 }, { 979.5, 887.2 }, { 987.1, 884.5 },
        { 994.6, 881.8 }, { 1002.1, 878.9 }, { 1009.5, 876.0 }, { 1017.0, 873.0 }, { 1024.3, 869.9 },
        { 1031.7, 866.7 }, { 1039.0, 863.4 }, { 1046.2, 860.1 }, { 1053.4, 856.7 }, { 1060.6, 853.2 },
        { 1067.7, 849.6 }, { 1074.8, 845.9 }, { 1081.9, 842.2 }, { 1088.8, 838.4 }, { 1095.8, 834.5 },
        { 1102.7, 830.5 }, { 1109.5, 826.4 }, { 1116.3, 822.3 }, { 1123.1, 818.1 }, { 1129.7, 813.8 },
        { 1136.4, 809.4 }, { 1142.9, 804.9 }, { 1149.5, 800.4 }, { 1155.9, 795.7 }, { 1162.3, 791.0 },
        { 1168.6, 786.2 }, { 1174.9, 781.3 }, { 1181.1, 776.3 }, { 1187.3, 771.3 }, { 1193.3, 766.1 },
        { 1199.3, 760.9 }, { 1205.3, 755.6 }, { 1211.1, 750.2 }, { 1216.9, 744.8 }, { 1222.7, 739.2 },
        { 1228.3, 733.5 }, { 1233.9, 727.8 }, { 1239.4, 722.0 }, { 1244.8, 716.1 }, { 1250.1, 710.1 },
        { 1255.3, 704.0 }, { 1260.5, 697.8 }, { 1265.6, 691.6 }, { 1270.6, 685.2 }, { 1275.4, 678.8 },
        { 1280.2, 672.3 }, { 1285.0, 665.7 }, { 1289.6, 659.0 }, { 1294.1, 652.2 }, { 1298.5, 645.3 },
        { 1302.8, 638.3 }, { 1307.0, 631.2 }, { 1311.1, 624.1 }, { 1315.1, 616.8 }, { 1319.0, 609.5 },
        { 1319.0, 609.5 }, { 1318.9, 620.1 }, { 1318.6, 630.8 }, { 1318.1, 641.4 }, { 1317.5, 652.0 },
        { 1316.6, 662.6 }, { 1315.6, 673.2 }, { 1314.4, 683.7 }, { 1313.0, 694.3 }, { 1311.5, 704.8 },
        { 1309.7, 715.2 }, { 1307.8, 725.7 }, { 1305.7, 736.1 }, { 1303.4, 746.5 }, { 1300.9, 756.8 },
        { 1298.2, 767.1 }, { 1295.4, 777.4 }, { 1292.4, 787.5 }, { 1289.2, 797.7 }, { 1285.8, 807.8 },
        { 1282.2, 817.8 }, { 1278.5, 827.7 }, { 1274.6, 837.6 }, { 1270.6, 847.4 }, { 1266.3, 857.2 },
        { 1261.9, 866.9 }, { 1257.3, 876.5 }, { 1252.6, 886.0 }, { 1247.7, 895.4 }, { 1242.6, 904.7 },
        { 1237.4, 914.0 }, { 1232.0, 923.1 }, { 1226.4, 932.2 }, { 1220.7, 941.2 }, { 1214.9, 950.0 },
        { 1208.8, 958.8 }, { 1202.7, 967.4 }, { 1196.3, 976.0 }, { 1189.9, 984.4 }, { 1183.3, 992.7 },
        { 1176.5, 1000.9 }, { 1169.6, 1009.0 }, { 1162.5, 1017.0 }, { 1155.4, 1024.8 }, { 1148.0, 1032.5 },
        { 1140.6, 1040.1 }, { 1133.0, 1047.5 }, { 1125.3, 1054.9 }, { 1117.5, 1062.0 }, { 1109.5, 1069.1 },
        { 1101.4, 1076.0 }, { 1093.2, 1082.8 }, { 1084.9, 1089.4 }, { 1076.5, 1095.8 }, { 1067.9, 1102.2 },
        { 1059.3, 1108.3 }, { 1050.5, 1114.4 }, { 1041.7, 1120.2 }, { 1032.7, 1125.9 }, { 1023.6, 1131.5 },
        { 1014.5, 1136.9 }, { 1005.2, 1142.1 }, { 995.9, 1147.2 }, { 986.5, 1152.1 }, { 977.0, 1156.8 },
        { 967.4, 1161.4 }, { 957.7, 1165.8 }, { 947.9, 1170.1 }, { 938.1, 1174.1 }, { 928.2, 1178.0 },
        { 918.3, 1181.7 }, { 908.3, 1185.3 }, { 898.2, 1188.7 }, { 888.0, 1191.9 }, { 877.9, 1194.9 },
        { 867.6, 1197.7 }, { 857.3, 1200.4 }, { 847.0, 1202.9 }, { 836.6, 1205.2 }, { 826.2, 1207.3 },
        { 815.7, 1209.2 }, { 805.3, 1211.0 }, { 794.8, 1212.5 }, { 784.2, 1213.9 }, { 773.7, 1215.1 },
        { 763.1, 1216.1 }, { 752.5, 1217.0 }, { 741.9, 1217.6 }, { 731.3, 1218.1 }, { 720.6, 1218.4 },
        { 710.0, 1218.5 }, { 699.4, 1218.4 }, { 688.7, 1218.1 }, { 678.1, 1217.6 }, { 667.5, 1217.0 },
        { 656.9, 1216.1 }, { 646.3, 1215.1 }, { 635.8, 1213.9 }, { 625.2, 1212.5 }, { 614.7, 1211.0 },
        { 604.3, 1209.2 }, { 593.8, 1207.3 }, { 583.4, 1205.2 }, { 573.0, 1202.9 }, { 562.7, 1200.4 },
        { 552.4, 1197.7 }, { 542.1, 1194.9 }, { 532.0, 1191.9 }, { 521.8, 1188.7 }, { 511.7, 1185.3 },
        { 501.7, 1181.7 }, { 491.8, 1178.0 }, { 481.9, 1174.1 }, { 472.1, 1170.1 }, { 462.3, 1165.8 },
        { 452.6, 1161.4 }, { 443.0, 1156.8 }, { 433.5, 1152.1 }, { 424.1, 1147.2 }, { 414.8, 1142.1 },
        { 405.5, 1136.9 }, { 396.4, 1131.5 }, { 387.3, 1125.9 }, { 378.3, 1120.2 }, { 369.5, 1114.4 },
        { 360.7, 1108.3 }, { 352.1, 1102.2 }, { 343.5, 1095.8 }, { 335.1, 1089.4 }, { 326.8, 1082.8 },
        { 318.6, 1076.0 }, { 310.5, 1069.1 }, { 302.5, 1062.0 }, { 294.7, 1054.9 }, { 287.0, 1047.5 },
        { 279.4, 1040.1 }, { 272.0, 1032.5 }, { 264.6, 1024.8 }, { 257.5, 1017.0 }, { 250.4, 1009.0 },
        { 243.5, 1000.9 }, { 236.7, 992.7 }, { 230.1, 984.4 }, { 223.7, 976.0 }, { 217.3, 967.4 },
        { 211.2, 958.8 }, { 205.1, 950.0 }, { 199.3, 941.2 }, { 193.6, 932.2 }, { 188.0, 923.1 }, { 182.6, 914.0 },
        { 177.4, 904.7 }, { 172.3, 895.4 }, { 167.4, 886.0 }, { 162.7, 876.5 }, { 158.1, 866.9 }, { 153.7, 857.2 },
        { 149.4, 847.4 }, { 145.4, 837.6 }, { 141.5, 827.7 }, { 137.8, 817.8 }, { 134.2, 807.8 }, { 130.8, 797.7 },
        { 127.6, 787.5 }, { 124.6, 777.4 }, { 121.8, 767.1 }, { 119.1, 756.8 }, { 116.6, 746.5 }, { 114.3, 736.1 },
        { 112.2, 725.7 }, { 110.3, 715.2 }, { 108.5, 704.8 }, { 107.0, 694.3 }, { 105.6, 683.7 }, { 104.4, 673.2 },
        { 103.4, 662.6 }, { 102.5, 652.0 }, { 101.9, 641.4 }, { 101.4, 630.8 }, { 101.1, 620.1 }, { 101.0, 609.5 },
    };

    const QVector<QVector<QPointF>> triangles = triangulatePolygon(polygon);
    const double expected = polygonArea(polygon);
    const double got = triangulationArea(triangles);
    QVERIFY2(qAbs(got - expected) <= expected * 1e-4,
             qPrintable(QStringLiteral("triangulated %1 of %2 (ratio %3)").arg(got).arg(expected)
                            .arg(got / expected)));
    // The cleaned polygon has 360 vertices and must be covered by 358 triangles.
    QCOMPARE(triangles.size(), 358);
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