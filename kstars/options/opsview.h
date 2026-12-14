/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "ui_opsview.h"

#include <QFrame>

/**
 * @brief Settings page for sky map rendering options.
 *
 * Hosts the experimental OpenGL core-profile skymap backend switch; the toggle applies
 * live by recreating the skymap drawing widget.
 */
class OpsView : public QFrame, public Ui::OpsView
{
        Q_OBJECT

    public:
        explicit OpsView(QWidget *parent = nullptr);
        virtual ~OpsView() override = default;

    private Q_SLOTS:
        void slotToggleOpenGLSkyMap(bool enabled);
        void slotToggleKeepStarsWhileMoving(bool enabled);
};