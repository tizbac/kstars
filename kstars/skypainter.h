/*
    SkyPainter: class for painting onto the sky for KStars
    SPDX-FileCopyrightText: 2010 Henry de Valence <hdevalence@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "skycomponents/typedef.h"
#include "config-kstars.h"

#include <QList>
#include <QPainter>

#include <functional>

class ConstellationsArt;
class DeepSkyObject;
class KSComet;
class KSAsteroid;
class KSPlanetBase;
class KSEarthShadow;
class LineList;
class LineListLabel;
class Satellite;
class MosaicTiles;
class SkipHashList;
class SkyMap;
class SkyObject;
class SkyPoint;
class Supernova;
class CatalogObject;
class ImageOverlay;

/**
 * @brief Sink that receives the point sources of one sky tile.
 *
 * Painters that batch point sources per sky tile and project them on the GPU (SkyGLPainter)
 * build and cache one GPU buffer per tile. The sink is only used when a tile is (re)built, so
 * the surrounding per-object work runs once per tile instead of once per frame.
 */
class SkyTilePointSink
{
    public:
        virtual ~SkyTilePointSink() = default;

        /**
         * @brief Add a star to the tile.
         * @param raRad right ascension at the current epoch, in radians
         * @param decRad declination at the current epoch, in radians
         * @param mag magnitude
         * @param spectralType spectral type character (drives the colour)
         */
        virtual void addStar(double raRad, double decRad, float mag, char spectralType) = 0;

        /**
         * @brief Add a deep-sky object to the tile.
         * @param raRad right ascension at the current epoch, in radians
         * @param decRad declination at the current epoch, in radians
         * @param mag magnitude
         * @param sizeRad angular major-axis radius in radians (0 if unknown)
         * @param objectType SkyObject::TYPE of the object (drives the symbol)
         */
        virtual void addObject(double raRad, double decRad, float mag, float sizeRad, int objectType) = 0;
};

/// Callback filling one sky tile; only invoked when the tile has to be (re)built.
using SkyTileFill = std::function<void(SkyTilePointSink &)>;

/**
 * @brief Stable 64-bit identifier for a sky tile.
 * @param source identifies the owning component (its address)
 * @param trixel HTM trixel number within the component's mesh
 * @param kind distinguishes tile groups inside one component
 */
inline quint64 skyTileKey(quint64 source, quint32 trixel, quint32 kind = 0)
{
    quint64 hash = source * 0x9E3779B97F4A7C15ULL;
    hash ^= (quint64(trixel) << 8) ^ quint64(kind);
    return hash;
}

/**
 * @short Draws things on the sky, without regard to backend.
 * This class serves as an interface to draw objects onto the sky without
 * worrying about whether we are using a QPainter or OpenGL.
 */
class SkyPainter
{
    public:
        SkyPainter();

        virtual ~SkyPainter() = default;

        /** @short Set the pen of the painter **/
        virtual void setPen(const QPen &pen) = 0;

        /** @short Set the brush of the painter **/
        virtual void setBrush(const QBrush &brush) = 0;

        //FIXME: find a better way to do this.
        void setSizeMagLimit(float sizeMagLim);

        /**
         * Begin painting.
         * @note this function <b>must</b> be called before painting anything.
         * @see end()
         */
        virtual void begin() = 0;

        /**
         * End and finalize painting.
         * @note this function <b>must</b> be called after painting anything.
         * @note it is not guaranteed that anything will actually be drawn until end() is called.
         * @see begin();
         */
        virtual void end() = 0;

        ////////////////////////////////////
        //                                //
        // SKY DRAWING FUNCTIONS:         //
        //                                //
        ////////////////////////////////////

        /** @short Draw the sky background */
        virtual void drawSkyBackground() = 0;

        /**
         * @short Draw a line between points in the sky.
         * @param a the first point
         * @param b the second point
         * @note this function will skip lines not on screen and clip lines
         * that are only partially visible.
         */
        virtual void drawSkyLine(SkyPoint *a, SkyPoint *b) = 0;

        /**
         * @short Draw a polyline in the sky.
         * @param list a list of points in the sky
         * @param skipList a SkipList object used to control skipping line segments
         * @param label a pointer to the label for this line
         * @note it's more efficient to use this than repeated calls to drawSkyLine(),
         * because it avoids an extra points->size() -2 projections.
         */
        virtual void drawSkyPolyline(LineList *list, SkipHashList *skipList = nullptr,
                                     LineListLabel *label = nullptr) = 0;

        /**
         * @short Draw a polygon in the sky.
         * @param list a list of points in the sky
         * @param forceClip If true (default), it enforces clipping of the polygon, otherwise, it draws the
         * complete polygen without running any boundary checks.
         * @see drawSkyPolyline()
         */
        virtual void drawSkyPolygon(LineList *list, bool forceClip = true) = 0;

        /**
         * @short Draw a comet in the sky.
         * @param com comet to draw
         * @return true if a comet was drawn
         */
        virtual bool drawComet(KSComet *com) = 0;

        /**
         * @short Draw an asteroid in the sky.
         * @param ast asteroid to draw
         * @return true if a asteroid was drawn
         */
        virtual bool drawAsteroid(KSAsteroid *ast) = 0;

        /**
         * @short Draw a point source (e.g., a star).
         * @param loc the location of the source in the sky
         * @param mag the magnitude of the source
         * @param sp the spectral class of the source
         * @return true if a source was drawn
         */
        virtual bool drawPointSource(const SkyPoint *loc, float mag, char sp = 'A') = 0;

        /**
         * @brief Whether the painter renders point sources from cached GPU tiles.
         *
         * When true, components submit one call per visible sky tile with drawPointTile()
         * instead of calling drawPointSource() for every object, and skip per-object
         * coordinate preparation and projection on the CPU.
         */
        virtual bool usesTiledPoints() const
        {
            return false;
        }

        /**
         * @brief Draw one tile of point sources from a cached GPU buffer.
         *
         * @param key unique tile identifier, stable across frames
         * @param revision changes whenever the tile's content changes; the tile is rebuilt
         *        through @p fill only when the cached revision does not match
         * @param magLimit faint magnitude limit of this tile for the current frame
         * @param fill fills the tile through the supplied sink
         */
        virtual void drawPointTile(quint64 key, quint64 revision, float magLimit, const SkyTileFill &fill)
        {
            Q_UNUSED(key)
            Q_UNUSED(revision)
            Q_UNUSED(magLimit)
            Q_UNUSED(fill)
        }

        /**
        * @short Draw a deep sky object (loaded from the new implementation)
        * @param obj the object to draw
        * @param drawImage if true, try to draw the image of the object
        * @return true if it was drawn
        */
        virtual bool drawCatalogObject(const CatalogObject &obj) = 0;

        /**
             * @short Draw a planet
             * @param planet the planet to draw
             * @return true if it was drawn
             */
        virtual bool drawPlanet(KSPlanetBase *planet) = 0;

        /**
         * @short Draw the earths shadow on the moon (red-ish)
         * @param shadow the shadow to draw
         * @return true if it was drawn
         */
        virtual bool drawEarthShadow(KSEarthShadow *shadow) = 0;

        /**
         * @short Draw the symbols for the observing list
         * @param obs the observing list
         */
        virtual void drawObservingList(const QList<SkyObject *> &obs) = 0;

        /** @short Draw flags */
        virtual void drawFlags() = 0;

        /** @short Draw a satellite */
        virtual bool drawSatellite(Satellite *sat) = 0;

        /** @short Draw a Supernova */
        virtual bool drawSupernova(Supernova *sup) = 0;

        virtual void drawHorizon(bool filled, SkyPoint *labelPoint = nullptr,
                                 bool *drawLabel = nullptr) = 0;

        /** @short Get the width of a star of magnitude mag */
        float starWidth(float mag) const;

        /**
         * @short Draw a ConstellationsArt object
         * @param obj the object to draw
         * @return true if it was drawn
         */
        virtual bool drawConstellationArtImage(ConstellationsArt *obj) = 0;

        /**
         * @brief drawMosaicPanel Draws mosaic panel in planning or operation mode.
         * @return true if it was drawn
         */
#ifdef HAVE_INDI
        virtual bool drawMosaicPanel(MosaicTiles *obj) = 0;
#endif
        /**
         * @brief drawHips Draw HIPS all sky catalog
         * @param useCache if True, try to re-use last generated image instead of rendering a new image.
         * @return true if it was drawn
         */
        virtual bool drawHips(bool useCache = false) = 0;

        /**
         * @brief drawTerrain Draw the Terrain
         * @param useCache if True, try to re-use last generated image instead of rendering a new image.
         * @return true if it was drawn
         */
        virtual bool drawTerrain(bool useCache = false) = 0;

        /**
         * @brief drawImageOverlay Draws a user-supplied image onto the skymap
         * @param useCache if True, try to re-use last generated image instead of rendering a new image.
         * @return true if it was drawn
         */
        virtual bool drawImageOverlay(const QList<ImageOverlay> *imageOverlays, bool useCache = false) = 0;

    protected:
        /// Current star size magnitude limit (see setSizeMagLimit()).
        float sizeMagLimit() const
        {
            return m_sizeMagLim;
        }

    private:
        float m_sizeMagLim{ 10.0f };
};
