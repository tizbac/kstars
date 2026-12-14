/*
    SkyPainter OpenGL backend: core-profile GL renderer for the skymap
    SPDX-FileCopyrightText: 2010 Henry de Valence <hdevalence@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "skyobjects/skyobject.h"
#include "skypainter.h"

#include <QColor>
#include <QElapsedTimer>
#include <QOpenGLBuffer>
#include <QOpenGLShaderProgram>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QPointF>
#include <QVector>

class QOpenGLContext;
class QOpenGLFunctions;
class QOpenGLWidget;
class HIPSRenderer;
class Projector;

/**
 * @brief Ear-clipping triangulation of a simple (possibly concave) polygon.
 *
 * The OpenGL backend has no fixed-function polygon filling, so concave regions such as the
 * ground below the horizon are triangulated on the CPU and drawn as a triangle list.
 * @param polygon The polygon vertices, in screen coordinates.
 * @return One entry per triangle, with its three vertices in order. Empty when the polygon
 *         has fewer than three vertices or is degenerate.
 */
QVector<QVector<QPointF>> triangulatePolygon(const QVector<QPointF> &polygon);

/**
 * @brief Draws the skymap with OpenGL, without regard to the QPainter backend.
 *
 * This is the core-profile implementation of @ref SkyPainter: stars, catalog objects and
 * planets are textured quads, lines and fills are vertex batches, and everything goes through
 * GLSL shaders — no fixed-function pipeline. Labels and interface overlays are not drawn here;
 * they are composited with QPainter on top by @ref SkyMapGLDraw.
 *
 * All GL resources are created lazily by initialize(), which must be called with a current
 * context; the objects are recreated automatically if the context is lost.
 */
class SkyGLPainter : public SkyPainter
{
    public:
        explicit SkyGLPainter(QOpenGLWidget * widget, SkyMap * map);
        ~SkyGLPainter() override;

        // *********************** SkyPainter interface *********************** //

        void setPen(const QPen & pen) override;
        void setBrush(const QBrush & brush) override;
        void begin() override;
        void end() override;
        void drawSkyBackground() override;
        void drawSkyLine(SkyPoint * a, SkyPoint * b) override;
        void drawSkyPolyline(LineList * list, SkipHashList *skipList = nullptr,
                             LineListLabel *label = nullptr) override;
        void drawSkyPolygon(LineList * list, bool forceClip = true) override;
        bool drawComet(KSComet * com) override;
        bool drawAsteroid(KSAsteroid * ast) override;
        bool drawPointSource(const SkyPoint * loc, float mag, char sp = 'A') override;
        bool drawCatalogObject(const CatalogObject & obj) override;

        /**
         * @brief True when the tiled point pass is available (shader and instancing supported).
         *
         * Point sources are then submitted per sky tile through drawPointTile(), cached in
         * one GPU buffer per tile, culled by the callers' visible-trixel iteration and
         * projected in the vertex shader instead of per object on the CPU.
         */
        bool usesTiledPoints() const override;
        void drawPointTile(quint64 key, quint64 revision, float magLimit, const SkyTileFill & fill) override;
        bool drawPlanet(KSPlanetBase * planet) override;
        bool drawEarthShadow(KSEarthShadow * shadow) override;
        void drawObservingList(const QList<SkyObject *> &obs) override;
        void drawFlags() override;
        bool drawSatellite(Satellite * sat) override;
        bool drawSupernova(Supernova * sup) override;
        void drawHorizon(bool filled, SkyPoint *labelPoint = nullptr,
                         bool *drawLabel = nullptr) override;
        bool drawConstellationArtImage(ConstellationsArt * obj) override;
#ifdef HAVE_INDI
        bool drawMosaicPanel(MosaicTiles * obj) override;
#endif
        bool drawHips(bool useCache = false) override;
        bool drawTerrain(bool useCache = false) override;
        bool drawImageOverlay(const QList<ImageOverlay> *imageOverlays, bool useCache = false) override;

        /**
         * @brief Create (or recreate after a context loss) the shader and buffer objects.
         * @return true when the renderer is ready to draw. Must be called with a current
         *         GL context; begin() calls it automatically.
         */
        bool initialize();

    private:
        /// A vertex of a textured quad: screen position, texture coordinates and color.
        struct TexturedVertex
        {
            float x, y;
            float u, v;
            float r, g, b, a;
        };

        /// A vertex of a solid line or fill: screen position and color.
        struct SolidVertex
        {
            float x, y;
            float r, g, b, a;
        };

        /// A textured rectangle queued for drawing (planet image, constellation art, text, HiPS).
        struct Sprite
        {
            QImage image;
            /// The four quad corners in screen coordinates: top-left, top-right, bottom-right, bottom-left.
            QVector < QPointF > corners;
            QColor color { Qt::white };
            /// True for images with a stable buffer (planet discs, constellation art) whose
            /// texture can be cached; transient images are uploaded and released per frame.
            bool cached { false };
        };

        /// Texture categories for the batched point pass; mirrors the QPainter symbol mapping.
        enum PointCategory
        {
            CAT_STAR = 0,
            CAT_OPEN_CLUSTER,
            CAT_GLOBULAR_CLUSTER,
            CAT_GASEOUS_NEBULA,
            CAT_PLANETARY_NEBULA,
            CAT_GALAXY,
            CAT_GALAXY_CLUSTER,
            NUM_POINT_CATEGORIES
        };

        bool compilePrograms();
        void setupBuffers();

        /// Texture for a named image from the TextureManager, cached by name.
        quint32 namedTexture(const QString & name);
        /// Upload an image to a new texture; the caller owns it and must deleteTexture().
        quint32 uploadTexture(const QImage & image);
        void deleteTexture(quint32 texture);
        /// Texture for a stable image (planet, constellation art), cached by its address.
        quint32 cachedImageTexture(const QImage & image);

        void addPoint(const QPointF & pos, SkyObject::TYPE type, float size, const QColor & color);
        /// addPoint() with the star color picked from the spectral type and the star color options.
        void addSpectralPoint(const QPointF & pos, SkyObject::TYPE type, float size, char spectralType);
        void addLine(const QPointF & a, const QPointF & b, const QColor & color);
        void addSolidTriangle(const QPointF & a, const QPointF & b, const QPointF & c, const QColor & color);
        void queueSprite(const QImage & image, const QVector < QPointF > &corners, const QColor & color,
                         bool cached = false);
        /// Rasterize @a text and queue it as a sprite anchored at @a pos.
        void queueTextSprite(const QPointF & pos, const QString & text, const QFont & font, const QColor & color);

        /// One point of a GPU-projected sky tile (per-instance attributes of the tiled pass).
        struct TileVertex
        {
            float ra, dec;      ///< current-epoch coordinates in radians
            float mag;
            /// Angular radius in radians for deep-sky objects; negative for stars, whose
            /// symbol size is derived from the magnitude in the shader.
            float sizeRad;
            quint8 r, g, b, a;
            quint8 category;    ///< symbol texture index (see PointCategory)
            quint8 pad[3];
        };
        struct TileEntry
        {
            QOpenGLBuffer buffer { QOpenGLBuffer::VertexBuffer };
            quint64 revision { 0 };
            int count { 0 };
        };
        struct FrameTile
        {
            quint64 key;
            float magLimit;
        };
        class TileSink;

        void flushFills();
        void flushLines();
        void flushPoints();
        void flushTiles();
        void flushSprites(const QVector < Sprite > &sprites);
        /// Release the cached tile buffers (context loss or destruction).
        void clearTileCache();
        /// Resolve the instancing entry points; the tiled pass stays off without them.
        bool initTilePass();

        static PointCategory categoryForType(SkyObject::TYPE type);
        /// Color of a star of the given spectral type, honouring the star color options.
        QColor colorForSpectralType(char spectralType);

        QOpenGLWidget *m_widget;
        SkyMap *m_skyMap;
        const Projector *m_proj { nullptr };
        QOpenGLFunctions *m_gl { nullptr };
        QOpenGLContext *m_context { nullptr };
        bool m_ready { false };

        /// Textured quads: a_pos, a_uv, a_color, sampled through u_texture.
        QOpenGLShaderProgram m_texturedProgram;
        /// Solid lines and fills: a_pos, a_color.
        QOpenGLShaderProgram m_solidProgram;
        /// GPU-projected point tiles: per-instance attributes, instanced quads.
        QOpenGLShaderProgram m_tileProgram;
        bool m_tileReady { false };
        QOpenGLBuffer m_texturedBuffer;
        QOpenGLBuffer m_solidBuffer;

        /// Cached GPU buffers of the visible sky tiles, keyed by the callers' tile id.
        QHash < quint64, TileEntry > m_tiles;
        /// Scratch vertex storage used while (re)building a tile.
        QVector < TileVertex > m_tileScratch;
        /// Tiles submitted for the current frame (in submission order).
        QVector < FrameTile > m_frameTiles;
        void (*m_drawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei)
        {
            nullptr
        };
        void (*m_vertexAttribDivisor)(GLuint, GLuint)
        {
            nullptr
        };

        QVector < TexturedVertex > m_points[NUM_POINT_CATEGORIES];
        QVector < SolidVertex > m_lines;
        /// Pen width the current line batch was queued with; a change flushes the batch.
        float m_lineBatchWidth { -1.0f };
        QVector < SolidVertex > m_fills;
        /// Planets, constellation art, markers and text: above the stars.
        QVector < Sprite > m_topSprites;

        QHash < QString, quint32 > m_namedTextures;
        QHash < quintptr, quint32 > m_imageTextures;

        QColor m_penColor { Qt::white };
        float m_penWidth { 1.0f };
        QColor m_brushColor { Qt::white };
        bool m_hasBrush { true };

        // HiPS cache, mirroring the QPainter backend's refresh behavior
        HIPSRenderer *m_hipsRenderer { nullptr };
        QImage m_hipsImage;
        QElapsedTimer m_hipsTimer;
        int m_hipsViewWidth { -1 };
        int m_hipsViewHeight { -1 };
        double m_hipsViewZoom { -1 };
        /// The HiPS texture is re-uploaded only when m_hipsImage was re-rendered.
        quint32 m_hipsTexture { 0 };
        qint64 m_hipsVersion { 0 };
        qint64 m_hipsTextureVersion { -1 };
};