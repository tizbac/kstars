/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "test_mountmodel_reorder.h"
#include "../../testhelpers.h"

#include "ekos/align/mountmodel.h"

#include "kstarsdata.h"

#include <QtTest>

void TestMountModelReorder::initTestCase()
{
    // The Mount Model Tool builds its star list from the catalog, so a fully
    // initialised KStarsData is needed before the dialog is created.
    KTEST_BEGIN();

    KStarsData *data = KStarsData::Create();
    QVERIFY2(data != nullptr, "KStarsData::Create() returned null");
    QVERIFY2(data->initialize(), "KStarsData::initialize() failed");
}

void TestMountModelReorder::cleanupTestCase()
{
    KTEST_END();
}

void TestMountModelReorder::testHeaderDragMovesPoints()
{
    Ekos::MountModel model(nullptr);

    for (int i = 0; i < 3; ++i)
        model.slotAddAlignPoint();

    for (int i = 0; i < 3; ++i)
        model.alignTable->setItem(i, 0, new QTableWidgetItem(QString("point %1").arg(i + 1)));

    // Dragging the vertical header emits sectionMoved(). The alignment point stored in the
    // table has to follow the header section, otherwise the order of the points no longer
    // matches the order the tool runs them in.
    model.alignTable->verticalHeader()->moveSection(0, 2);

    QVERIFY(model.alignTable->item(0, 0) != nullptr);
    QVERIFY(model.alignTable->item(1, 0) != nullptr);
    QVERIFY(model.alignTable->item(2, 0) != nullptr);

    QVERIFY(model.alignTable->item(2, 0)->text() == "point 1");
    QVERIFY(model.alignTable->item(1, 0)->text() == "point 2");
    QVERIFY(model.alignTable->item(0, 0)->text() == "point 3");
}

QTEST_MAIN(TestMountModelReorder)
