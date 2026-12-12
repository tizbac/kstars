/*
    SPDX-FileCopyrightText: 2010 Akarsh Simha <akarsh.simha@kdemail.net>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "skymapgldraw.h"

#include "skyglpainter.h"
#include "skycomponents/skymapcomposite.h"
#include "skymap.h"
#include "kstarsdata.h"
#include "kstars_debug.h"

#include <QPainter>

SkyMapGLDraw::SkyMapGLDraw(SkyMap *sm)
    : QOpenGLWidget(sm)
    , SkyMapDrawAbstract(sm)
{
    setAutoFillBackground(false);
    m_painter = new SkyGLPainter(this, sm);
}

SkyMapGLDraw::~SkyMapGLDraw()
{
    delete m_painter;
}

void SkyMapGLDraw::paintEvent(QPaintEvent *e)
{
    // QOpenGLWidget::paintEvent() sets up the context and calls paintGL(); the override only
    // exists to satisfy SkyMapDrawAbstract's pure virtual paintEvent().
    QOpenGLWidget::paintEvent(e);
}

void SkyMapGLDraw::initializeGL()
{
    // The painter creates its shaders and buffers lazily, once a context is current.
}

void SkyMapGLDraw::resizeGL(int width, int height)
{
    Q_UNUSED(width)
    Q_UNUSED(height)
    // The viewport is set from the widget size in SkyGLPainter::begin().
}

void SkyMapGLDraw::paintGL()
{
    // This machinery prevents multiple concurrent paint events / recursive paint events.
    if (m_DrawLock)
    {
        qCDebug(KSTARS) << "Prevented a recursive / concurrent draw!";
        return;
    }
    setDrawLock(true);

    if (m_painter && m_painter->initialize())
    {
        m_SkyMap->setupProjector();

        m_painter->begin();
        m_painter->drawSkyBackground();
        m_KStarsData->skyComposite()->draw(m_painter);
        m_painter->end();

        // Labels and interface overlays are composited with QPainter on top of the GL scene.
        QPainter p(this);
        drawOverlays(p);
        p.end();
    }

    setDrawLock(false);
}