/*
    SkyPainter OpenGL backend: core-profile GL renderer for the skymap
    SPDX-FileCopyrightText: 2010 Henry de Valence <hdevalence@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "skyglpainter.h"

#include "kstarsdata.h"
#include "Options.h"
#include "skymap.h"
#include "texturemanager.h"
#include "projections/projector.h"
#include "skycomponents/skymapcomposite.h"
#include "skycomponents/linelist.h"
#include "skycomponents/skiphashlist.h"
#include "skycomponents/linelistlabel.h"
#include "skycomponents/flagcomponent.h"
#include "skycomponents/satellitescomponent.h"
#include "hips/hipsrenderer.h"
#include "skyobjects/kscomet.h"
#include "skyobjects/ksasteroid.h"
#include "skyobjects/ksplanetbase.h"
#include "skyobjects/catalogobject.h"
#include "skyobjects/constellationsart.h"
#include "skyobjects/satellite.h"
#include "skyobjects/supernova.h"
#ifdef HAVE_INDI
#include "skyobjects/mosaictiles.h"
#endif

#include <kstars_debug.h>

#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLWidget>
#include <QPainter>
#include <QImage>

#include <cmath>
#include <numeric>

namespace
{
// Both programs map the projector's logical-pixel screen coordinates (y growing downwards)
// into clip space (y growing upwards).
const char *TEXTURED_VERTEX_SRC = R"(
in vec2 a_pos;
in vec2 a_uv;
in vec4 a_color;
uniform vec2 u_resolution;
out vec2 v_uv;
out vec4 v_color;
void main()
{
    vec2 clip = a_pos / u_resolution * 2.0 - 1.0;
    clip.y = -clip.y;
    gl_Position = vec4(clip, 0.0, 1.0);
    v_uv = a_uv;
    v_color = a_color;
}
)";

const char *TEXTURED_FRAGMENT_SRC = R"(
in vec2 v_uv;
in vec4 v_color;
uniform sampler2D u_texture;
out vec4 fc;
void main()
{
    fc = texture(u_texture, v_uv) * v_color;
}
)";

const char *SOLID_VERTEX_SRC = R"(
in vec2 a_pos;
in vec4 a_color;
uniform vec2 u_resolution;
out vec4 v_color;
void main()
{
    vec2 clip = a_pos / u_resolution * 2.0 - 1.0;
    clip.y = -clip.y;
    gl_Position = vec4(clip, 0.0, 1.0);
    v_color = a_color;
}
)";

const char *SOLID_FRAGMENT_SRC = R"(
in vec4 v_color;
out vec4 fc;
void main()
{
    fc = v_color;
}
)";

/// Compile @a body into @a program: desktop GLSL 150 first, OpenGL ES 3.0 as a fallback
/// (the two dialects differ only in the #version line and the mandatory precision qualifiers).
bool compileShader(QOpenGLShaderProgram &program, QOpenGLShader::ShaderType type, const QString &body)
{
    if (program.addShaderFromSourceCode(type, QStringLiteral("#version 150\n") + body))
        return true;

    const QString desktopLog = program.log();
    QString esSource = QStringLiteral("#version 300 es\n");
    if (type == QOpenGLShader::Fragment)
        esSource += QLatin1String("precision highp float;\n");
    esSource += body;

    if (program.addShaderFromSourceCode(type, esSource))
        return true;

    qCWarning(KSTARS) << "SkyGLPainter: shader compilation failed:" << program.log() << desktopLog;
    return false;
}

/// The four corners of an axis-aligned quad around @a center, in screen coordinates:
/// top-left, top-right, bottom-right, bottom-left.
QVector<QPointF> axisAlignedCorners(const QPointF &center, float sizeX, float sizeY)
{
    const float hx = sizeX / 2.0f;
    const float hy = sizeY / 2.0f;
    return
        {
            QPointF(center.x() - hx, center.y() - hy),
            QPointF(center.x() + hx, center.y() - hy),
            QPointF(center.x() + hx, center.y() + hy),
            QPointF(center.x() - hx, center.y() + hy)
        };
}

/// The same, rotated by @a angleDegrees around the center.
QVector<QPointF> rotatedCorners(const QPointF &center, float sizeX, float sizeY, float angleDegrees)
{
    const float hx = sizeX / 2.0f;
    const float hy = sizeY / 2.0f;
    const double a = angleDegrees * dms::PI / 180.0;
    const double ca = std::cos(a);
    const double sa = std::sin(a);

    auto rotate = [&](float x, float y) {
        return QPointF(center.x() + float(x * ca - y * sa), center.y() + float(x * sa + y * ca));
    };

    return
        {
            rotate(-hx, -hy),
            rotate(hx, -hy),
            rotate(hx, hy),
            rotate(-hx, hy)
        };
}
} // namespace

QVector<QVector<QPointF>> triangulatePolygon(const QVector<QPointF> &polygon)
{
    QVector<QVector<QPointF>> triangles;
    const int count = polygon.size();

    if (count < 3)
        return triangles;

    // Signed area tells us the winding; the ear test has to match it.
    double area2 = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const QPointF &a = polygon[i];
        const QPointF &b = polygon[(i + 1) % count];
        area2 += a.x() * b.y() - b.x() * a.y();
    }
    const double orientation = area2 >= 0.0 ? 1.0 : -1.0;

    auto cross = [&](const QPointF &o, const QPointF &a, const QPointF &b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };

    auto pointInTriangle = [&](const QPointF &p, const QPointF &a, const QPointF &b, const QPointF &c) {
        const double d1 = cross(a, b, p);
        const double d2 = cross(b, c, p);
        const double d3 = cross(c, a, p);
        const bool hasNegative = (d1 < 0) || (d2 < 0) || (d3 < 0);
        const bool hasPositive = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(hasNegative && hasPositive);
    };

    // Ear clipping over an index list; a guard keeps degenerate input from looping forever.
    QVector<int> indices(count);
    std::iota(indices.begin(), indices.end(), 0);
    int guard = 0;

    while (indices.size() > 3 && guard++ < count * count)
    {
        bool earFound = false;

        for (int i = 0; i < indices.size(); ++i)
        {
            const int prevIndex = indices[(i + indices.size() - 1) % indices.size()];
            const int currentIndex = indices[i];
            const int nextIndex = indices[(i + 1) % indices.size()];

            const QPointF &a = polygon[prevIndex];
            const QPointF &b = polygon[currentIndex];
            const QPointF &c = polygon[nextIndex];

            // Convex corners only (collinear vertices are skipped as degenerate ears).
            if (cross(a, b, c) * orientation <= 0.0)
                continue;

            bool containsVertex = false;
            for (int j : indices)
            {
                if (j == prevIndex || j == currentIndex || j == nextIndex)
                    continue;

                if (pointInTriangle(polygon[j], a, b, c))
                {
                    containsVertex = true;
                    break;
                }
            }

            if (containsVertex)
                continue;

            triangles << QVector<QPointF> { a, b, c };
            indices.removeAt(i);
            earFound = true;
            break;
        }

        if (!earFound)
            break;
    }

    if (indices.size() == 3)
        triangles << QVector<QPointF> { polygon[indices[0]], polygon[indices[1]], polygon[indices[2]] };

    return triangles;
}

SkyGLPainter::SkyGLPainter(QOpenGLWidget *widget, SkyMap *map)
    : m_widget(widget)
    , m_skyMap(map)
{
    m_hipsRenderer = new HIPSRenderer();
    m_hipsTimer.start();
}

SkyGLPainter::~SkyGLPainter()
{
    // The textures belong to the GL context; only release them while it is still current.
    if (m_gl && QOpenGLContext::currentContext() == m_context)
    {
        for (quint32 texture : std::as_const(m_namedTextures))
            m_gl->glDeleteTextures(1, &texture);
        for (quint32 texture : std::as_const(m_imageTextures))
            m_gl->glDeleteTextures(1, &texture);
        if (m_hipsTexture)
            m_gl->glDeleteTextures(1, &m_hipsTexture);
    }

    delete m_hipsRenderer;
}

bool SkyGLPainter::initialize()
{
    QOpenGLContext *context = QOpenGLContext::currentContext();

    if (!context || !m_widget)
        return false;

    if (m_ready && context == m_context)
        return true;

    if (m_ready)
    {
        // The context was recreated or replaced: every GL object and texture is invalid.
        m_namedTextures.clear();
        m_imageTextures.clear();
        m_hipsTexture = 0;
        m_hipsTextureVersion = -1;
    }

    m_gl = context->functions();
    m_context = context;

    m_ready = compilePrograms();

    if (m_ready)
    {
        m_texturedBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
        m_texturedBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        m_texturedBuffer.create();

        m_solidBuffer = QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
        m_solidBuffer.setUsagePattern(QOpenGLBuffer::DynamicDraw);
        m_solidBuffer.create();
    }

    return m_ready;
}

bool SkyGLPainter::compilePrograms()
{
    if (!m_texturedProgram.create())
        return false;

    m_texturedProgram.bindAttributeLocation("a_pos", 0);
    m_texturedProgram.bindAttributeLocation("a_uv", 1);
    m_texturedProgram.bindAttributeLocation("a_color", 2);

    if (!compileShader(m_texturedProgram, QOpenGLShader::Vertex, QString::fromLatin1(TEXTURED_VERTEX_SRC))
            || !compileShader(m_texturedProgram, QOpenGLShader::Fragment,
                              QString::fromLatin1(TEXTURED_FRAGMENT_SRC))
            || !m_texturedProgram.link())
        return false;

    if (!m_solidProgram.create())
        return false;

    m_solidProgram.bindAttributeLocation("a_pos", 0);
    m_solidProgram.bindAttributeLocation("a_color", 1);

    if (!compileShader(m_solidProgram, QOpenGLShader::Vertex, QString::fromLatin1(SOLID_VERTEX_SRC))
            || !compileShader(m_solidProgram, QOpenGLShader::Fragment, QString::fromLatin1(SOLID_FRAGMENT_SRC))
            || !m_solidProgram.link())
        return false;

    return true;
}

quint32 SkyGLPainter::uploadTexture(const QImage &image)
{
    if (image.isNull() || !m_gl)
        return 0;

    const QImage converted = image.convertToFormat(QImage::Format_RGBA8888);

    quint32 texture = 0;
    m_gl->glGenTextures(1, &texture);
    m_gl->glBindTexture(GL_TEXTURE_2D, texture);
    m_gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    m_gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    m_gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    m_gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, converted.width(), converted.height(), 0, GL_RGBA,
                       GL_UNSIGNED_BYTE, converted.constBits());
    m_gl->glBindTexture(GL_TEXTURE_2D, 0);

    return texture;
}

void SkyGLPainter::deleteTexture(quint32 texture)
{
    if (texture && m_gl)
        m_gl->glDeleteTextures(1, &texture);
}

quint32 SkyGLPainter::namedTexture(const QString &name)
{
    const auto cached = m_namedTextures.constFind(name);
    if (cached != m_namedTextures.constEnd())
        return cached.value();

    const QImage image = TextureManager::getImage(name);
    if (image.isNull())
        return 0;

    const quint32 texture = uploadTexture(image);
    if (texture)
        m_namedTextures.insert(name, texture);

    return texture;
}

quint32 SkyGLPainter::cachedImageTexture(const QImage &image)
{
    // Stable images (planet discs, constellation art) keep the same buffer for their lifetime,
    // so their address is a safe cache key.
    const quintptr key = reinterpret_cast<quintptr>(image.constBits());
    const auto cached = m_imageTextures.constFind(key);
    if (cached != m_imageTextures.constEnd())
        return cached.value();

    const quint32 texture = uploadTexture(image);
    if (texture)
        m_imageTextures.insert(key, texture);

    return texture;
}

void SkyGLPainter::setPen(const QPen &pen)
{
    m_penColor = pen.color();
    m_penWidth = pen.widthF();
}

void SkyGLPainter::setBrush(const QBrush &brush)
{
    m_brushColor = brush.color();
    m_hasBrush = brush.style() != Qt::NoBrush;
}

void SkyGLPainter::begin()
{
    if (!initialize())
        return;

    m_proj = m_skyMap->projector();

    const QSize logical = m_widget->size();
    const double dpr = m_widget->devicePixelRatioF();
    m_gl->glViewport(0, 0, int(logical.width() * dpr), int(logical.height() * dpr));
    m_gl->glDisable(GL_DEPTH_TEST);
    m_gl->glDisable(GL_CULL_FACE);
    m_gl->glEnable(GL_BLEND);
    m_gl->glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    m_texturedProgram.bind();
    m_texturedProgram.setUniformValue("u_resolution", QPointF(logical.width(), logical.height()));
    m_texturedProgram.setUniformValue("u_texture", 0);
    m_texturedProgram.release();

    m_solidProgram.bind();
    m_solidProgram.setUniformValue("u_resolution", QPointF(logical.width(), logical.height()));
    m_solidProgram.release();

    for (auto &batch : m_points)
        batch.clear();
    m_lines.clear();
    m_lineBatchWidth = -1.0f;
    m_fills.clear();
    m_topSprites.clear();
}

void SkyGLPainter::end()
{
    if (!m_ready)
        return;

    // Bottom to top: fills (ground), lines, stars, then the sprites that must stay on top.
    flushFills();
    flushLines();
    flushPoints();
    flushSprites(m_topSprites);

    // Leave no vertex attribute state behind for Qt's own compositing pass.
    m_gl->glDisableVertexAttribArray(0);
    m_gl->glDisableVertexAttribArray(1);
    m_gl->glDisableVertexAttribArray(2);
}

void SkyGLPainter::drawSkyBackground()
{
    if (!m_ready)
        return;

    const QColor background = KStarsData::Instance()->colorScheme()->colorNamed("SkyColor");
    m_gl->glClearColor(background.redF(), background.greenF(), background.blueF(), background.alphaF());
    m_gl->glClear(GL_COLOR_BUFFER_BIT);
}

SkyGLPainter::PointCategory SkyGLPainter::categoryForType(SkyObject::TYPE type)
{
    switch (type)
    {
        case SkyObject::OPEN_CLUSTER:
        case SkyObject::ASTERISM:
            return CAT_OPEN_CLUSTER;
        case SkyObject::GLOBULAR_CLUSTER:
            return CAT_GLOBULAR_CLUSTER;
        case SkyObject::PLANETARY_NEBULA:
            return CAT_PLANETARY_NEBULA;
        case SkyObject::GASEOUS_NEBULA:
        case SkyObject::SUPERNOVA_REMNANT:
        case SkyObject::DARK_NEBULA:
            return CAT_GASEOUS_NEBULA;
        case SkyObject::GALAXY:
        case SkyObject::QUASAR:
            return CAT_GALAXY;
        case SkyObject::GALAXY_CLUSTER:
            return CAT_GALAXY_CLUSTER;
        case SkyObject::STAR:
        case SkyObject::CATALOG_STAR:
        default:
            return CAT_STAR;
    }
}

QColor SkyGLPainter::colorForSpectralType(char spectralType)
{
    QColor color;

    if (spectralType != 'x' && Options::starColorMode() != 0)
    {
        // Solid colors instead of the real star colors.
        switch (Options::starColorMode())
        {
            case 1:
                color.setRgb(255, 0, 0);
                break;
            case 2:
                color.setRgb(0, 0, 0);
                break;
            case 3:
            default:
                color.setRgb(255, 255, 255);
                break;
        }
    }
    else
    {
        switch (spectralType)
        {
            case 'o':
            case 'O':
                color.setRgb(153, 153, 255);
                break;
            case 'b':
            case 'B':
                color.setRgb(151, 233, 255);
                break;
            case 'a':
            case 'A':
                color.setRgb(153, 255, 255);
                break;
            case 'f':
            case 'F':
                color.setRgb(219, 255, 135);
                break;
            case 'g':
            case 'G':
                color.setRgb(255, 255, 153);
                break;
            case 'k':
            case 'K':
                color.setRgb(255, 193, 153);
                break;
            case 'm':
            case 'M':
                color.setRgb(255, 153, 153);
                break;
            case 'x':
                color = m_penColor;
                break;
            default:
                // Unknown spectral types get the same color as 'A' stars, like SkyQPainter.
                color.setRgb(153, 255, 255);
                break;
        }

        // Rewrite the saturation from the star color intensity option, as the QPainter backend does.
        int hue, saturation, value;
        color.getHsv(&hue, &saturation, &value);
        saturation = int((Options::starColorIntensity() / 10.0) * 200.0);
        color.setHsv(hue, qBound(0, saturation, 255), value);
    }

    return color;
}

void SkyGLPainter::addPoint(const QPointF &pos, SkyObject::TYPE type, float size, const QColor &color)
{
    const float half = size / 2.0f;
    const float x = float(pos.x());
    const float y = float(pos.y());
    const TexturedVertex vertex[6] = {
                                         { x - half, y - half, 0.0f, 0.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                         { x + half, y - half, 1.0f, 0.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                         { x - half, y + half, 0.0f, 1.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                         { x - half, y + half, 0.0f, 1.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                         { x + half, y - half, 1.0f, 0.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                         { x + half, y + half, 1.0f, 1.0f, color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                     };

    QVector<TexturedVertex> &batch = m_points[categoryForType(type)];
    for (const TexturedVertex &v : vertex)
        batch.append(v);
}

void SkyGLPainter::addSpectralPoint(const QPointF &pos, SkyObject::TYPE type, float size, char spectralType)
{
    addPoint(pos, type, size, colorForSpectralType(spectralType));
}

void SkyGLPainter::addLine(const QPointF &a, const QPointF &b, const QColor &color)
{
    // The line width is global GL state: a batch may only hold one width.
    if (!m_lines.isEmpty() && m_lineBatchWidth != m_penWidth)
        flushLines();
    m_lineBatchWidth = m_penWidth;

    const SolidVertex vertex[2] = {
                                      { float(a.x()), float(a.y()), color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                      { float(b.x()), float(b.y()), color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                  };

    for (const SolidVertex &v : vertex)
        m_lines.append(v);
}

void SkyGLPainter::addSolidTriangle(const QPointF &a, const QPointF &b, const QPointF &c, const QColor &color)
{
    const SolidVertex vertex[3] = {
                                      { float(a.x()), float(a.y()), color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                      { float(b.x()), float(b.y()), color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                      { float(c.x()), float(c.y()), color.redF(), color.greenF(), color.blueF(), color.alphaF() },
                                  };

    for (const SolidVertex &v : vertex)
        m_fills.append(v);
}

void SkyGLPainter::queueSprite(const QImage &image, const QVector<QPointF> &corners, const QColor &color,
                               bool cached)
{
    if (image.isNull() || corners.size() != 4)
        return;

    m_topSprites.append(Sprite { image, corners, color, cached });
}

void SkyGLPainter::queueTextSprite(const QPointF &pos, const QString &text, const QFont &font, const QColor &color)
{
    if (text.isEmpty())
        return;

    // Rasterize the text into a power-of-two-friendly image, as the QPainter backend does.
    const QFontMetrics metrics(font);
    const QRect bounding = metrics.boundingRect(text);
    int texSize = 2;
    const int longest = qMax(bounding.width(), bounding.height());
    while (texSize < longest)
        texSize *= 2;

    QImage image(texSize, texSize, QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(0, texSize / 2, text);
    painter.end();

    const float width = float(image.width());
    const float height = float(image.height());
    const QPointF center(pos.x() + 0.5f * width + 10.0f, pos.y() - 10.0f);
    queueSprite(image, axisAlignedCorners(center, width, height), color);
}

void SkyGLPainter::flushPoints()
{
    if (!m_ready)
        return;

    static const char *categoryTextures[NUM_POINT_CATEGORIES] = { "star",
                                                                  "open-cluster",
                                                                  "globular-cluster",
                                                                  "gaseous-nebula",
                                                                  "planetary-nebula",
                                                                  "galaxy",
                                                                  "galaxy-cluster" };

    m_texturedProgram.bind();
    m_gl->glActiveTexture(GL_TEXTURE0);

    for (int category = 0; category < NUM_POINT_CATEGORIES; ++category)
    {
        const QVector<TexturedVertex> &batch = m_points[category];
        if (batch.isEmpty())
            continue;

        const quint32 texture = namedTexture(QLatin1String(categoryTextures[category]));
        if (!texture)
            continue;

        m_texturedBuffer.bind();
        m_texturedBuffer.allocate(batch.constData(), batch.size() * int(sizeof(TexturedVertex)));

        m_gl->glEnableVertexAttribArray(0);
        m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex), nullptr);
        m_gl->glEnableVertexAttribArray(1);
        m_gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                    reinterpret_cast<const void *>(offsetof(TexturedVertex, u)));
        m_gl->glEnableVertexAttribArray(2);
        m_gl->glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                    reinterpret_cast<const void *>(offsetof(TexturedVertex, r)));

        m_gl->glBindTexture(GL_TEXTURE_2D, texture);
        m_gl->glDrawArrays(GL_TRIANGLES, 0, batch.size());
        m_gl->glBindTexture(GL_TEXTURE_2D, 0);
    }

    m_texturedProgram.release();
}

void SkyGLPainter::flushLines()
{
    if (!m_ready || m_lines.isEmpty())
        return;

    m_solidProgram.bind();
    m_solidBuffer.bind();
    m_solidBuffer.allocate(m_lines.constData(), m_lines.size() * int(sizeof(SolidVertex)));

    m_gl->glEnableVertexAttribArray(0);
    m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SolidVertex), nullptr);
    m_gl->glEnableVertexAttribArray(1);
    m_gl->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(SolidVertex),
                                reinterpret_cast<const void *>(offsetof(SolidVertex, r)));

    m_gl->glLineWidth(qMax(1.0f, m_lineBatchWidth));
    m_gl->glDrawArrays(GL_LINES, 0, m_lines.size());

    m_solidProgram.release();
    m_lines.clear();
    m_lineBatchWidth = -1.0f;
}

void SkyGLPainter::flushFills()
{
    if (!m_ready || m_fills.isEmpty())
        return;

    m_solidProgram.bind();
    m_solidBuffer.bind();
    m_solidBuffer.allocate(m_fills.constData(), m_fills.size() * int(sizeof(SolidVertex)));

    m_gl->glEnableVertexAttribArray(0);
    m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(SolidVertex), nullptr);
    m_gl->glEnableVertexAttribArray(1);
    m_gl->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(SolidVertex),
                                reinterpret_cast<const void *>(offsetof(SolidVertex, r)));

    m_gl->glDrawArrays(GL_TRIANGLES, 0, m_fills.size());

    m_solidProgram.release();
    m_fills.clear();
}

void SkyGLPainter::flushSprites(const QVector<Sprite> &sprites)
{
    if (!m_ready || sprites.isEmpty())
        return;

    m_texturedProgram.bind();
    m_gl->glActiveTexture(GL_TEXTURE0);

    QVector<TexturedVertex> vertices;
    vertices.reserve(6);

    for (const Sprite &sprite : std::as_const(sprites))
    {
        if (sprite.image.isNull() || sprite.corners.size() != 4)
            continue;

        // Stable images keep their texture between frames; transient ones are released after use.
        quint32 texture = 0;
        if (sprite.cached)
            texture = cachedImageTexture(sprite.image);
        else
            texture = uploadTexture(sprite.image);

        if (!texture)
            continue;

        // Corners arrive as top-left, top-right, bottom-right, bottom-left; the texture's
        // first row is the image top, so the v coordinate grows downwards like the screen.
        static const float uvs[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
        static const int triangle[6] = { 0, 1, 2, 0, 2, 3 };

        vertices.clear();
        for (int i = 0; i < 6; ++i)
        {
            const QPointF &corner = sprite.corners[triangle[i]];
            const float u = uvs[triangle[i]][0];
            const float v = uvs[triangle[i]][1];
            vertices.append(TexturedVertex { float(corner.x()), float(corner.y()), u, v, sprite.color.redF(),
                                             sprite.color.greenF(), sprite.color.blueF(), sprite.color.alphaF() });
        }

        m_texturedBuffer.bind();
        m_texturedBuffer.allocate(vertices.constData(), vertices.size() * int(sizeof(TexturedVertex)));

        m_gl->glEnableVertexAttribArray(0);
        m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex), nullptr);
        m_gl->glEnableVertexAttribArray(1);
        m_gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                    reinterpret_cast<const void *>(offsetof(TexturedVertex, u)));
        m_gl->glEnableVertexAttribArray(2);
        m_gl->glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                    reinterpret_cast<const void *>(offsetof(TexturedVertex, r)));

        m_gl->glBindTexture(GL_TEXTURE_2D, texture);
        m_gl->glDrawArrays(GL_TRIANGLES, 0, vertices.size());
        m_gl->glBindTexture(GL_TEXTURE_2D, 0);

        if (!sprite.cached)
            deleteTexture(texture);
    }

    m_texturedProgram.release();
}

bool SkyGLPainter::drawPointSource(const SkyPoint *loc, float mag, char sp)
{
    if (!m_ready || !m_proj->checkVisibility(loc))
        return false;

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(loc, true, &visible);
    if (!visible)
        return false;

    addSpectralPoint(QPointF(pos.x(), pos.y()), SkyObject::STAR, starWidth(mag), sp);
    return true;
}

bool SkyGLPainter::drawPlanet(KSPlanetBase *planet)
{
    if (!m_ready || !m_proj->checkVisibility(planet))
        return false;

    const float zoom = Options::zoomFactor();
    float fakeStarSize = (10.0 + std::log10(zoom) - std::log10(MINZOOM)) * (10 - planet->mag()) / 10;
    fakeStarSize = qMin(fakeStarSize, 20.0f);

    float size = planet->angSize() * dms::PI * zoom / 10800.0;

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(planet, true, &visible);
    if (!visible)
        return false;

    if (size < fakeStarSize || planet->image().isNull())
    {
        // Draw the planet as a bright star of the appropriate color instead of an image.
        char spectralType = 'B';
        if (planet->name() == xi18n("Sun"))
            spectralType = 'G';
        else if (planet->name() == xi18n("Mars"))
            spectralType = 'K';
        else if (planet->name() == xi18n("Jupiter") || planet->name() == xi18n("Mercury")
                 || planet->name() == xi18n("Saturn"))
            spectralType = 'F';

        addSpectralPoint(QPointF(pos.x(), pos.y()), static_cast<SkyObject::TYPE>(planet->type()),
                         qMin(fakeStarSize, 20.0f), spectralType);
        return true;
    }

    // Saturn's rings need more room than the disc alone.
    if (planet->name() == "Saturn")
        size *= 2.5;

    const float angle = m_proj->findPA(planet, pos.x(), pos.y());
    queueSprite(planet->image(), rotatedCorners(QPointF(pos.x(), pos.y()), size, size, angle), Qt::white, true);
    return true;
}

bool SkyGLPainter::drawCatalogObject(const CatalogObject &obj)
{
    if (!m_ready || !m_proj->checkVisibility(&obj))
        return false;

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(&obj, true, &visible);
    if (!visible || !m_proj->onScreen(pos))
        return false;

    const QPointF screenPos(pos.x(), pos.y());

    // Catalog stars (and anything without an extent) are drawn as point sources.
    float majorAxis = obj.a();
    if (majorAxis == 0.0)
        majorAxis = 1.0;
    const float size = majorAxis * dms::PI * Options::zoomFactor() / 10800.0;

    if (obj.type() == SkyObject::STAR || obj.type() == SkyObject::CATALOG_STAR || size < 1.5f)
    {
        addPoint(screenPos, static_cast<SkyObject::TYPE>(obj.type()), qMax(size, starWidth(obj.mag())),
                 Qt::white);
        return true;
    }

    // Deep sky objects become textured billboards sized from their major axis. The QPainter
    // backend rotates them by the position angle; axis-aligned quads are close enough here.
    addPoint(screenPos, static_cast<SkyObject::TYPE>(obj.type()), size, Qt::white);
    return true;
}

bool SkyGLPainter::drawComet(KSComet *com)
{
    if (!m_ready || !m_proj->checkVisibility(com))
        return false;

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(com, true, &visible);
    if (!visible || !m_proj->onScreen(pos))
        return false;

    // The coma as a point source; the tail is not rendered in the OpenGL backend yet.
    double size = com->angSize() * dms::PI * Options::zoomFactor() / 10800.0 / 2;
    if (size < 1)
        size = 1;

    addPoint(QPointF(pos.x(), pos.y()), SkyObject::COMET, float(size * 2), Qt::white);
    return true;
}

bool SkyGLPainter::drawAsteroid(KSAsteroid *ast)
{
    if (!m_ready || !m_proj->checkVisibility(ast))
        return false;

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(ast, true, &visible);
    if (!visible || !m_proj->onScreen(pos))
        return false;

    const QColor color = KStarsData::Instance()->colorScheme()->colorNamed("AsteroidColor");
    const QPointF center(pos.x(), pos.y());
    addLine(QPointF(center.x() - 1.0, center.y()), QPointF(center.x() + 1.0, center.y()), color);
    addLine(QPointF(center.x(), center.y() - 1.0), QPointF(center.x(), center.y() + 1.0), color);
    return true;
}

bool SkyGLPainter::drawSatellite(Satellite *sat)
{
    if (!m_ready)
        return false;

    KStarsData *data = KStarsData::Instance();
    sat->HorizontalToEquatorial(data->lst(), data->geo()->lat());

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(sat, true, &visible);
    if (!visible || !m_proj->onScreen(pos))
        return false;

    const QPointF center(pos.x(), pos.y());

    if (Options::drawSatellitesLikeStars())
    {
        addSpectralPoint(center, SkyObject::SATELLITE, 3.5f, 'B');
    }
    else
    {
        const QColor color = data->colorScheme()
                             ->colorNamed(sat->isVisible() ? "VisibleSatColor" : "SatColor");
        const float half = 1.0f;
        addSolidTriangle(QPointF(center.x() - half, center.y() - half),
                         QPointF(center.x() + half, center.y() - half), QPointF(center.x() + half, center.y() + half),
                         color);
        addSolidTriangle(QPointF(center.x() - half, center.y() - half),
                         QPointF(center.x() + half, center.y() + half), QPointF(center.x() - half, center.y() + half),
                         color);
    }

    if (Options::showSatellitesLabels())
        data->skyComposite()->satellites()->drawLabel(sat, center);

    return true;
}

bool SkyGLPainter::drawSupernova(Supernova *sup)
{
    if (!m_ready)
        return false;

    KStarsData *data = KStarsData::Instance();
    sup->HorizontalToEquatorial(data->lst(), data->geo()->lat());

    bool visible = false;
    const Eigen::Vector2f pos = m_proj->toScreenVec(sup, true, &visible);
    if (!visible || !m_proj->onScreen(pos))
        return false;

    const QColor color = data->colorScheme()->colorNamed("SupernovaColor");
    const QPointF center(pos.x(), pos.y());
    addLine(QPointF(center.x() - 2.0, center.y()), QPointF(center.x() + 2.0, center.y()), color);
    addLine(QPointF(center.x(), center.y() - 2.0), QPointF(center.x(), center.y() + 2.0), color);
    return true;
}

void SkyGLPainter::drawSkyLine(SkyPoint *a, SkyPoint *b)
{
    if (!m_ready)
        return;

    bool aVisible, bVisible;
    const Eigen::Vector2f aScreen = m_proj->toScreenVec(a, true, &aVisible);
    const Eigen::Vector2f bScreen = m_proj->toScreenVec(b, true, &bVisible);

    if (aVisible && bVisible)
    {
        addLine(QPointF(aScreen.x(), aScreen.y()), QPointF(bScreen.x(), bScreen.y()), m_penColor);
    }
    else if (aVisible)
    {
        const Eigen::Vector2f mid = m_proj->clipLineVec(a, b);
        addLine(QPointF(aScreen.x(), aScreen.y()), QPointF(mid.x(), mid.y()), m_penColor);
    }
    else if (bVisible)
    {
        const Eigen::Vector2f mid = m_proj->clipLineVec(b, a);
        addLine(QPointF(bScreen.x(), bScreen.y()), QPointF(mid.x(), mid.y()), m_penColor);
    }
}

void SkyGLPainter::drawSkyPolyline(LineList *list, SkipHashList *skipList, LineListLabel *label)
{
    if (!m_ready)
        return;

    SkyList *points = list->points();
    if (points->size() < 2)
        return;

    // Segments are emitted pairwise; clipping uses the neighbouring point, exactly like the
    // QPainter backend's line strips.
    bool prevVisible = false;
    Eigen::Vector2f oPrev = m_proj->toScreenVec(points->at(0).get(), true, &prevVisible);
    prevVisible &= m_proj->checkVisibility(points->at(0).get());

    for (int i = 1; i < points->size(); ++i)
    {
        SkyPoint *pThis = points->at(i).get();
        bool visible = false;
        const Eigen::Vector2f oThis = m_proj->toScreenVec(pThis, true, &visible);
        visible &= m_proj->checkVisibility(pThis);

        const bool doSkip = skipList ? skipList->skip(i) : false;

        if (!doSkip)
        {
            if (visible && prevVisible)
            {
                addLine(QPointF(oPrev.x(), oPrev.y()), QPointF(oThis.x(), oThis.y()), m_penColor);
                if (label)
                    label->updateLabelCandidates(oThis.x(), oThis.y(), list, i);
            }
            else if (prevVisible)
            {
                const Eigen::Vector2f mid = m_proj->clipLineVec(points->at(i - 1).get(), pThis);
                addLine(QPointF(oPrev.x(), oPrev.y()), QPointF(mid.x(), mid.y()), m_penColor);
            }
            else if (visible)
            {
                const Eigen::Vector2f mid = m_proj->clipLineVec(pThis, points->at(i - 1).get());
                addLine(QPointF(mid.x(), mid.y()), QPointF(oThis.x(), oThis.y()), m_penColor);
            }
        }

        oPrev = oThis;
        prevVisible = visible;
    }
}

void SkyGLPainter::drawSkyPolygon(LineList *list, bool forceClip)
{
    if (!m_ready)
        return;

    SkyList *points = list->points();
    if (points->size() < 3)
        return;

    bool isVisible, isVisibleLast;
    SkyPoint *pLast = points->at(points->size() - 1).get();
    m_proj->toScreenVec(pLast, true, &isVisibleLast);
    if (forceClip)
        isVisibleLast &= m_proj->checkVisibility(pLast);

    QVector<QPointF> polygon;
    polygon.reserve(points->size());

    for (int i = 0; i < points->size(); ++i)
    {
        SkyPoint *pThis = points->at(i).get();
        const Eigen::Vector2f oThis = m_proj->toScreenVec(pThis, true, &isVisible);
        if (forceClip)
            isVisible &= m_proj->checkVisibility(pThis);

        if (isVisible && isVisibleLast)
        {
            polygon << QPointF(oThis.x(), oThis.y());
        }
        else if (isVisibleLast)
        {
            const Eigen::Vector2f mid = m_proj->clipLineVec(pLast, pThis);
            polygon << QPointF(mid.x(), mid.y());
        }
        else if (isVisible)
        {
            const Eigen::Vector2f mid = m_proj->clipLineVec(pThis, pLast);
            polygon << QPointF(mid.x(), mid.y());
            polygon << QPointF(oThis.x(), oThis.y());
        }

        pLast = pThis;
        isVisibleLast = isVisible;
    }

    if (polygon.size() < 3 || !m_hasBrush)
        return;

    for (const QVector<QPointF> &triangle : triangulatePolygon(polygon))
        addSolidTriangle(triangle[0], triangle[1], triangle[2], m_brushColor);
}

void SkyGLPainter::drawHorizon(bool filled, SkyPoint *labelPoint, bool *drawLabel)
{
    if (!m_ready)
        return;

    const QVector<Eigen::Vector2f> ground = m_proj->groundPoly(labelPoint, drawLabel);
    if (ground.isEmpty())
        return;

    QVector<QPointF> polygon;
    polygon.reserve(ground.size());
    for (const Eigen::Vector2f &point : ground)
        polygon << QPointF(point.x(), point.y());

    if (filled)
    {
        if (!m_hasBrush)
            return;

        for (const QVector<QPointF> &triangle : triangulatePolygon(polygon))
            addSolidTriangle(triangle[0], triangle[1], triangle[2], m_brushColor);
    }
    else
    {
        // Close the loop by drawing the segment from the last point back to the first.
        for (int i = 0; i < polygon.size(); ++i)
            addLine(polygon[i], polygon[(i + 1) % polygon.size()], m_penColor);
    }
}

bool SkyGLPainter::drawConstellationArtImage(ConstellationsArt *obj)
{
    if (!m_ready)
        return false;

    const double zoom = Options::zoomFactor();

    obj->EquatorialToHorizontal(KStarsData::Instance()->lst(), KStarsData::Instance()->geo()->lat());

    bool visible = false;
    const Eigen::Vector2f center = m_proj->toScreenVec(obj, true, &visible);
    if (!visible || !m_proj->onScreen(center))
        return false;

    const float angle = m_proj->findPA(obj, center.x(), center.y());
    const float width = obj->getWidth() * 60 * dms::PI * zoom / 10800.0f;
    const float height = obj->getHeight() * 60 * dms::PI * zoom / 10800.0f;

    queueSprite(obj->image(), rotatedCorners(QPointF(center.x(), center.y()), width, height, angle), Qt::white,
                true);
    return true;
}

void SkyGLPainter::drawObservingList(const QList<SkyObject *> &obs)
{
    if (!m_ready)
        return;

    const QImage marker = TextureManager::getImage("obslistsymbol");
    if (marker.isNull())
        return;

    for (SkyObject *obj : obs)
    {
        if (!m_proj->checkVisibility(obj))
            continue;

        bool visible = false;
        const Eigen::Vector2f pos = m_proj->toScreenVec(obj, true, &visible);
        if (!visible || !m_proj->onScreen(pos))
            continue;

        const float size = 30.0f;
        queueSprite(marker, axisAlignedCorners(QPointF(pos.x(), pos.y()), size, size), Qt::white);
    }
}

void SkyGLPainter::drawFlags()
{
    if (!m_ready)
        return;

    KStarsData *data = KStarsData::Instance();
    FlagComponent *flags = data->skyComposite()->flags();

    for (int i = 0; i < flags->size(); ++i)
    {
        SkyPoint *point = flags->pointList().at(i).get();
        const QImage image = flags->imageName(i) == "Default" ? TextureManager::getImage("defaultflag")
                             : flags->image(i);
        if (image.isNull())
            continue;

        // Set Horizontal coordinates
        point->EquatorialToHorizontal(data->lst(), data->geo()->lat());

        bool visible = false;
        const Eigen::Vector2f pos = m_proj->toScreenVec(point, true, &visible);
        if (!visible || !m_proj->onScreen(pos))
            continue;

        queueSprite(image, axisAlignedCorners(QPointF(pos.x(), pos.y()), float(image.width()), float(image.height())),
                    Qt::white);
        queueTextSprite(QPointF(pos.x(), pos.y()), flags->label(i), QFont("Courier New", 10, QFont::Bold),
                        flags->labelColor(i));
    }
}

bool SkyGLPainter::drawHips(bool useCache)
{
    if (!m_ready)
        return false;

    const int width = m_widget->width();
    const int height = m_widget->height();
    if (width <= 0 || height <= 0)
        return false;

    const double zoom = Options::zoomFactor();
    const bool sameView = (width == m_hipsViewWidth && height == m_hipsViewHeight && zoom == m_hipsViewZoom);

    if (!(useCache && !m_hipsImage.isNull() && sameView && m_hipsTimer.elapsed() < 5000))
    {
        m_hipsImage = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        m_hipsImage.fill(Qt::transparent);
        const bool rendered = m_hipsRenderer->render(quint16(width), quint16(height), &m_hipsImage, m_proj);
        m_hipsViewWidth = width;
        m_hipsViewHeight = height;
        m_hipsViewZoom = zoom;
        m_hipsTimer.restart();
        ++m_hipsVersion;

        if (!rendered)
            return false;
    }

    if (m_hipsTexture == 0 || m_hipsTextureVersion != m_hipsVersion)
    {
        deleteTexture(m_hipsTexture);
        m_hipsTexture = uploadTexture(m_hipsImage);
        m_hipsTextureVersion = m_hipsVersion;
    }

    if (!m_hipsTexture)
        return false;

    // Draw the survey image immediately: it belongs below the sky objects flushed by end().
    m_texturedProgram.bind();
    m_gl->glActiveTexture(GL_TEXTURE0);

    QVector<TexturedVertex> vertices = {
                                           { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                           { float(width), 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                           { float(width), float(height), 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                           { float(width), float(height), 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                           { 0.0f, float(height), 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                           { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f },
                                       };

    m_texturedBuffer.bind();
    m_texturedBuffer.allocate(vertices.constData(), vertices.size() * int(sizeof(TexturedVertex)));

    m_gl->glEnableVertexAttribArray(0);
    m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex), nullptr);
    m_gl->glEnableVertexAttribArray(1);
    m_gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                reinterpret_cast<const void *>(offsetof(TexturedVertex, u)));
    m_gl->glEnableVertexAttribArray(2);
    m_gl->glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(TexturedVertex),
                                reinterpret_cast<const void *>(offsetof(TexturedVertex, r)));

    m_gl->glBindTexture(GL_TEXTURE_2D, m_hipsTexture);
    m_gl->glDrawArrays(GL_TRIANGLES, 0, vertices.size());
    m_gl->glBindTexture(GL_TEXTURE_2D, 0);

    m_texturedProgram.release();
    return true;
}

bool SkyGLPainter::drawEarthShadow(KSEarthShadow *shadow)
{
    // Eclipse shadows are not rendered in the OpenGL backend yet.
    Q_UNUSED(shadow)
    return false;
}

#ifdef HAVE_INDI
bool SkyGLPainter::drawMosaicPanel(MosaicTiles *obj)
{
    // Mosaic panels are not rendered in the OpenGL backend yet.
    Q_UNUSED(obj)
    return false;
}
#endif

bool SkyGLPainter::drawTerrain(bool useCache)
{
    // Terrain rendering is not available in the OpenGL backend yet.
    Q_UNUSED(useCache)
    return false;
}

bool SkyGLPainter::drawImageOverlay(const QList<ImageOverlay> *imageOverlays, bool useCache)
{
    // Image overlays are not rendered in the OpenGL backend yet.
    Q_UNUSED(imageOverlays)
    Q_UNUSED(useCache)
    return false;
}