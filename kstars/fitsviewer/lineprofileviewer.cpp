/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "lineprofileviewer.h"

#include "qcustomplot.h"

#include <KLocalizedString>
#include <KMessageBox>

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

LineProfileViewer::LineProfileViewer(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(i18nc("@title:window", "Line Profile"));
    resize(700, 400);

    m_plot = new QCustomPlot(this);
    // Dark theme, same as the FITS histogram view.
    m_plot->setBackground(QBrush(Qt::black));

    m_plot->xAxis->setBasePen(QPen(Qt::white, 1));
    m_plot->yAxis->setBasePen(QPen(Qt::white, 1));
    m_plot->xAxis->setTickPen(QPen(Qt::white, 1));
    m_plot->yAxis->setTickPen(QPen(Qt::white, 1));
    m_plot->xAxis->setSubTickPen(QPen(Qt::white, 1));
    m_plot->yAxis->setSubTickPen(QPen(Qt::white, 1));
    m_plot->xAxis->setTickLabelColor(Qt::white);
    m_plot->yAxis->setTickLabelColor(Qt::white);
    m_plot->xAxis->setLabelColor(Qt::white);
    m_plot->yAxis->setLabelColor(Qt::white);
    m_plot->xAxis->grid()->setPen(QPen(QColor(140, 140, 140), 1, Qt::DotLine));
    m_plot->yAxis->grid()->setPen(QPen(QColor(140, 140, 140), 1, Qt::DotLine));
    m_plot->xAxis->grid()->setSubGridPen(QPen(QColor(80, 80, 80), 1, Qt::DotLine));
    m_plot->yAxis->grid()->setSubGridPen(QPen(QColor(80, 80, 80), 1, Qt::DotLine));
    m_plot->xAxis->grid()->setZeroLinePen(Qt::NoPen);
    m_plot->yAxis->grid()->setZeroLinePen(Qt::NoPen);

    m_graph = m_plot->addGraph();
    // Yellow like the arrow drawn on the image, so both ends of the plot can be related
    // to the direction the line was measured in.
    m_graph->setPen(QPen(QColor(255, 220, 0), 1.5));
    m_plot->xAxis->setLabel(i18n("Pixel along line"));
    m_plot->yAxis->setLabel(i18n("Intensity"));

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);
    m_infoLabel->setText(i18n("Drag a line on the image (Line Profile tool) to plot its intensity profile."));

    m_exportButton = new QPushButton(i18n("Save CSV..."), this);
    m_exportButton->setEnabled(false);
    connect(m_exportButton, &QPushButton::clicked, this, &LineProfileViewer::exportCsv);

    auto *buttonLayout = new QHBoxLayout;
    buttonLayout->addStretch();
    buttonLayout->addWidget(m_exportButton);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_plot);
    layout->addWidget(m_infoLabel);
    layout->addLayout(buttonLayout);
}

void LineProfileViewer::setProfile(const QVector<double> &samples, const QPoint &start, const QPoint &end,
                                   const QVector<QPoint> &samplePixels)
{
    m_samples      = samples;
    m_samplePixels = samplePixels;
    m_start        = start;
    m_end          = end;

    if (m_samples.isEmpty())
    {
        m_exportButton->setEnabled(false);
        m_infoLabel->setText(i18n("No intensity data available for this line."));
        m_plot->replot();
        return;
    }

    QVector<double> keys(m_samples.size());
    for (int i = 0; i < m_samples.size(); ++i)
        keys[i] = i;

    m_graph->setData(keys, m_samples);
    // Show the individual samples as points when there are only a few of them.
    m_graph->setScatterStyle(m_samples.size() <= 150
                             ? QCPScatterStyle(QCPScatterStyle::ssCircle, 5)
                             : QCPScatterStyle(QCPScatterStyle::ssNone));

    // Make the direction explicit on the axis itself: 0 is the line's start (the dot on the
    // image), the last sample is its end (the arrowhead).
    m_plot->xAxis->setLabel(i18nc("@label x-axis of the line profile plot",
                                  "Pixel along line (0 = start, %1 = arrow end)").arg(m_samples.size() - 1));
    m_plot->yAxis->setLabel(i18n("Intensity"));
    m_plot->rescaleAxes();
    m_plot->replot();

    double minValue = m_samples.first();
    double maxValue = m_samples.first();
    double sum      = 0.0;
    for (const double value : m_samples)
    {
        minValue = std::min(minValue, value);
        maxValue = std::max(maxValue, value);
        sum += value;
    }

    const double length = std::hypot(end.x() - start.x(), end.y() - start.y());
    m_infoLabel->setText(i18n("Start (%1, %2) → end (%3, %4), length %5 px  |  min %6, max %7, mean %8",
                              start.x(), start.y(), end.x(), end.y(), QString::number(length, 'f', 1),
                              QString::number(minValue, 'g', 6), QString::number(maxValue, 'g', 6),
                              QString::number(sum / m_samples.size(), 'g', 6)));
    m_exportButton->setEnabled(true);
}

void LineProfileViewer::exportCsv()
{
    if (m_samples.isEmpty())
        return;

    const QString fileName = QFileDialog::getSaveFileName(this, i18n("Save Line Profile"), QString(),
                             i18n("CSV files (*.csv)"));
    if (fileName.isEmpty())
        return;

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        KMessageBox::error(this, i18n("Could not write %1.", fileName));
        return;
    }

    QTextStream out(&file);
    out << "sample,pixel_x,pixel_y,intensity\n";
    for (int i = 0; i < m_samples.size(); ++i)
    {
        const int pixelX = (i < m_samplePixels.size()) ? m_samplePixels[i].x() : -1;
        const int pixelY = (i < m_samplePixels.size()) ? m_samplePixels[i].y() : -1;
        out << i << ',' << pixelX << ',' << pixelY << ',' << QString::number(m_samples[i], 'g', 10) << '\n';
    }

    if (!file.commit())
        KMessageBox::error(this, i18n("Could not write %1.", fileName));
}