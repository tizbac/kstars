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
#include <QGenericMatrix>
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

// GPU-projected point tiles. One instance is one star or deep-sky object; the six vertices
// of the instance are the two triangles of its screen-aligned quad (corner selected by
// gl_VertexID). Everything from catalogue coordinates to the quad is computed here, so the
// CPU submits a tile of vertices once and the cached buffer is reused across frames.
const char *TILE_VERTEX_SRC = R"(
in vec2 a_pos;        // current-epoch RA/Dec in radians
in vec2 a_magSize;    // x = magnitude, y = angular radius in radians (< 0 for stars)
in vec4 a_color;
in float a_category;

uniform vec2 u_resolution;
uniform float u_zoom;
uniform float u_sizeMagLim;
uniform float u_magLim;
uniform float u_rotCos;
uniform float u_rotSin;
uniform float u_mirror;
uniform int u_projType;      // 0 Lambert, 1 AzimuthalEquidistant, 2 Orthographic,
                             // 3 Equirectangular, 4 Stereographic, 5 Gnomonic
uniform float u_cosMaxField;
uniform int u_altaz;
uniform int u_refract;
uniform int u_fillGround;
uniform float u_centerA;     // focus RA (equatorial) or azimuth (alt-az), radians
uniform float u_sinY0;
uniform float u_cosY0;
uniform float u_y0;          // focus Dec or refracted focus altitude, radians
uniform float u_altCrit;     // SkyPoint::altCrit, degrees
uniform mat3 u_equToHoriz;   // equatorial of date -> horizontal

out vec2 v_uv;
out vec4 v_color;
out float v_category;

const float PI = 3.141592653589793;
const float TWO_PI = 6.283185307179586;

float refractCorr(float altDeg)
{
    return 1.02 / tan(radians(altDeg + 10.3 / (altDeg + 5.11))) / 60.0;
}

float refractAlt(float altDeg)
{
    if (altDeg > u_altCrit)
        return altDeg + refractCorr(altDeg);
    return altDeg + refractCorr(u_altCrit) * (altDeg + 90.0) / (u_altCrit + 90.0);
}

float starWidth(float mag)
{
    float lgz = log(u_zoom) / log(10.0);
    float lgmin = log(250.0) / log(10.0);
    float m = (isnan(mag) || mag > 50.0) ? 50.0 : mag;
    float sizeFactor = 10.0 + (lgz - lgmin);
    float size = (sizeFactor * (u_sizeMagLim - m) / u_sizeMagLim) + 1.0;
    return clamp(size, 1.0, 10.0);
}

float wrapPi(float a)
{
    return mod(a + PI, TWO_PI) - PI;
}

void main()
{
    float ra = a_pos.x;
    float dec = a_pos.y;
    float mag = a_magSize.x;
    float sizeRad = a_magSize.y;

    vec3 pEq = vec3(cos(dec) * cos(ra), cos(dec) * sin(ra), sin(dec));
    vec3 pH = u_equToHoriz * pEq;
    float alt = asin(clamp(pH.z, -1.0, 1.0));
    float altDeg = degrees(alt);

    float dX, Y;
    if (u_altaz != 0)
    {
        float az = atan(pH.y, pH.x);
        if (az < 0.0)
            az += TWO_PI;
        if (u_refract != 0)
            Y = radians(refractAlt(altDeg));
        else
            Y = alt;
        dX = wrapPi(u_centerA - az);
    }
    else
    {
        Y = dec;
        dX = wrapPi(ra - u_centerA);
    }

    bool visible = true;
    if (u_fillGround != 0 && altDeg <= u_altCrit)
        visible = false;
    if (sizeRad < 0.0 && mag > u_magLim)
        visible = false;

    float sinY = sin(Y);
    float cosY = cos(Y);
    float sinDX = sin(dX);
    float cosDX = cos(dX);
    float c = u_sinY0 * sinY + u_cosY0 * cosY * cosDX;

    if (u_projType != 3 && c <= u_cosMaxField)
        visible = false;

    float px, py;
    if (u_projType == 3)
    {
        px = dX;
        py = Y - u_y0;
    }
    else
    {
        float k;
        if (u_projType == 0)
            k = sqrt(2.0 / max(1.0 + c, 1e-6));
        else if (u_projType == 1)
        {
            float crad = acos(clamp(c, -1.0, 1.0));
            k = (crad != 0.0) ? crad / sin(crad) : 1.0;
        }
        else if (u_projType == 2)
            k = 1.0;
        else if (u_projType == 4)
            k = 2.0 / max(1.0 + c, 1e-6);
        else
            k = 1.0 / max(c, 1e-6);
        px = k * cosY * sinDX;
        py = k * (u_cosY0 * sinY - u_sinY0 * cosY * cosDX);
    }

    float sx = u_resolution.x * 0.5 - u_zoom * (px * u_mirror * u_rotCos - py * u_rotSin);
    float sy = u_resolution.y * 0.5 - u_zoom * (px * u_mirror * u_rotSin + py * u_rotCos);

    float sizePx;
    if (sizeRad < 0.0)
        sizePx = starWidth(mag);
    else
    {
        sizePx = sizeRad * u_zoom;
        if (sizePx < 1.5)
            sizePx = max(sizePx, starWidth(mag));
    }

    float cornerX = (gl_VertexID == 1 || gl_VertexID == 4 || gl_VertexID == 5) ? 1.0 : 0.0;
    float cornerY = (gl_VertexID == 2 || gl_VertexID == 3 || gl_VertexID == 5) ? 1.0 : 0.0;
    vec2 pos = vec2(sx + (cornerX - 0.5) * sizePx, sy + (cornerY - 0.5) * sizePx);
    vec2 clip = pos / u_resolution * 2.0 - 1.0;
    clip.y = -clip.y;

    gl_Position = visible ? vec4(clip, 0.0, 1.0) : vec4(2.0, 2.0, 0.0, 1.0);
    v_uv = vec2(cornerX, cornerY);
    v_color = a_color;
    v_category = a_category;
}
)";

const char *TILE_FRAGMENT_SRC = R"(
in vec2 v_uv;
in vec4 v_color;
in float v_category;
uniform sampler2D u_tex0;
uniform sampler2D u_tex1;
uniform sampler2D u_tex2;
uniform sampler2D u_tex3;
uniform sampler2D u_tex4;
uniform sampler2D u_tex5;
uniform sampler2D u_tex6;
out vec4 fc;
void main()
{
    vec4 t;
    if (v_category < 0.5)
        t = texture(u_tex0, v_uv);
    else if (v_category < 1.5)
        t = texture(u_tex1, v_uv);
    else if (v_category < 2.5)
        t = texture(u_tex2, v_uv);
    else if (v_category < 3.5)
        t = texture(u_tex3, v_uv);
    else if (v_category < 4.5)
        t = texture(u_tex4, v_uv);
    else if (v_category < 5.5)
        t = texture(u_tex5, v_uv);
    else
        t = texture(u_tex6, v_uv);
    fc = t * v_color;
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

    // Ground polygons built by Projector::groundPoly() repeat the vertices where the horizon
    // arc meets the closing circumference arc; drop consecutive duplicates (also across the
    // closing edge) so the ear test does not stall on zero-length edges.
    QVector<QPointF> points;
    points.reserve(polygon.size());
    for (const QPointF &point : polygon)
    {
        if (points.isEmpty() ||
                std::hypot(point.x() - points.last().x(), point.y() - points.last().y()) > 1e-4)
            points.append(point);
    }
    while (points.size() > 1 &&
           std::hypot(points.first().x() - points.last().x(), points.first().y() - points.last().y()) <= 1e-4)
        points.removeLast();

    const int count = points.size();
    if (count < 3)
        return triangles;

    // Signed area tells us the winding; the ear test has to match it.
    double area2 = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const QPointF &a = points[i];
        const QPointF &b = points[(i + 1) % count];
        area2 += a.x() * b.y() - b.x() * a.y();
    }
    const double orientation = area2 >= 0.0 ? 1.0 : -1.0;

    auto cross = [](const QPointF &o, const QPointF &a, const QPointF &b)
    {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };

    // A vertex on the boundary of the candidate ear (including its closing diagonal) still
    // blocks the cut: otherwise the remaining polygon can become self-touching.
    auto pointInside = [&](const QPointF &p, const QPointF &a, const QPointF &b, const QPointF &c)
    {
        const double d1 = cross(a, b, p);
        const double d2 = cross(b, c, p);
        const double d3 = cross(c, a, p);
        const bool hasNegative = (d1 < 0) || (d2 < 0) || (d3 < 0);
        const bool hasPositive = (d1 > 0) || (d2 > 0) || (d3 > 0);
        return !(hasNegative && hasPositive);
    };

    QVector<int> indices(count);
    std::iota(indices.begin(), indices.end(), 0);
    int guard = 0;

    while (indices.size() > 3 && guard++ < count * count * 2)
    {
        bool earFound = false;

        for (int i = 0; i < indices.size(); ++i)
        {
            const int prevIndex = indices[(i + indices.size() - 1) % indices.size()];
            const int currentIndex = indices[i];
            const int nextIndex = indices[(i + 1) % indices.size()];

            const QPointF &a = points[prevIndex];
            const QPointF &b = points[currentIndex];
            const QPointF &c = points[nextIndex];

            // Convex corners only (collinear vertices are skipped as degenerate ears).
            if (cross(a, b, c) * orientation <= 1e-9)
                continue;

            bool containsVertex = false;
            for (int j : indices)
            {
                if (j == prevIndex || j == currentIndex || j == nextIndex)
                    continue;

                if (pointInside(points[j], a, b, c))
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
        {
            // Numerically degenerate remainder that no ear test accepts: cut the sharpest
            // convex corner anyway so the polygon is still covered instead of leaving a hole.
            int best = -1;
            double bestCross = 0.0;
            for (int i = 0; i < indices.size(); ++i)
            {
                const QPointF &a = points[indices[(i + indices.size() - 1) % indices.size()]];
                const QPointF &b = points[indices[i]];
                const QPointF &c = points[indices[(i + 1) % indices.size()]];
                const double corner = cross(a, b, c) * orientation;
                if (corner > bestCross)
                {
                    bestCross = corner;
                    best = i;
                }
            }
            if (best < 0)
                break;

            const int prevIndex = indices[(best + indices.size() - 1) % indices.size()];
            const int currentIndex = indices[best];
            const int nextIndex = indices[(best + 1) % indices.size()];
            triangles << QVector<QPointF> { points[prevIndex], points[currentIndex], points[nextIndex] };
            indices.removeAt(best);
        }
    }

    if (indices.size() == 3)
        triangles << QVector<QPointF> { points[indices[0]], points[indices[1]], points[indices[2]] };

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
        clearTileCache();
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
        m_tiles.clear();
        m_frameTiles.clear();
        m_tileReady = false;
    }

    m_gl = context->functions();
    m_context = context;

    m_ready = compilePrograms();
    initTilePass();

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

    if (!m_tileProgram.create())
        return false;

    m_tileProgram.bindAttributeLocation("a_pos", 0);
    m_tileProgram.bindAttributeLocation("a_magSize", 1);
    m_tileProgram.bindAttributeLocation("a_color", 2);
    m_tileProgram.bindAttributeLocation("a_category", 3);

    if (!compileShader(m_tileProgram, QOpenGLShader::Vertex, QString::fromLatin1(TILE_VERTEX_SRC))
            || !compileShader(m_tileProgram, QOpenGLShader::Fragment, QString::fromLatin1(TILE_FRAGMENT_SRC))
            || !m_tileProgram.link())
        return false;

    return true;
}

bool SkyGLPainter::initTilePass()
{
    m_tileReady = false;
    QOpenGLContext *context = QOpenGLContext::currentContext();
    if (!context || !m_ready)
        return false;

    // Instanced drawing is not part of the common QOpenGLFunctions subset; resolve the two
    // entry points directly (present on every desktop GL >= 3.3 and on OpenGL ES 3.0).
    m_drawArraysInstanced = reinterpret_cast<decltype(m_drawArraysInstanced)>(
                                context->getProcAddress("glDrawArraysInstanced"));
    if (!m_drawArraysInstanced)
        m_drawArraysInstanced = reinterpret_cast<decltype(m_drawArraysInstanced)>(
                                    context->getProcAddress("glDrawArraysInstancedARB"));
    m_vertexAttribDivisor = reinterpret_cast<decltype(m_vertexAttribDivisor)>(
                                context->getProcAddress("glVertexAttribDivisor"));
    if (!m_vertexAttribDivisor)
        m_vertexAttribDivisor = reinterpret_cast<decltype(m_vertexAttribDivisor)>(
                                    context->getProcAddress("glVertexAttribDivisorARB"));

    m_tileReady = m_tileProgram.programId() != 0 && m_drawArraysInstanced && m_vertexAttribDivisor;
    return m_tileReady;
}

void SkyGLPainter::clearTileCache()
{
    for (auto &entry : m_tiles)
    {
        if (entry.buffer.isCreated())
            entry.buffer.destroy();
    }
    m_tiles.clear();
    m_frameTiles.clear();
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
    m_frameTiles.clear();
}

void SkyGLPainter::end()
{
    if (!m_ready)
        return;

    // Bottom to top: fills (ground), lines, tiled points, loose points, then the sprites that
    // must stay on top.
    flushFills();
    flushLines();
    flushTiles();
    flushPoints();
    flushSprites(m_topSprites);

    // Leave no vertex attribute state behind for Qt's own compositing pass.
    m_gl->glDisableVertexAttribArray(0);
    m_gl->glDisableVertexAttribArray(1);
    m_gl->glDisableVertexAttribArray(2);
    m_gl->glDisableVertexAttribArray(3);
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

class SkyGLPainter::TileSink : public SkyTilePointSink
{
    public:
        TileSink(SkyGLPainter *painter, QVector<TileVertex> &vertices)
            : m_painter(painter), m_vertices(vertices)
        {
        }

        void addStar(double raRad, double decRad, float mag, char spectralType) override
        {
            const QColor color = m_painter->colorForSpectralType(spectralType);
            TileVertex v {};
            v.ra       = float(raRad);
            v.dec      = float(decRad);
            v.mag      = mag;
            v.sizeRad  = -1.0f;
            v.r        = quint8(color.red());
            v.g        = quint8(color.green());
            v.b        = quint8(color.blue());
            v.a        = quint8(color.alpha());
            v.category = quint8(CAT_STAR);
            m_vertices.append(v);
        }

        void addObject(double raRad, double decRad, float mag, float sizeRad, int objectType) override
        {
            TileVertex v {};
            v.ra       = float(raRad);
            v.dec      = float(decRad);
            v.mag      = mag;
            v.sizeRad  = sizeRad;
            // drawCatalogObject() tints catalog symbols white.
            v.r        = 255;
            v.g        = 255;
            v.b        = 255;
            v.a        = 255;
            v.category = quint8(categoryForType(static_cast<SkyObject::TYPE>(objectType)));
            m_vertices.append(v);
        }

    private:
        SkyGLPainter *m_painter;
        QVector<TileVertex> &m_vertices;
};

bool SkyGLPainter::usesTiledPoints() const
{
    return m_ready && m_tileReady;
}

void SkyGLPainter::drawPointTile(quint64 key, quint64 revision, float magLimit, const SkyTileFill &fill)
{
    if (!usesTiledPoints())
        return;

    const auto cached = m_tiles.find(key);
    if (cached != m_tiles.end() && cached->revision == revision)
    {
        if (cached->count > 0)
            m_frameTiles.append(FrameTile { key, magLimit });
        return;
    }

    m_tileScratch.clear();
    TileSink sink(this, m_tileScratch);
    fill(sink);

    TileEntry &entry = m_tiles[key];
    entry.revision   = revision;
    entry.count      = m_tileScratch.size();

    if (!entry.buffer.isCreated())
    {
        entry.buffer.setUsagePattern(QOpenGLBuffer::StaticDraw);
        entry.buffer.create();
    }
    if (entry.count > 0)
    {
        entry.buffer.bind();
        entry.buffer.allocate(m_tileScratch.constData(), int(m_tileScratch.size() * sizeof(TileVertex)));
        entry.buffer.release();
        m_frameTiles.append(FrameTile { key, magLimit });
    }
}

void SkyGLPainter::flushTiles()
{
    if (!m_ready || !m_tileReady || m_frameTiles.isEmpty())
        return;

    const ViewParams vp = m_proj->viewParams();
    KStarsData *data    = KStarsData::Instance();
    const QSize logical = m_widget->size();

    // Projection parameters, mirroring Projector::setViewParams() / toScreenVec().
    double focusY0;   // focus declination or refracted focus altitude, radians
    double centerA;   // focus right ascension or azimuth, radians
    if (vp.useAltAz)
    {
        focusY0 = SkyPoint::refract(vp.focus->alt().Degrees(), vp.useRefraction) * dms::DegToRad;
        centerA = vp.focus->az().radians();
    }
    else
    {
        focusY0 = vp.focus->dec().radians();
        centerA = vp.focus->ra().radians();
    }

    // Equatorial-of-date -> horizontal linear map, built from the same routine as the CPU
    // path. Columns: images of RA=0h Dec=0, RA=6h Dec=0 and the celestial pole (azimuth 0,
    // altitude = latitude).
    const CachingDms *lst = data->lst();
    const CachingDms *lat = data->geo()->lat();
    auto horizontalVector = [&](double raHours, double decDeg) -> QVector3D
                            {
                                SkyPoint p(raHours, decDeg);
                                p.EquatorialToHorizontal(lst, lat);
                                const double alt = p.alt().radians();
                                const double az  = p.az().radians();
                                return QVector3D(float(std::cos(alt) * std::cos(az)), float(std::cos(alt) * std::sin(az)),
                                       float(std::sin(alt)));
                            };
    const QVector3D c0       = horizontalVector(0.0, 0.0);
    const QVector3D c1       = horizontalVector(6.0, 0.0);
    const double latRad      = lat->radians();
    const QVector3D c2(float(std::cos(latRad)), 0.0f, float(std::sin(latRad)));
    QMatrix3x3 equToHoriz;
    equToHoriz(0, 0) = c0.x();
    equToHoriz(1, 0) = c0.y();
    equToHoriz(2, 0) = c0.z();
    equToHoriz(0, 1) = c1.x();
    equToHoriz(1, 1) = c1.y();
    equToHoriz(2, 1) = c1.z();
    equToHoriz(0, 2) = c2.x();
    equToHoriz(1, 2) = c2.y();
    equToHoriz(2, 2) = c2.z();

    const Projector::Projection type = m_proj->type();
    float cosMaxField = 0.0f;
    if (type == Projector::Gnomonic)
        cosMaxField = 0.02f;
    else if (type == Projector::Stereographic)
        cosMaxField = -1.0f;

    m_tileProgram.bind();
    m_tileProgram.setUniformValue("u_resolution", QVector2D(float(logical.width()), float(logical.height())));
    m_tileProgram.setUniformValue("u_zoom", float(vp.zoomFactor));
    m_tileProgram.setUniformValue("u_sizeMagLim", float(sizeMagLimit()));
    m_tileProgram.setUniformValue("u_rotCos", float(vp.rotationAngle.cos()));
    m_tileProgram.setUniformValue("u_rotSin", float(vp.rotationAngle.sin()));
    m_tileProgram.setUniformValue("u_mirror", vp.mirror ? -1.0f : 1.0f);
    m_tileProgram.setUniformValue("u_projType", int(type));
    m_tileProgram.setUniformValue("u_cosMaxField", cosMaxField);
    m_tileProgram.setUniformValue("u_altaz", vp.useAltAz ? 1 : 0);
    m_tileProgram.setUniformValue("u_refract", vp.useRefraction ? 1 : 0);
    m_tileProgram.setUniformValue("u_fillGround", vp.fillGround ? 1 : 0);
    m_tileProgram.setUniformValue("u_centerA", float(centerA));
    m_tileProgram.setUniformValue("u_sinY0", float(std::sin(focusY0)));
    m_tileProgram.setUniformValue("u_cosY0", float(std::cos(focusY0)));
    m_tileProgram.setUniformValue("u_y0", float(focusY0));
    m_tileProgram.setUniformValue("u_altCrit", float(SkyPoint::altCrit));
    m_tileProgram.setUniformValue("u_equToHoriz", equToHoriz);

    static const char *categoryTextures[NUM_POINT_CATEGORIES] = { "star",
                                                                  "open-cluster",
                                                                  "globular-cluster",
                                                                  "gaseous-nebula",
                                                                  "planetary-nebula",
                                                                  "galaxy",
                                                                  "galaxy-cluster" };
    for (int category = 0; category < NUM_POINT_CATEGORIES; ++category)
    {
        const quint32 texture = namedTexture(QLatin1String(categoryTextures[category]));
        m_gl->glActiveTexture(GL_TEXTURE0 + category);
        m_gl->glBindTexture(GL_TEXTURE_2D, texture);
        const QByteArray name = QByteArrayLiteral("u_tex") + QByteArray::number(category);
        m_tileProgram.setUniformValue(name.constData(), category);
    }
    m_gl->glActiveTexture(GL_TEXTURE0);

    for (const FrameTile &tile : std::as_const(m_frameTiles))
    {
        auto it = m_tiles.find(tile.key);
        if (it == m_tiles.end() || it->count <= 0 || !it->buffer.isCreated())
            continue;

        it->buffer.bind();
        m_gl->glEnableVertexAttribArray(0);
        m_gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(TileVertex),
                                    reinterpret_cast<const void *>(offsetof(TileVertex, ra)));
        m_gl->glEnableVertexAttribArray(1);
        m_gl->glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TileVertex),
                                    reinterpret_cast<const void *>(offsetof(TileVertex, mag)));
        m_gl->glEnableVertexAttribArray(2);
        m_gl->glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(TileVertex),
                                    reinterpret_cast<const void *>(offsetof(TileVertex, r)));
        m_gl->glEnableVertexAttribArray(3);
        m_gl->glVertexAttribPointer(3, 1, GL_UNSIGNED_BYTE, GL_FALSE, sizeof(TileVertex),
                                    reinterpret_cast<const void *>(offsetof(TileVertex, category)));
        for (int loc = 0; loc < 4; ++loc)
            m_vertexAttribDivisor(GLuint(loc), 1);

        m_tileProgram.setUniformValue("u_magLim", tile.magLimit);
        m_drawArraysInstanced(GL_TRIANGLES, 0, 6, it->count);
    }

    for (int loc = 0; loc < 4; ++loc)
    {
        m_vertexAttribDivisor(GLuint(loc), 0);
        m_gl->glDisableVertexAttribArray(GLuint(loc));
    }
    m_tileProgram.release();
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