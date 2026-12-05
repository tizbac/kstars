/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "artificialflat.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QQuickWidget;
class Q3DSurfaceWidgetItem;
class QSurface3DSeries;

/**
 * @brief 3D surface view of an artificial flat.
 *
 * Shows the flat's intensity as a Qt Graphs surface — X is the pixel column, Y the intensity
 * and Z the pixel row — so the illumination/sensitivity structure the flat corrects (vignetting,
 * gradients, interpolation seams) can be inspected in three dimensions. Requires Qt Graphs
 * (HAVE_QTGRAPHS); colour flats can be viewed per channel or as luminance.
 */
class Flat3DViewer : public QDialog
{
        Q_OBJECT

    public:
        explicit Flat3DViewer(QWidget *parent = nullptr);

        /**
         * @brief Show a flat as a 3D surface.
         * @param result A computed artificial flat
         * @param channel For a colour flat: 0..2 selects R/G/B, -1 (default) shows luminance;
         *        ignored for mono flats
         */
        void setFlat(const ArtificialFlatResult &result, int channel = -1);

    public Q_SLOTS:
        void changeChannel();

    private:
        void rebuild();

        QQuickWidget *m_container { nullptr };
        Q3DSurfaceWidgetItem *m_graph { nullptr };
        QSurface3DSeries *m_series { nullptr };
        QComboBox *m_channelBox { nullptr };
        QLabel *m_infoLabel { nullptr };

        ArtificialFlatResult m_result;
        int m_channel { -1 };
};