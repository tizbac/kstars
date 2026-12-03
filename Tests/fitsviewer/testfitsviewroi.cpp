/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "../testhelpers.h"

#include "fitsviewer/fitslabel.h"
#include "fitsviewer/fitsview.h"

#include <QtTest>

#include <QRubberBand>

namespace
{
// The mouse coordinates are in widget pixels, while the ROI is stored in image pixels.
int toWidget(int imagePixel, double scale)
{
    return static_cast<int>(std::round(imagePixel * scale));
}

int toImage(int widgetPixel, double scale)
{
    return static_cast<int>(std::round(widgetPixel / scale));
}
}

class TestFitsViewROI : public QObject
{
        Q_OBJECT

    private Q_SLOTS:
        void initTestCase();
        void cleanupTestCase();

        /** @brief A plain left drag draws the ROI only when ROI dragging is enabled */
        void testDragDrawsROI();

        /** @brief The rubber band follows the ROI set from the module */
        void testFixedROIIsDrawn();
};

void TestFitsViewROI::initTestCase()
{
    KTEST_BEGIN();
}

void TestFitsViewROI::cleanupTestCase()
{
    KTEST_END();
}

void TestFitsViewROI::testDragDrawsROI()
{
    FITSView view;
    view.loadFile("roi-selection.fits");

    QTRY_VERIFY(!view.imageData().isNull());
    QTRY_VERIFY(view.imageData()->width() == 128);

    FITSLabel *label = view.findChild<FITSLabel *>();
    QVERIFY(label != nullptr);

    // The Focus and Align views use the select cursor, which does not pan.
    QVERIFY(view.getCursorMode() == FITSView::selectCursor);
    QVERIFY(!view.isROIDragEnabled());

    view.toggleSelectionMode();
    QVERIFY(view.isSelectionRectShown());

    const double scale = view.getCurrentZoom() / 100.0;

    // Without ROI dragging, a left drag leaves the default ROI untouched.
    QTest::mousePress(label, Qt::LeftButton, Qt::NoModifier, QPoint(toWidget(10, scale), toWidget(10, scale)));
    QTest::mouseMove(label, QPoint(toWidget(60, scale), toWidget(60, scale)));
    QTest::mouseRelease(label, Qt::LeftButton, Qt::NoModifier, QPoint(toWidget(60, scale), toWidget(60, scale)));

    QVERIFY(view.getSelectionRegion() != QRect(QPoint(10, 10), QPoint(60, 60)));

    // With ROI dragging enabled, the same drag draws the rectangle.
    view.setROIDragEnabled(true);

    QTest::mousePress(label, Qt::LeftButton, Qt::NoModifier, QPoint(toWidget(10, scale), toWidget(10, scale)));
    QTest::mouseMove(label, QPoint(toWidget(60, scale), toWidget(60, scale)));
    QTest::mouseRelease(label, Qt::LeftButton, Qt::NoModifier, QPoint(toWidget(60, scale), toWidget(60, scale)));

    const QPoint topLeft(toImage(toWidget(10, scale), scale), toImage(toWidget(10, scale), scale));
    const QPoint botRight(toImage(toWidget(60, scale), scale), toImage(toWidget(60, scale), scale));

    QCOMPARE(view.getSelectionRegion(), QRect(topLeft, botRight));
}

void TestFitsViewROI::testFixedROIIsDrawn()
{
    FITSView view;
    view.loadFile("roi-selection.fits");

    QTRY_VERIFY(!view.imageData().isNull());
    QTRY_VERIFY(view.imageData()->width() == 128);

    FITSLabel *label = view.findChild<FITSLabel *>();
    QVERIFY(label != nullptr);

    view.toggleSelectionMode();
    view.processRectangleFixed(32);

    const QRect roi = view.getSelectionRegion();
    QVERIFY(roi.isValid());

    // The rubber band is a child of the image label and must cover the ROI in widget pixels.
    QRubberBand *rubberBand = label->findChild<QRubberBand *>();
    QVERIFY(rubberBand != nullptr);

    const double scale = view.getCurrentZoom() / 100.0;
    const QRect expected(QPoint(static_cast<int>(std::round(roi.topLeft().x() * scale)),
                                static_cast<int>(std::round(roi.topLeft().y() * scale))),
                         QPoint(static_cast<int>(std::round(roi.bottomRight().x() * scale)),
                                static_cast<int>(std::round(roi.bottomRight().y() * scale))));

    QCOMPARE(rubberBand->geometry(), expected);
}

QTEST_MAIN(TestFitsViewROI)

#include "testfitsviewroi.moc"
