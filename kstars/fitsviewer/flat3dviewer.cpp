/*
    SPDX-FileCopyrightText: 2026 KStars Team

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "flat3dviewer.h"

#include <QtGraphsWidgets/Q3DSurfaceWidgetItem>
#include <QtGraphs/QSurface3DSeries>
#include <QtGraphs/qsurfacedataproxy.h>

#include <KLocalizedString>

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QQuickWidget>
#include <QVBoxLayout>

Flat3DViewer::Flat3DViewer(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(i18nc("@title:window", "Artificial Flat 3D"));
    resize(800, 600);

    m_container = new QQuickWidget(this);
    m_container->setMinimumSize(QSize(400, 300));
    m_container->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_container->setFocusPolicy(Qt::StrongFocus);

    m_graph = new Q3DSurfaceWidgetItem(this);
    m_graph->setWidget(m_container);

    m_series = new QSurface3DSeries(this);
    m_series->setShading(QSurface3DSeries::Shading::Smooth);
    m_graph->addSeries(m_series);

    // Surface data items are (x = column, y = value/height, z = row), so the intensity axis is Y.
    m_graph->axisX()->setTitle(i18n("Pixel (x)"));
    m_graph->axisX()->setTitleVisible(true);
    m_graph->axisY()->setTitle(i18n("Intensity"));
    m_graph->axisY()->setTitleVisible(true);
    m_graph->axisY()->setLabelFormat("%.3f");
    m_graph->axisZ()->setTitle(i18n("Pixel (y)"));
    m_graph->axisZ()->setTitleVisible(true);

    // Channel selector: only meaningful for a colour flat.
    m_channelBox = new QComboBox(this);
    m_channelBox->addItem(i18n("Luminance"), -1);
    m_channelBox->addItem(i18n("Red"), 0);
    m_channelBox->addItem(i18n("Green"), 1);
    m_channelBox->addItem(i18n("Blue"), 2);
    m_channelBox->hide();
    connect(m_channelBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &Flat3DViewer::changeChannel);

    m_infoLabel = new QLabel(this);
    m_infoLabel->setWordWrap(true);

    auto *topRow = new QHBoxLayout;
    topRow->addStretch();
    topRow->addWidget(m_channelBox);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(topRow);
    layout->addWidget(m_container);
    layout->addWidget(m_infoLabel);
}

void Flat3DViewer::setFlat(const ArtificialFlatResult &result, int channel)
{
    m_result = result;
    m_channel = (result.channels.size() == 3) ? channel : 0;
    m_channelBox->setVisible(result.channels.size() == 3);
    rebuild();
}

void Flat3DViewer::changeChannel()
{
    m_channel = m_channelBox->currentData().toInt();
    rebuild();
}

void Flat3DViewer::rebuild()
{
    if (!m_result.ok || m_result.channels.isEmpty())
        return;

    // Keep the vertex count bounded: a full-resolution surface would not render everywhere.
    QVector<int> columns;
    QVector<int> rows;
    QVector<QVector<float>> values;
    ArtificialFlat::sampleSurface(m_result, m_channel, 128, columns, rows, values);
    if (columns.isEmpty() || rows.isEmpty())
        return;

    QSurfaceDataArray data;
    data.reserve(rows.size());
    for (int j = 0; j < rows.size(); ++j)
    {
        QSurfaceDataRow row(columns.size());
        for (int i = 0; i < columns.size(); ++i)
            row[i] = QSurfaceDataItem(static_cast<float>(columns[i]), values[j][i], static_cast<float>(rows[j]));
        data.append(row);
    }
    m_series->setDataArray(data);

    m_infoLabel->setText(
        i18n("%1×%2 samples (downsampled from %3×%4 px) — drag to rotate, scroll to zoom.", columns.size(),
             rows.size(), m_result.width, m_result.height));
}