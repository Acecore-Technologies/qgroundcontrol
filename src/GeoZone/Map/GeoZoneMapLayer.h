/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QMatrix4x4>
#include <QtGui/QTransform>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>

#include <functional>

class GeoZoneMapModel;
class GeoZoneShape;
class QDeclarativeGeoMap;

/// Draws the polygons and circles of a GeoZoneMapModel on a map in scene graph nodes, the fills, diagonal hatching
/// over the prohibited zones so that their color isn't their only cue, then the outlines, instead of one map item per
/// shape. Shapes are triangulated once per detail level in Web Mercator
/// coordinates, kept for the last few levels while the model shows them, and moved with the map by a transform, so
/// panning, zooming and rotating only rebuild the vertices when the zoom changes by half a level. Circles have the
/// segments their size on the map needs, see circleSegments, so that the many small ones of a country seen whole take
/// few vertices. The vertices are drawn by as many nodes as it takes to keep each within maxNodeVertices. Add it as a
/// child of the map filling it; it doesn't take mouse events. The map is expected to be flat, tilted maps aren't
/// supported.
class GeoZoneMapLayer : public QQuickItem
{
    Q_OBJECT
    Q_MOC_INCLUDE("GeoZoneMapModel.h")

    Q_PROPERTY(QQuickItem       *map                READ map                WRITE setMap                NOTIFY mapChanged FINAL)
    Q_PROPERTY(GeoZoneMapModel  *model              READ model              WRITE setModel              NOTIFY modelChanged FINAL)
    Q_PROPERTY(QVariantList     restrictionColors   READ restrictionColors  WRITE setRestrictionColors  NOTIFY stylesChanged FINAL)  ///< Colors by GeoZone::Restriction
    Q_PROPERTY(QColor           highlightColor      READ highlightColor     WRITE setHighlightColor     NOTIFY stylesChanged FINAL)
    Q_PROPERTY(qreal            activeFillAlpha     READ activeFillAlpha    WRITE setActiveFillAlpha    NOTIFY stylesChanged FINAL)
    Q_PROPERTY(qreal            inactiveFillAlpha   READ inactiveFillAlpha  WRITE setInactiveFillAlpha  NOTIFY stylesChanged FINAL)
    Q_PROPERTY(bool             outlinesOnly        READ outlinesOnly       WRITE setOutlinesOnly       NOTIFY stylesChanged FINAL)  ///< Leaves out the fills and the hatching
    Q_PROPERTY(int              vertexCount         READ vertexCount        NOTIFY vertexCountChanged FINAL)    ///< Vertices drawn, for tests

public:
    explicit GeoZoneMapLayer(QQuickItem *parent = nullptr);
    ~GeoZoneMapLayer() override;

    QQuickItem *map() const { return _map; }
    void setMap(QQuickItem *map);
    GeoZoneMapModel *model() const { return _model; }
    void setModel(GeoZoneMapModel *model);
    QVariantList restrictionColors() const;
    void setRestrictionColors(const QVariantList &colors);
    QColor highlightColor() const { return _highlightColor; }
    void setHighlightColor(const QColor &color);
    qreal activeFillAlpha() const { return _activeFillAlpha; }
    void setActiveFillAlpha(qreal alpha);
    qreal inactiveFillAlpha() const { return _inactiveFillAlpha; }
    void setInactiveFillAlpha(qreal alpha);
    bool outlinesOnly() const { return _outlinesOnly; }
    void setOutlinesOnly(bool outlinesOnly);
    int vertexCount() const { return static_cast<int>((_fillVertices.count() + _hatchVertices[0].count() + _hatchVertices[1].count() + _strokeVertices.count())); }
    /// @return Vertices of each scene graph node drawing them, as of the last frame, for tests
    QList<int> nodeVertexCounts() const { return _nodeVertexCounts; }

    /// Vertices a scene graph node of the layer has at most, in whole triangles and outline segments. The renderer
    /// draws the nodes of a material merged once their transform changes, and then refers to the vertices with 16 bit
    /// indexes, which start again from 0 for a node only when it doesn't fit in the indexes left: of a node with more
    /// vertices, it draws the first 65536 again instead of the others.
    static constexpr int maxNodeVertices = 65532;
    static constexpr int minCircleSegments = 8;
    static constexpr int maxCircleSegments = 72;
    /// @return Segments of the polygon drawn for a circle of the radius in item pixels, which stays within a quarter
    ///         of a pixel of it up to maxCircleSegments, in steps of 4 so that few triangulations are needed
    static int circleSegments(double radiusPixels);

    static constexpr double hatchSpacing = 10;  ///< Item pixels from one hatching line to the next along x or y, about 7 at right angles to them
    static constexpr int hatchTextureSize = 16; ///< Pixels of the repeated texture of one hatching period
    /// @return Texture of one period of the hatching, a diagonal line of the color with the alpha, premultiplied
    static QImage hatchImage(const QColor &color, qreal alpha);

    /// Shape of a map item in Web Mercator coordinates, see GeoZoneShape::toMercator
    struct Triangulation {
        QList<QPointF> triangles;       ///< Fill, three vertices per triangle
        QList<QList<QPointF>> rings;    ///< Outlines, unclosed
        QPointF center;                 ///< Of the bounds, for wrapping around the antimeridian
    };
    /// @return Triangulated polygon with holes, filled even-odd
    static Triangulation triangulatePolygon(const QList<QList<QPointF>> &rings);
    /// @return Triangulated circle of the radius in meters, as a polygon of the segments following the geodesic circle
    static Triangulation triangulateCircle(const QGeoCoordinate &center, double radius, int segments = maxCircleSegments);

    /// Finds the affine transform from Web Mercator to item coordinates of a flat map
    /// @param toItem Item position of a coordinate on the map, not finite for coordinates it can't project
    /// @return false when the map can't be projected
    static bool mercatorTransform(const QGeoCoordinate &center, double zoomLevel, const std::function<QPointF(const QGeoCoordinate&)> &toItem, QTransform &transform);

signals:
    void mapChanged();
    void modelChanged();
    void stylesChanged();
    void vertexCountChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data) override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void updatePolish() override;

private:
    /// Vertex of the scene graph geometry, matching QSGGeometry::ColoredPoint2D
    struct Vertex {
        float x;
        float y;
        uchar r;
        uchar g;
        uchar b;
        uchar a;
    };

    /// Vertex of the hatching, matching QSGGeometry::TexturedPoint2D
    struct HatchVertex {
        float x;
        float y;
        float tx;
        float ty;
    };

    struct CachedShape {
        int detailLevel = -1;           ///< Of the polygon rings triangulated, see GeoZoneShape::mercatorRings, or the segments of a circle
        Triangulation triangulation;
    };

    void _shapesChanged();
    void _scheduleRebuild();
    void _updateCamera();
    /// @return Mercator to item coordinates, an invalid transform without a map
    bool _mercatorTransform(QTransform &transform) const;
    void _rebuild(const QTransform &mercatorToItem);
    /// @param detailLevel Of the polygons, see GeoZoneMapModel::detailLevel. Circles have the segments of their size
    ///        at the scale of the vertices.
    const Triangulation &_triangulation(const GeoZoneShape *shape, int detailLevel);
    QColor _restrictionColor(int restriction) const;

    QPointer<QDeclarativeGeoMap> _mapView;
    QPointer<QQuickItem> _map;
    QPointer<GeoZoneMapModel> _model;
    QList<QColor> _restrictionColors;
    QColor _highlightColor = Qt::white;
    qreal _activeFillAlpha = 0.25;
    qreal _inactiveFillAlpha = 0.08;
    bool _outlinesOnly = false;

    QHash<const GeoZoneShape*, QList<CachedShape>> _cache;   ///< Of the shapes of the model, the latest detail levels last
    bool _rebuildNeeded = true;
    QPointF _origin;                    ///< Mercator coordinates at the origin of the vertices
    double _scale = 0;                  ///< Pixels per mercator unit of the vertices
    QMatrix4x4 _matrix;                 ///< Vertices to item coordinates
    QList<Vertex> _fillVertices;
    QList<HatchVertex> _hatchVertices[2];   ///< Of the active then the inactive prohibited zones
    QList<Vertex> _strokeVertices;
    bool _geometryDirty = false;
    QList<int> _nodeVertexCounts;       ///< Written while the scene graph is synchronized, when the GUI thread waits
};
