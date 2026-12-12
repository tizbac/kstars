/*
    SPDX-FileCopyrightText: 2010 Akarsh Simha <akarsh.simha@kdemail.net>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef SKYMAPGLDRAW_H_
#define SKYMAPGLDRAW_H_

#include "skymapdrawabstract.h"

#include <QOpenGLWidget>

class SkyGLPainter;

/**
 * @brief Draws the SkyMap with OpenGL (core profile) instead of the QPainter backend.
 *
 * The sky itself — stars, catalog objects, lines, planets and the ground — is rendered by
 * @ref SkyGLPainter through GLSL shaders. Labels and interface overlays (FOV symbols,
 * telescope markers, the zoom box) are composited with QPainter on top, like in the
 * QPainter backend.
 *
 * Mouse and wheel events are not handled here: they propagate to the @ref SkyMap as they do
 * for @ref SkyMapQDraw.
 */
class SkyMapGLDraw : public QOpenGLWidget, public SkyMapDrawAbstract
{
        Q_OBJECT

    public:
        /**
         * @brief Constructor.
         * @param sm The SkyMap this widget draws for.
         */
        explicit SkyMapGLDraw(SkyMap *sm);

        ~SkyMapGLDraw() override;

    protected:
        /// Satisfies SkyMapDrawAbstract's contract; QOpenGLWidget::paintEvent drives paintGL().
        void paintEvent(QPaintEvent *e) override;
        void initializeGL() override;
        void resizeGL(int width, int height) override;
        void paintGL() override;

    private:
        SkyGLPainter *m_painter { nullptr };
};

#endif // SKYMAPGLDRAW_H_