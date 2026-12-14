/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "opsview.h"

#include "Options.h"
#include "skymap.h"

OpsView::OpsView(QWidget *parent) : QFrame(parent), Ui::OpsView()
{
    setupUi(this);

    openGLSkyMapCB->setChecked(Options::useOpenGLSkyMap());
    connect(openGLSkyMapCB, &QCheckBox::toggled, this, &OpsView::slotToggleOpenGLSkyMap);

    keepStarsWhileMovingCB->setChecked(Options::keepStarsWhileMoving());
    connect(keepStarsWhileMovingCB, &QCheckBox::toggled, this, &OpsView::slotToggleKeepStarsWhileMoving);
}

void OpsView::slotToggleKeepStarsWhileMoving(bool enabled)
{
    Options::setKeepStarsWhileMoving(enabled);
    Options::self()->save();
    if (SkyMap::Instance())
        SkyMap::Instance()->forceUpdate();
}

void OpsView::slotToggleOpenGLSkyMap(bool enabled)
{
    Options::setUseOpenGLSkyMap(enabled);
    Options::self()->save();

    // The backend swap recreates the skymap drawing widget; apply it right away instead of
    // waiting for the dialog's Apply button.
    if (SkyMap::Instance())
        SkyMap::Instance()->slotUpdateRenderMode();
}