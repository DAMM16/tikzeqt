#ifndef PICTURESCENE_H
#define PICTURESCENE_H

#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QGraphicsObject>
#include <QGraphicsEllipseItem>
#include <QGraphicsLineItem>
#include <QGraphicsPathItem>
#include <QGraphicsRectItem>
#include <QHash>
#include <QPainterPath>
#include <QSet>
#include <QVector>

enum WysiwygToolType {
    TOOL_MOVE,
    TOOL_NODE,
    TOOL_EDGE,
    TOOL_PATH,
    TOOL_SMOOTH,
    TOOL_BEZIER,
    TOOL_RECTANGLE,
    TOOL_ELLIPSE,
    TOOL_GRID,
    TOOL_ARC,
    TOOL_ARC_EDIT
};

struct TikzCoordinateRef
{
    int start = 0;
    int length = 0;
    double x = 0;
    double y = 0;
    double localX = 0;
    double localY = 0;
    QPointF base;
    QPointF transformOffset;
    QString modifier;
    QString name;
    bool named = false;
    bool editable = true;
};

struct TikzArcRef
{
    int start = 0;
    int length = 0;
    QString options;
    QPointF center;
    QPointF startPoint;
    QPointF endPoint;
    bool pie = false;
};

class CoordinateHandle : public QGraphicsObject
{
    Q_OBJECT
public:
    CoordinateHandle(int index, QGraphicsItem *parent = 0);

    QRectF boundingRect() const;
    QPainterPath shape() const;
    void paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget);
    void setSelectedVisual(bool selected);
    int index() const;

signals:
    void moved(int index, QPointF scenePos);
    void dragFinished(int index, QPointF scenePos);
    void pressed(int index, Qt::KeyboardModifiers modifiers);

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *event);
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event);
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event);

private:
    int coordinateIndex;
    bool isSelected = false;
    bool dragMovedEnough = false;
    QPointF dragPressScenePos;
};

class PictureScene : public QGraphicsScene
{
    Q_OBJECT
public:
    explicit PictureScene(QObject *parent = 0);
    void setSourceCode(const QString &code);
    void setGridEnabled(bool enabled);
    void setGridStep(double step);
    void setArcPolarGridEnabled(bool enabled);
    void setArcPolarAngleStep(double angle);
    void setRenderResolution(double dpi);
    void setBeamerMode(bool enabled);
    void setBeamerPage(int page);
    void setShowAllBeamerNodes(bool enabled);
    void setActiveTool(WysiwygToolType tool);
    void setNodeStyle(const QString &style);
    void setEdgeStyle(const QString &style);
    void setCoordinateModifier(const QString &modifier);
    void setVerticesVisible(bool visible);
    bool completeActiveToolForExit();

signals:
    void sourceCoordinateChanged(int start, int length, const QString &replacement);
    void sourceCoordinatesChanged(const QVector<int> &starts,
                                  const QVector<int> &lengths,
                                  const QVector<QString> &replacements);
    void sourceCoordinateSelected(int start, int length);
    void tikzCommandRequested(const QString &command);
    void statusMessage(QString text, bool isError);
    void defaultToolRequested();

public slots:
    void onPdfImageReady(const QPixmap &pic);
    void rebuildOverlay();

protected:
    QGraphicsPixmapItem *pdfView;
    QVector<TikzCoordinateRef> coordinates;
    QVector<TikzArcRef> arcs;
    QVector<CoordinateHandle*> handles;
    QVector<CoordinateHandle*> arcHandles;
    QVector<QGraphicsLineItem*> gridLines;
    QVector<QGraphicsLineItem*> toolPreviewLines;
    QVector<QGraphicsLineItem*> shapePreviewLines;
    QVector<QGraphicsItem*> bezierOverlayItems;
    QVector<QGraphicsItem*> arcEditGuideItems;
    QGraphicsLineItem *pathRubberLine = 0;
    QGraphicsPathItem *arcPreview = 0;
    QVector<QGraphicsEllipseItem*> pathPreviewNodes;
    QVector<QGraphicsEllipseItem*> bezierControlPreviews;
    QSet<int> selectedHandles;
    QSet<int> selectedHandlesBak;
    QGraphicsRectItem *selectionRect = 0;
    QGraphicsRectItem *rectanglePreview = 0;
    QGraphicsEllipseItem *ellipsePreview = 0;
    QGraphicsRectItem *pageBorder = 0;
    QPointF selectionOrigin;
    QPointF toolPressOrigin;
    QPointF rectangleStartPoint;
    bool selectingByArea = false;
    bool drawingRectangle = false;
    bool drawingEllipse = false;
    int rectangleStartHandle = -1;
    QVector<QPointF> pathPoints;
    QVector<QString> pathPieces;
    QVector<int> pathAliasStarts;
    QVector<int> pathAliasLengths;
    QVector<QString> pathAliasReplacements;
    QHash<int, QString> pathPendingAliases;
    QSet<QString> pathUsedNames;
    QVector<QString> bezierPieces;
    QString bezierCurrentCommand;
    QPointF bezierControl1;
    QPointF bezierControl2;
    int bezierControlCount = 0;
    int pendingEdgeStart = -1;
    QString sourceCode;
    QString nodeStyle;
    QString edgeStyle;
    QString coordinateModifier;
    bool gridEnabled = true;
    bool verticesVisible = true;
    bool beamerMode = false;
    bool showAllBeamerNodes = false;
    int beamerPage = 1;
    int ignoredDragHandle = -1;
    bool arcEditHandlesVisible = false;
    bool arcPolarGridEnabled = false;
    double gridStep = 0.5;
    double arcPolarAngleStep = 15.0;
    double pixelsPerCentimeter = 240.0 / 2.54;
    double tikzPictureScale = 1.0;
    WysiwygToolType activeTool = TOOL_MOVE;

    QPointF beamerPreviewOffsetCm() const;
    QPointF scaledTikzPoint(const QPointF &point) const;
    QPointF unscaledTikzPoint(const QPointF &point) const;
    QPointF tikzToScene(double x, double y) const;
    QPointF sceneToTikz(const QPointF &scenePoint) const;
    QRectF tikzBounds() const;
    QRectF coordinateBounds() const;
    QString formatCoordinate(double x, double y) const;
    QString replacementForCoordinate(const TikzCoordinateRef &coordinate, const QPointF &absolutePoint) const;
    QPointF snappedTikzPoint(const QPointF &point) const;
    QPointF snappedArcPoint(const QPointF &point) const;
    void rebuildGrid();
    void clearGrid();
    void parseArcReferences();
    QString arcCommand(const TikzArcRef &arc) const;
    int arcHandleIndex(int arcIndex, int pointIndex) const;
    bool decodeArcHandleIndex(int index, int &arcIndex, int &pointIndex) const;
    int arcPointAt(const QPointF &scenePos) const;
    void rebuildArcHandles();
    void clearArcHandles();
    void rebuildArcEditGuides();
    void clearArcEditGuides();
    void finishArcHandleDrag(int index, const QPointF &scenePos);
    void updateRectanglePreview(const QPointF &scenePos, Qt::KeyboardModifiers modifiers);
    void finishRectangle(const QPointF &scenePos, Qt::KeyboardModifiers modifiers);
    void updateGridPreviewLines(const QRectF &previewRect);
    void clearShapePreviewLines();
    void updateArcPreview(const QPointF &scenePos);
    void addArcPoint(const QPointF &tikzPoint);
    void finishArc(const QPointF &endPoint, bool makePie);
    void clearArcState();
    void updateEllipsePreview(const QPointF &scenePos, Qt::KeyboardModifiers modifiers);
    void finishEllipse(const QPointF &scenePos, Qt::KeyboardModifiers modifiers);
    void selectHandle(int index, bool exclusive);
    void toggleHandle(int index);
    void syncHandleSelection();
    void selectHandlesInRect(const QRectF &rect, bool additive);
    void clearToolPreview();
    void addPathPreviewNode(const QPointF &tikzPoint);
    void updatePathRubberLine(const QPointF &scenePos);
    void updateToolCursor();
    void addPathPoint(const QPointF &tikzPoint);
    void addPathReferencePoint(int index);
    void finishPath(bool closeCycle = false);
    void clearPathState();
    void addBezierPoint(const QPointF &tikzPoint);
    void addBezierReferencePoint(int index);
    void addBezierControlPoint(const QPointF &tikzPoint);
    void finishBezierSegment(const QPointF &endPoint, const QString &endPiece);
    void finishBezierPath();
    void updateBezierCommandInSource();
    void clearBezierControlPreviews();
    void clearBezierOverlays();
    void rebuildBezierOverlays();
    QString commandOptions(const QString &style) const;
    QString modifiedCoordinate(const QPointF &point) const;
    QSet<QString> collectUsedNodeNames() const;
    QString nextUniqueNodeName(QSet<QString> &usedNames) const;
    QString existingAliasForCoordinate(int index) const;
    QString ensureCoordinateAlias(int index,
                                  QSet<QString> &usedNames,
                                  QVector<int> &starts,
                                  QVector<int> &lengths,
                                  QVector<QString> &replacements) const;
    int namingCommandInsertPosition(int index) const;
    CoordinateHandle *handleAt(const QPointF &scenePos) const;
    CoordinateHandle *arcHandleAt(const QPointF &scenePos) const;
    bool anyHandleAt(const QPointF &scenePos) const;

    void mousePressEvent(QGraphicsSceneMouseEvent *event);
    void mouseMoveEvent(QGraphicsSceneMouseEvent *event);
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event);
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event);
    void drawForeground(QPainter *painter, const QRectF &rect);

protected slots:
    void handleMoved(int index, QPointF scenePos);
    void handleDragFinished(int index, QPointF scenePos);
    void handlePressed(int index, Qt::KeyboardModifiers modifiers);
};

#endif // PICTURESCENE_H
