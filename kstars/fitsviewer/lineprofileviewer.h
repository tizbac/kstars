/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QDialog>
#include <QPoint>
#include <QVector>

class QCustomPlot;
class QCPGraph;
class QLabel;
class QPushButton;

/**
 * @brief Plots the intensity profile sampled along a line dragged in the FITS viewer.
 *
 * X is the sample index along the line — 0 at the line's start point (the dot drawn on the
 * image) and max at its end (the arrowhead) — and Y is the pixel intensity in the image's
 * native data units. The main use is quick uncalibrated spectrography: drag across a
 * spectrum and read the peaks off the plot.
 */
class LineProfileViewer : public QDialog
{
        Q_OBJECT

    public:
        explicit LineProfileViewer(QWidget *parent = nullptr);

        /**
         * @brief Plot a new profile, replacing whatever is shown.
         * @param samples Intensity values, one per pixel along the line
         * @param start Line start point in image pixels (plot X = 0)
         * @param end Line end point in image pixels (plot X = max)
         * @param samplePixels Sampled pixel coordinate per value, when known (used by the CSV export)
         */
        void setProfile(const QVector<double> &samples, const QPoint &start, const QPoint &end,
                        const QVector<QPoint> &samplePixels = QVector<QPoint>());

    private Q_SLOTS:
        void exportCsv();

    private:
        QCustomPlot *m_plot { nullptr };
        QCPGraph *m_graph { nullptr };
        QLabel *m_infoLabel { nullptr };
        QPushButton *m_exportButton { nullptr };

        QVector<double> m_samples;
        QVector<QPoint> m_samplePixels;
        QPoint m_start;
        QPoint m_end;
};