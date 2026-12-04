/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoZoneMapLayer.h"
#include "GeoZone.h"
#include "GeoZoneMapModel.h"
#include "GeoZoneShape.h"

#include <QtGui/QPainterPath>
#include <QtGui/private/qtriangulator_p.h>
#include <QtLocation/private/qdeclarativegeomap_p.h>
#include <QtPositioning/QGeoCircle>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGGeometryNode>
#include <QtQuick/QSGTextureMaterial>
#include <QtQuick/QSGTransformNode>
#include <QtQuick/QSGVertexColorMaterial>

#include <QtCore/QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>

namespace {

constexpr double kCircleTolerance = 0.25;   ///< Item pixels the polygon drawn for a circle may be inside it
constexpr double kMaxZoomDrift = 1.41;      ///< Scale change from the vertices, half a zoom level, before they are rebuilt
constexpr double kMaxOriginOffset = 1e5;    ///< Pixels from the item to the origin of the vertices before they are rebuilt
constexpr int kCachedDetailLevels = 3;      ///< Triangulations kept per polygon, for zooming back and forth
constexpr double kProbePixels = 100.0;      ///< Pixels between the points the transform from mercator to the item is found from
constexpr double kHighlightedStrokeWidth = 3.0; ///< Item pixels, of the outlines of highlighted zones
constexpr double kActiveStrokeWidth = 2.0;
constexpr double kInactiveStrokeWidth = 1.0;    ///< Thinner, like the fainter fill of zones not active now
constexpr double kMinEdgePixels = 1e-6;     ///< Edges shorter than this have no direction to stroke along

/// Keeps a ring on the side of the antimeridian of its first vertex
QList<QPointF> unwrapped(const QList<QPointF> &ring, double referenceX)
{
    QList<QPointF> result = ring;
    for (QPointF &point : result) {
        if ((point.x() - referenceX) > 0.5) {
            point.rx() -= 1;
        } else if ((point.x() - referenceX) < -0.5) {
            point.rx() += 1;
        }
    }
    return result;
}

QList<QPointF> toMercator(const QList<QGeoCoordinate> &ring)
{
    QList<QPointF> points;
    points.reserve(ring.count());
    for (const QGeoCoordinate &coordinate : ring) {
        points.append(GeoZoneShape::toMercator(coordinate));
    }
    return points;
}

constexpr qreal kActiveHatchAlpha = 0.6;
constexpr qreal kInactiveHatchAlpha = 0.25;  ///< Like the fainter fill of zones not active now

/// Hatching drawn with a repeated texture, which it owns
class HatchNode : public QSGGeometryNode
{
public:
    HatchNode()
    {
        QSGGeometry *const geometry = new QSGGeometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 0);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        setGeometry(geometry);
        setFlag(QSGNode::OwnsGeometry);
        _material.setFlag(QSGMaterial::Blending);
        _material.setHorizontalWrapMode(QSGTexture::Repeat);
        _material.setVerticalWrapMode(QSGTexture::Repeat);
        _material.setFiltering(QSGTexture::Linear);
        setMaterial(&_material);
    }

    /// Replaces the texture when the color changed
    void updateTexture(QQuickWindow *window, const QColor &color, qreal alpha)
    {
        if (_texture && (color == _color)) {
            return;
        }
        _color = color;
        _texture.reset(window->createTextureFromImage(GeoZoneMapLayer::hatchImage(color, alpha), QQuickWindow::TextureHasAlphaChannel));
        _material.setTexture(_texture.get());
        markDirty(QSGNode::DirtyMaterial);
    }

private:
    QSGTextureMaterial _material;
    std::unique_ptr<QSGTexture> _texture;
    QColor _color;
};

QSGGeometryNode *createColorNode()
{
    QSGGeometryNode *const node = new QSGGeometryNode();
    QSGGeometry *const geometry = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), 0);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    node->setGeometry(geometry);
    node->setMaterial(new QSGVertexColorMaterial());
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    return node;
}

/// Gives the group the geometry nodes drawing the vertices, each with at most GeoZoneMapLayer::maxNodeVertices of them
/// in their order, made by create
/// @param counts Gets the vertices of each node
template <typename VertexType, typename Create>
void uploadVertices(QSGNode *group, const QList<VertexType> &vertices, Create create, QList<int> &counts)
{
    constexpr qsizetype maxVertices = GeoZoneMapLayer::maxNodeVertices;
    const qsizetype count = vertices.count();
    const int nodeCount = static_cast<int>((count + maxVertices - 1) / maxVertices);
    while (group->childCount() > nodeCount) {
        QSGNode *const last = group->lastChild();
        group->removeChildNode(last);
        delete last;
    }
    while (group->childCount() < nodeCount) {
        group->appendChildNode(create());
    }
    qsizetype offset = 0;
    for (QSGNode *node = group->firstChild(); node; node = node->nextSibling()) {
        QSGGeometryNode *const geometryNode = static_cast<QSGGeometryNode*>(node);
        const int nodeVertices = static_cast<int>((std::min)(maxVertices, count - offset));
        geometryNode->geometry()->allocate(nodeVertices);
        memcpy(geometryNode->geometry()->vertexData(), vertices.constData() + offset, nodeVertices * sizeof(VertexType));
        geometryNode->markDirty(QSGNode::DirtyGeometry);
        counts.append(nodeVertices);
        offset += nodeVertices;
    }
}

} // namespace

GeoZoneMapLayer::GeoZoneMapLayer(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    // A picture in picture map is smaller than the window
    setClip(true);
}

GeoZoneMapLayer::~GeoZoneMapLayer()
{
}

void GeoZoneMapLayer::setMap(QQuickItem *map)
{
    if (map == _map) {
        return;
    }
    if (_mapView) {
        (void) disconnect(_mapView, nullptr, this, nullptr);
    }
    _map = map;
    _mapView = qobject_cast<QDeclarativeGeoMap*>(map);
    if (_mapView) {
        const auto cameraChanged = [this]() { polish(); };
        (void) connect(_mapView, &QDeclarativeGeoMap::visibleRegionChanged, this, cameraChanged);
        (void) connect(_mapView, &QDeclarativeGeoMap::zoomLevelChanged, this, cameraChanged);
        (void) connect(_mapView, &QDeclarativeGeoMap::centerChanged, this, cameraChanged);
        (void) connect(_mapView, &QDeclarativeGeoMap::bearingChanged, this, cameraChanged);
    }
    emit mapChanged();
    _scheduleRebuild();
}

void GeoZoneMapLayer::setModel(GeoZoneMapModel *model)
{
    if (model == _model) {
        return;
    }
    if (_model) {
        (void) disconnect(_model, nullptr, this, nullptr);
    }
    _model = model;
    _cache.clear();
    if (_model) {
        (void) connect(_model, &GeoZoneMapModel::shapesChanged, this, &GeoZoneMapLayer::_shapesChanged);
    }
    emit modelChanged();
    _scheduleRebuild();
}

QVariantList GeoZoneMapLayer::restrictionColors() const
{
    QVariantList colors;
    for (const QColor &color : _restrictionColors) {
        colors.append(color);
    }
    return colors;
}

void GeoZoneMapLayer::setRestrictionColors(const QVariantList &colors)
{
    QList<QColor> restrictionColors;
    for (const QVariant &color : colors) {
        restrictionColors.append(color.value<QColor>());
    }
    if (restrictionColors != _restrictionColors) {
        _restrictionColors = restrictionColors;
        emit stylesChanged();
        _scheduleRebuild();
    }
}

void GeoZoneMapLayer::setHighlightColor(const QColor &color)
{
    if (color != _highlightColor) {
        _highlightColor = color;
        emit stylesChanged();
        _scheduleRebuild();
    }
}

void GeoZoneMapLayer::setActiveFillAlpha(qreal alpha)
{
    if (alpha != _activeFillAlpha) {
        _activeFillAlpha = alpha;
        emit stylesChanged();
        _scheduleRebuild();
    }
}

void GeoZoneMapLayer::setInactiveFillAlpha(qreal alpha)
{
    if (alpha != _inactiveFillAlpha) {
        _inactiveFillAlpha = alpha;
        emit stylesChanged();
        _scheduleRebuild();
    }
}

void GeoZoneMapLayer::setOutlinesOnly(bool outlinesOnly)
{
    if (outlinesOnly != _outlinesOnly) {
        _outlinesOnly = outlinesOnly;
        emit stylesChanged();
        _scheduleRebuild();
    }
}

void GeoZoneMapLayer::_shapesChanged()
{
    // Shapes the model left out may be deleted, and new ones made at their addresses
    const QSet<const GeoZoneShape*> &shapes = _model->shapes();
    for (auto it = _cache.begin(); it != _cache.end();) {
        it = shapes.contains(it.key()) ? std::next(it) : _cache.erase(it);
    }
    _scheduleRebuild();
}

void GeoZoneMapLayer::_scheduleRebuild()
{
    _rebuildNeeded = true;
    polish();
}

void GeoZoneMapLayer::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    polish();
}

void GeoZoneMapLayer::updatePolish()
{
    _updateCamera();
}

bool GeoZoneMapLayer::_mercatorTransform(QTransform &transform) const
{
    if (!_mapView || (width() <= 0) || (height() <= 0)) {
        return false;
    }
    const auto toItem = [this](const QGeoCoordinate &coordinate) { return mapFromItem(_mapView, _mapView->fromCoordinate(coordinate, false)); };
    return mercatorTransform(_mapView->center(), _mapView->zoomLevel(), toItem, transform);
}

bool GeoZoneMapLayer::mercatorTransform(const QGeoCoordinate &center, double zoomLevel, const std::function<QPointF(const QGeoCoordinate&)> &toItem, QTransform &transform)
{
    // The map is flat, so mercator coordinates map to the item by an affine transform found from three points
    if (!center.isValid()) {
        return false;
    }
    const QPointF mercatorCenter = GeoZoneShape::toMercator(center);
    const double step = kProbePixels / GeoZoneShape::mercatorPixels(zoomLevel);
    // The probes stay within the projection, westwards near the antimeridian and northwards near its southern edge
    const double stepX = ((mercatorCenter.x() + step) < 1.0) ? step : -step;
    const double stepY = ((mercatorCenter.y() + step) < 1.0) ? step : -step;
    const QPointF centerPoint = toItem(center);
    const QPointF eastPoint = toItem(GeoZoneShape::fromMercator(mercatorCenter + QPointF(stepX, 0)));
    const QPointF southPoint = toItem(GeoZoneShape::fromMercator(mercatorCenter + QPointF(0, stepY)));
    for (const QPointF &point : { centerPoint, eastPoint, southPoint }) {
        if (!std::isfinite(point.x()) || !std::isfinite(point.y())) {
            return false;
        }
    }

    const double m11 = (eastPoint.x() - centerPoint.x()) / stepX;
    const double m12 = (eastPoint.y() - centerPoint.y()) / stepX;
    const double m21 = (southPoint.x() - centerPoint.x()) / stepY;
    const double m22 = (southPoint.y() - centerPoint.y()) / stepY;
    transform = QTransform(m11, m12, m21, m22,
                           centerPoint.x() - ((m11 * mercatorCenter.x()) + (m21 * mercatorCenter.y())),
                           centerPoint.y() - ((m12 * mercatorCenter.x()) + (m22 * mercatorCenter.y())));
    return transform.isInvertible();
}

void GeoZoneMapLayer::_updateCamera()
{
    QTransform transform;
    if (!_mercatorTransform(transform)) {
        // Built again once the map can be projected
        _rebuildNeeded = true;
        if (vertexCount() > 0) {
            _fillVertices.clear();
            _hatchVertices[0].clear();
            _hatchVertices[1].clear();
            _strokeVertices.clear();
            _geometryDirty = true;
            emit vertexCountChanged();
            update();
        }
        return;
    }

    const double scale = std::hypot(transform.m11(), transform.m12());
    const QPointF originPoint = transform.map(_origin);
    const bool drifted = (_scale <= 0) || ((scale / _scale) > kMaxZoomDrift) || ((_scale / scale) > kMaxZoomDrift) ||
                         (std::abs(originPoint.x()) > kMaxOriginOffset) || (std::abs(originPoint.y()) > kMaxOriginOffset);
    if (_rebuildNeeded || drifted) {
        _rebuild(transform);
    }

    // Vertices are (mercator - origin) * scale, so the item point of a vertex is transform(origin) + transform' * vertex / scale
    const QPointF origin = transform.map(_origin);
    _matrix = QMatrix4x4(static_cast<float>(transform.m11() / _scale), static_cast<float>(transform.m21() / _scale), 0, static_cast<float>(origin.x()),
                         static_cast<float>(transform.m12() / _scale), static_cast<float>(transform.m22() / _scale), 0, static_cast<float>(origin.y()),
                         0, 0, 1, 0,
                         0, 0, 0, 1);
    update();
}

QColor GeoZoneMapLayer::_restrictionColor(int restriction) const
{
    return ((restriction >= 0) && (restriction < _restrictionColors.count())) ? _restrictionColors[restriction] : QColor(Qt::gray);
}

void GeoZoneMapLayer::_rebuild(const QTransform &mercatorToItem)
{
    _rebuildNeeded = false;
    _origin = mercatorToItem.inverted().map(QPointF(width() / 2, height() / 2));
    _scale = std::hypot(mercatorToItem.m11(), mercatorToItem.m12());
    _fillVertices.clear();
    _hatchVertices[0].clear();
    _hatchVertices[1].clear();
    _strokeVertices.clear();
    _geometryDirty = true;

    QList<const GeoZoneShape*> shapes = _model ? _model->shapes().values() : QList<const GeoZoneShape*>();
    // The most restrictive zones are drawn last, on top, the others in the same order on each rebuild
    std::sort(shapes.begin(), shapes.end(), [](const GeoZoneShape *a, const GeoZoneShape *b) {
        const int severityA = GeoZone::restrictionSeverity(a->zone()->restriction());
        const int severityB = GeoZone::restrictionSeverity(b->zone()->restriction());
        return (severityA != severityB) ? (severityA > severityB) : std::less<>()(a, b);
    });

    const auto premultiplied = [](const QColor &color, qreal alpha) {
        const qreal a = color.alphaF() * alpha;
        return std::array<uchar, 4>{ static_cast<uchar>(std::lround(color.redF() * a * 255)), static_cast<uchar>(std::lround(color.greenF() * a * 255)),
                                     static_cast<uchar>(std::lround(color.blueF() * a * 255)), static_cast<uchar>(std::lround(a * 255)) };
    };
    for (const GeoZoneShape *shape : std::as_const(shapes)) {
        const Triangulation &triangulation = _triangulation(shape, _model->detailLevel());
        const GeoZone *const zone = shape->zone();
        const bool active = zone->active();
        const bool highlighted = _model->highlighted(zone);
        // Shapes are drawn on the copy of the world nearest to the view
        const double shiftX = std::round(_origin.x() - triangulation.center.x());
        const auto toVertex = [this, shiftX](const QPointF &mercator) {
            return QPointF((mercator.x() + shiftX - _origin.x()) * _scale, (mercator.y() - _origin.y()) * _scale);
        };

        const QColor restrictionColor = _restrictionColor(static_cast<int>(zone->restriction()));
        const auto fill = premultiplied(restrictionColor, active ? _activeFillAlpha : _inactiveFillAlpha);
        QList<HatchVertex> *const hatch = (zone->restriction() == GeoZone::Prohibited) ? &_hatchVertices[active ? 0 : 1] : nullptr;
        for (qsizetype i = 0; !_outlinesOnly && (i < triangulation.triangles.count()); i++) {
            const QPointF point = toVertex(triangulation.triangles[i]);
            _fillVertices.append(Vertex{ static_cast<float>(point.x()), static_cast<float>(point.y()), fill[0], fill[1], fill[2], fill[3] });
            if (hatch) {
                hatch->append(HatchVertex{ static_cast<float>(point.x()), static_cast<float>(point.y()),
                                           static_cast<float>(point.x() / hatchSpacing), static_cast<float>(point.y() / hatchSpacing) });
            }
        }

        // Outlines as quads with square caps, which cover the joins
        const auto stroke = premultiplied(highlighted ? _highlightColor : restrictionColor, 1);
        const double halfWidth = (highlighted ? kHighlightedStrokeWidth : (active ? kActiveStrokeWidth : kInactiveStrokeWidth)) / 2;
        const auto appendStrokeVertex = [this, &stroke](const QPointF &point) {
            _strokeVertices.append(Vertex{ static_cast<float>(point.x()), static_cast<float>(point.y()), stroke[0], stroke[1], stroke[2], stroke[3] });
        };
        for (const QList<QPointF> &ring : triangulation.rings) {
            for (qsizetype i = 0; i < ring.count(); i++) {
                const QPointF a = toVertex(ring[i]);
                const QPointF b = toVertex(ring[(i + 1) % ring.count()]);
                const QPointF direction = b - a;
                const double length = std::hypot(direction.x(), direction.y());
                if (length < kMinEdgePixels) {
                    continue;
                }
                const QPointF along = direction * (halfWidth / length);
                const QPointF across(-along.y(), along.x());
                const QPointF start = a - along;
                const QPointF end = b + along;
                appendStrokeVertex(start + across);
                appendStrokeVertex(start - across);
                appendStrokeVertex(end + across);
                appendStrokeVertex(end + across);
                appendStrokeVertex(start - across);
                appendStrokeVertex(end - across);
            }
        }
    }
    emit vertexCountChanged();
}

const GeoZoneMapLayer::Triangulation &GeoZoneMapLayer::_triangulation(const GeoZoneShape *shape, int detailLevel)
{
    // Polygons change with the detail level, circles with the segments their size takes until the vertices are rebuilt
    if (shape->isCircle()) {
        const GeoZoneMercatorBounds &bounds = shape->mercatorBounds();
        detailLevel = circleSegments((std::max)(bounds.width(), bounds.height()) * _scale * kMaxZoomDrift / 2);
    }
    QList<CachedShape> &levels = _cache[shape];
    for (const CachedShape &cached : std::as_const(levels)) {
        if (cached.detailLevel == detailLevel) {
            return cached.triangulation;
        }
    }
    if (levels.count() >= kCachedDetailLevels) {
        levels.removeFirst();
    }
    levels.append({ detailLevel, shape->isCircle() ? triangulateCircle(shape->center(), shape->radius(), detailLevel)
                                                   : triangulatePolygon(shape->mercatorRings(detailLevel)) });
    return levels.last().triangulation;
}

int GeoZoneMapLayer::circleSegments(double radiusPixels)
{
    if (!(radiusPixels > kCircleTolerance)) {
        return minCircleSegments;
    }
    // The middle of a side of a polygon of n sides is radius * (1 - cos(pi / n)) inside its circle
    const double segments = M_PI / std::acos(1 - (kCircleTolerance / radiusPixels));
    if (!(segments < maxCircleSegments)) {
        return maxCircleSegments;
    }
    return (std::max)(minCircleSegments, 4 * static_cast<int>(std::ceil(segments / 4)));
}

GeoZoneMapLayer::Triangulation GeoZoneMapLayer::triangulatePolygon(const QList<QList<QPointF>> &rings)
{
    Triangulation result;
    if (rings.isEmpty() || (rings.first().count() < 3)) {
        return result;
    }

    const double referenceX = rings.first().first().x();
    double minX = qInf();
    double minY = qInf();
    double maxX = -qInf();
    double maxY = -qInf();
    for (const QList<QPointF> &ring : rings) {
        const QList<QPointF> points = unwrapped(ring, referenceX);
        for (const QPointF &point : points) {
            minX = (std::min)(minX, point.x());
            minY = (std::min)(minY, point.y());
            maxX = (std::max)(maxX, point.x());
            maxY = (std::max)(maxY, point.y());
        }
        if (points.count() >= 3) {
            result.rings.append(points);
        }
    }
    result.center = QPointF((minX + maxX) / 2, (minY + maxY) / 2);
    const double extent = (std::max)(maxX - minX, maxY - minY);
    if (!(extent > 0)) {
        return result;
    }

    // The triangulator rounds to 1/32 of a unit and supports coordinates up to 2^21 / 32, within a few centimeters
    // for a zone 100 km across
    const double scale = 65000.0 / extent;
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const QList<QPointF> &ring : std::as_const(result.rings)) {
        path.moveTo((ring.first().x() - minX) * scale, (ring.first().y() - minY) * scale);
        for (qsizetype i = 1; i < ring.count(); i++) {
            path.lineTo((ring[i].x() - minX) * scale, (ring[i].y() - minY) * scale);
        }
        path.closeSubpath();
    }

    const QTriangleSet triangles = qTriangulate(path, QTransform(), 1, true);
    const int indexCount = triangles.indices.size();
    result.triangles.reserve(indexCount);
    const auto vertexAt = [&triangles, minX, minY, scale](quint32 index) {
        return QPointF(minX + (triangles.vertices[2 * index] / scale), minY + (triangles.vertices[(2 * index) + 1] / scale));
    };
    if (triangles.indices.type() == QVertexIndexVector::UnsignedInt) {
        const quint32 *const indices = static_cast<const quint32*>(triangles.indices.data());
        for (int i = 0; i < indexCount; i++) {
            result.triangles.append(vertexAt(indices[i]));
        }
    } else {
        const quint16 *const indices = static_cast<const quint16*>(triangles.indices.data());
        for (int i = 0; i < indexCount; i++) {
            result.triangles.append(vertexAt(indices[i]));
        }
    }
    return result;
}

GeoZoneMapLayer::Triangulation GeoZoneMapLayer::triangulateCircle(const QGeoCoordinate &center, double radius, int segments)
{
    Triangulation result;
    if (!center.isValid() || !(radius > 0) || (segments < 3)) {
        return result;
    }
    QList<QGeoCoordinate> ring;
    for (int i = 0; i < segments; i++) {
        ring.append(center.atDistanceAndAzimuth(radius, (360.0 * i) / segments));
    }
    const QPointF mercatorCenter = GeoZoneShape::toMercator(center);
    const QList<QPointF> points = unwrapped(toMercator(ring), mercatorCenter.x());
    result.rings.append(points);
    result.center = mercatorCenter;
    result.triangles.reserve(points.count() * 3);
    for (qsizetype i = 0; i < points.count(); i++) {
        result.triangles.append(mercatorCenter);
        result.triangles.append(points[i]);
        result.triangles.append(points[(i + 1) % points.count()]);
    }
    return result;
}

QImage GeoZoneMapLayer::hatchImage(const QColor &color, qreal alpha)
{
    // A line across the diagonal, wrapping around in both directions, anti-aliased by sampling each pixel 4 x 4 times
    constexpr int samples = 4;
    constexpr double lineWidth = hatchTextureSize * 0.22;  ///< Along the edges, about 1.5 item pixels across the line
    QImage image(hatchTextureSize, hatchTextureSize, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < hatchTextureSize; y++) {
        QRgb *const line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < hatchTextureSize; x++) {
            int covered = 0;
            for (int i = 0; i < samples * samples; i++) {
                const double sum = x + y + ((i % samples) + 0.5) / samples + ((i / samples) + 0.5) / samples;
                covered += (std::fmod(sum, hatchTextureSize) < lineWidth) ? 1 : 0;
            }
            const double a = color.alphaF() * alpha * covered / (samples * samples);
            line[x] = qRgba(qRound(color.redF() * a * 255), qRound(color.greenF() * a * 255), qRound(color.blueF() * a * 255), qRound(a * 255));
        }
    }
    return image;
}

QSGNode *GeoZoneMapLayer::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *data)
{
    Q_UNUSED(data);

    // Groups of the nodes of the fills, of the hatching of the active then inactive prohibited zones, and of the outlines
    QSGTransformNode *root = static_cast<QSGTransformNode*>(oldNode);
    if (!root) {
        root = new QSGTransformNode();
        for (int i = 0; i < 4; i++) {
            root->appendChildNode(new QSGNode());
        }
        _geometryDirty = true;
    }
    QSGNode *const fills = root->childAtIndex(0);
    QSGNode *const hatches[2] = { root->childAtIndex(1), root->childAtIndex(2) };
    QSGNode *const strokes = root->childAtIndex(3);

    if (_geometryDirty) {
        _geometryDirty = false;
        static_assert(sizeof(Vertex) == sizeof(QSGGeometry::ColoredPoint2D));
        static_assert(sizeof(HatchVertex) == sizeof(QSGGeometry::TexturedPoint2D));
        static_assert((maxNodeVertices % 6) == 0);
        _nodeVertexCounts.clear();
        uploadVertices(fills, _fillVertices, createColorNode, _nodeVertexCounts);
        for (int i = 0; i < 2; i++) {
            uploadVertices(hatches[i], _hatchVertices[i], []() { return new HatchNode(); }, _nodeVertexCounts);
        }
        uploadVertices(strokes, _strokeVertices, createColorNode, _nodeVertexCounts);
    }

    const QColor hatchColor = _restrictionColor(GeoZone::Prohibited);
    for (int i = 0; i < 2; i++) {
        for (QSGNode *node = hatches[i]->firstChild(); node; node = node->nextSibling()) {
            static_cast<HatchNode*>(node)->updateTexture(window(), hatchColor, (i == 0) ? kActiveHatchAlpha : kInactiveHatchAlpha);
        }
    }

    root->setMatrix(_matrix);
    root->markDirty(QSGNode::DirtyMatrix);
    return root;
}
