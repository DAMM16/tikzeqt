#include "picturescene.h"
#include <QBrush>
#include <QCursor>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QPainter>
#include <QPen>
#include <QRegularExpression>
#include <QTimer>
#include <QtMath>

CoordinateHandle::CoordinateHandle(int index, QGraphicsItem *parent) :
    QGraphicsObject(parent),
    coordinateIndex(index)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setCursor(QCursor(Qt::OpenHandCursor));
    setFlag(QGraphicsItem::ItemIgnoresTransformations);
}

QRectF CoordinateHandle::boundingRect() const
{
    return QRectF(-6, -6, 12, 12);
}

void CoordinateHandle::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(isSelected ? QColor(180, 70, 20) : QColor(20, 70, 160), 1.5));
    painter->setBrush(isSelected ? QColor(255, 150, 60, 225) : QColor(60, 140, 255, 210));
    painter->drawEllipse(boundingRect());
    painter->setPen(QPen(Qt::white, 1));
    painter->drawLine(QPointF(-3, 0), QPointF(3, 0));
    painter->drawLine(QPointF(0, -3), QPointF(0, 3));
}

void CoordinateHandle::setSelectedVisual(bool selected)
{
    if (isSelected == selected)
        return;

    isSelected = selected;
    update();
}

int CoordinateHandle::index() const
{
    return coordinateIndex;
}

void CoordinateHandle::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    emit pressed(coordinateIndex, event->modifiers());
    event->accept();
}

void CoordinateHandle::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    emit moved(coordinateIndex, event->scenePos());
    event->accept();
}

void CoordinateHandle::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    emit dragFinished(coordinateIndex, event->scenePos());
    event->accept();
}

PictureScene::PictureScene(QObject *parent) :
    QGraphicsScene(parent)
{
    setBackgroundBrush(Qt::white);
    pdfView = new QGraphicsPixmapItem();
    pdfView->setZValue(0);
    this->addItem(pdfView);
    pdfView->show();
    pdfView->setPos(0,0);

    selectionRect = new QGraphicsRectItem();
    QPen selectionPen(QColor(180, 70, 20), 1, Qt::DashLine);
    selectionPen.setCosmetic(true);
    selectionRect->setPen(selectionPen);
    selectionRect->setBrush(QColor(255, 150, 60, 45));
    selectionRect->setZValue(3);
    selectionRect->hide();
    addItem(selectionRect);

    rectanglePreview = new QGraphicsRectItem();
    QPen rectanglePen(QColor(180, 70, 20), 1.5, Qt::DashLine);
    rectanglePen.setCosmetic(true);
    rectanglePreview->setPen(rectanglePen);
    rectanglePreview->setBrush(QColor(255, 150, 60, 35));
    rectanglePreview->setZValue(4);
    rectanglePreview->hide();
    addItem(rectanglePreview);

    ellipsePreview = new QGraphicsEllipseItem();
    ellipsePreview->setPen(rectanglePen);
    ellipsePreview->setBrush(QColor(255, 150, 60, 25));
    ellipsePreview->setZValue(4);
    ellipsePreview->hide();
    addItem(ellipsePreview);
}


void PictureScene::onPdfImageReady(const QPixmap &pic)
{
    pdfView->setPixmap(pic);
    setSceneRect(pdfView->boundingRect());
    rebuildOverlay();
}

void PictureScene::setSourceCode(const QString &code)
{
    sourceCode = code;
    coordinates.clear();

    QRegularExpression coordinateExpression(
                "\\(([+-]?\\d+(?:\\.\\d+)?),\\s*([+-]?\\d+(?:\\.\\d+)?)\\)");
    QRegularExpressionMatchIterator it = coordinateExpression.globalMatch(sourceCode);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        TikzCoordinateRef coordinate;
        coordinate.start = match.capturedStart(0);
        coordinate.length = match.capturedLength(0);
        coordinate.x = match.captured(1).toDouble();
        coordinate.y = match.captured(2).toDouble();
        coordinates.append(coordinate);
    }

    rebuildOverlay();
}

void PictureScene::setGridEnabled(bool enabled)
{
    if (gridEnabled == enabled)
        return;

    gridEnabled = enabled;
    rebuildOverlay();
}

void PictureScene::setGridStep(double step)
{
    if (step <= 0)
        return;

    gridStep = step;
    rebuildOverlay();
}

void PictureScene::setRenderResolution(double dpi)
{
    if (dpi <= 0)
        return;

    pixelsPerCentimeter = dpi / 2.54;
    rebuildOverlay();
}

void PictureScene::setActiveTool(WysiwygToolType tool)
{
    activeTool = tool;
    pendingEdgeStart = -1;
    drawingRectangle = false;
    drawingEllipse = false;
    rectangleStartHandle = -1;
    if (rectanglePreview)
        rectanglePreview->hide();
    if (ellipsePreview)
        ellipsePreview->hide();
    clearPathState();
    clearToolPreview();
    clearBezierControlPreviews();
    clearShapePreviewLines();
    updateToolCursor();
}

void PictureScene::setNodeStyle(const QString &style)
{
    nodeStyle = style.trimmed();
}

void PictureScene::setEdgeStyle(const QString &style)
{
    edgeStyle = style.trimmed();
}

void PictureScene::setCoordinateModifier(const QString &modifier)
{
    coordinateModifier = modifier;
}

bool PictureScene::completeActiveToolForExit()
{
    if (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH) {
        finishPath(false);
        return true;
    }

    if (activeTool == TOOL_BEZIER) {
        finishBezierPath();
        return true;
    }

    if (activeTool == TOOL_EDGE) {
        pendingEdgeStart = -1;
        selectedHandles.clear();
        syncHandleSelection();
        return true;
    }

    if (activeTool == TOOL_RECTANGLE) {
        drawingRectangle = false;
        rectangleStartHandle = -1;
        if (rectanglePreview)
            rectanglePreview->hide();
        clearShapePreviewLines();
        return true;
    }

    if (activeTool == TOOL_ELLIPSE || activeTool == TOOL_GRID) {
        drawingRectangle = false;
        drawingEllipse = false;
        rectangleStartHandle = -1;
        if (rectanglePreview)
            rectanglePreview->hide();
        if (ellipsePreview)
            ellipsePreview->hide();
        clearShapePreviewLines();
        return true;
    }

    return activeTool != TOOL_MOVE;
}

void PictureScene::rebuildOverlay()
{
    for (CoordinateHandle *handle : handles) {
        removeItem(handle);
        handle->deleteLater();
    }
    handles.clear();
    clearGrid();
    if (activeTool != TOOL_BEZIER || pathPoints.isEmpty()) {
        clearToolPreview();
        clearBezierControlPreviews();
    }
    clearBezierOverlays();
    clearShapePreviewLines();

    if (pdfView->pixmap().isNull() || coordinates.isEmpty())
        return;

    rebuildGrid();

    for (int i = 0; i < coordinates.size(); ++i) {
        CoordinateHandle *handle = new CoordinateHandle(i);
        handle->setToolTip(QString("(%1,%2)").arg(coordinates[i].x).arg(coordinates[i].y));
        handle->setZValue(2);
        handle->setPos(tikzToScene(coordinates[i].x, coordinates[i].y));
        connect(handle, SIGNAL(moved(int,QPointF)), this, SLOT(handleMoved(int,QPointF)));
        connect(handle, SIGNAL(dragFinished(int,QPointF)), this, SLOT(handleDragFinished(int,QPointF)));
        connect(handle, SIGNAL(pressed(int,Qt::KeyboardModifiers)), this, SLOT(handlePressed(int,Qt::KeyboardModifiers)));
        addItem(handle);
        handles.append(handle);
    }
    syncHandleSelection();
    rebuildBezierOverlays();
    updateToolCursor();
}

QRectF PictureScene::tikzBounds() const
{
    QRectF coords = coordinateBounds();
    if (pdfView->pixmap().isNull() || pixelsPerCentimeter <= 0)
        return coords;

    double pdfWidthCm = pdfView->pixmap().width() / pixelsPerCentimeter;
    double pdfHeightCm = pdfView->pixmap().height() / pixelsPerCentimeter;
    QPointF center = coords.center();

    return QRectF(center.x() - pdfWidthCm / 2.0,
                  center.y() - pdfHeightCm / 2.0,
                  pdfWidthCm,
                  pdfHeightCm);
}

QRectF PictureScene::coordinateBounds() const
{
    if (coordinates.isEmpty())
        return QRectF(-1, -1, 2, 2);

    double minX = coordinates.first().x;
    double maxX = coordinates.first().x;
    double minY = coordinates.first().y;
    double maxY = coordinates.first().y;

    for (const TikzCoordinateRef &coordinate : coordinates) {
        minX = qMin(minX, coordinate.x);
        maxX = qMax(maxX, coordinate.x);
        minY = qMin(minY, coordinate.y);
        maxY = qMax(maxY, coordinate.y);
    }

    if (qFuzzyCompare(minX, maxX)) {
        minX -= 1;
        maxX += 1;
    }
    if (qFuzzyCompare(minY, maxY)) {
        minY -= 1;
        maxY += 1;
    }

    return QRectF(QPointF(minX, minY), QPointF(maxX, maxY)).normalized();
}

QPointF PictureScene::tikzToScene(double x, double y) const
{
    QRectF source = tikzBounds();

    double sceneX = (x - source.left()) * pixelsPerCentimeter;
    double sceneY = (source.bottom() - y) * pixelsPerCentimeter;
    return QPointF(sceneX, sceneY);
}

QPointF PictureScene::sceneToTikz(const QPointF &scenePoint) const
{
    QRectF source = tikzBounds();

    double x = scenePoint.x() / pixelsPerCentimeter + source.left();
    double y = source.bottom() - scenePoint.y() / pixelsPerCentimeter;
    return QPointF(x, y);
}

QString PictureScene::formatCoordinate(double x, double y) const
{
    return QString("(%1,%2)")
            .arg(QString::number(x, 'f', 2))
            .arg(QString::number(y, 'f', 2));
}

QPointF PictureScene::snappedTikzPoint(const QPointF &point) const
{
    if (!gridEnabled || gridStep <= 0)
        return point;

    return QPointF(qRound(point.x() / gridStep) * gridStep,
                   qRound(point.y() / gridStep) * gridStep);
}

void PictureScene::rebuildGrid()
{
    update();
}

void PictureScene::clearGrid()
{
    for (QGraphicsLineItem *line : gridLines) {
        removeItem(line);
        delete line;
    }
    gridLines.clear();
}

void PictureScene::drawForeground(QPainter *painter, const QRectF &rect)
{
    QGraphicsScene::drawForeground(painter, rect);
    if (!gridEnabled || gridStep <= 0 || pixelsPerCentimeter <= 0)
        return;

    QPointF tikzTopLeft = sceneToTikz(rect.topLeft());
    QPointF tikzBottomRight = sceneToTikz(rect.bottomRight());
    double minX = qFloor(qMin(tikzTopLeft.x(), tikzBottomRight.x()) / gridStep) * gridStep;
    double maxX = qCeil(qMax(tikzTopLeft.x(), tikzBottomRight.x()) / gridStep) * gridStep;
    double minY = qFloor(qMin(tikzTopLeft.y(), tikzBottomRight.y()) / gridStep) * gridStep;
    double maxY = qCeil(qMax(tikzTopLeft.y(), tikzBottomRight.y()) / gridStep) * gridStep;

    QPen gridPen(QColor(30, 90, 180, 70), 1);
    gridPen.setCosmetic(true);
    QPen axisPen(QColor(30, 90, 180, 130), 1.5);
    axisPen.setCosmetic(true);

    for (double x = minX; x <= maxX + gridStep / 2; x += gridStep) {
        painter->setPen(qFuzzyIsNull(x) ? axisPen : gridPen);
        painter->drawLine(QLineF(tikzToScene(x, minY), tikzToScene(x, maxY)));
    }

    for (double y = minY; y <= maxY + gridStep / 2; y += gridStep) {
        painter->setPen(qFuzzyIsNull(y) ? axisPen : gridPen);
        painter->drawLine(QLineF(tikzToScene(minX, y), tikzToScene(maxX, y)));
    }
}

void PictureScene::updateRectanglePreview(const QPointF &scenePos, Qt::KeyboardModifiers modifiers)
{
    QPointF endPoint = scenePos;
    if (gridEnabled) {
        QPointF snapped = snappedTikzPoint(sceneToTikz(scenePos));
        endPoint = tikzToScene(snapped.x(), snapped.y());
    }
    if (modifiers & Qt::ControlModifier) {
        QPointF delta = endPoint - toolPressOrigin;
        double side = qMax(qAbs(delta.x()), qAbs(delta.y()));
        endPoint = QPointF(toolPressOrigin.x() + (delta.x() < 0 ? -side : side),
                           toolPressOrigin.y() + (delta.y() < 0 ? -side : side));
    }

    rectanglePreview->setRect(QRectF(toolPressOrigin, endPoint).normalized());
    if (activeTool == TOOL_GRID)
        updateGridPreviewLines(rectanglePreview->rect());
    else
        clearShapePreviewLines();
}

void PictureScene::finishRectangle(const QPointF &scenePos, Qt::KeyboardModifiers modifiers)
{
    QPointF endScene = scenePos;
    if (gridEnabled) {
        QPointF snapped = snappedTikzPoint(sceneToTikz(scenePos));
        endScene = tikzToScene(snapped.x(), snapped.y());
    }
    if (modifiers & Qt::ControlModifier) {
        QPointF delta = endScene - toolPressOrigin;
        double side = qMax(qAbs(delta.x()), qAbs(delta.y()));
        endScene = QPointF(toolPressOrigin.x() + (delta.x() < 0 ? -side : side),
                           toolPressOrigin.y() + (delta.y() < 0 ? -side : side));
    }

    QSet<QString> usedNames = collectUsedNodeNames();
    QVector<int> starts;
    QVector<int> lengths;
    QVector<QString> replacements;

    CoordinateHandle *endHandle = handleAt(scenePos);
    QPointF endTikz = snappedTikzPoint(sceneToTikz(endScene));
    QPointF startTikz = rectangleStartPoint;
    bool normalizeGridCoordinates = activeTool == TOOL_GRID
            && rectangleStartHandle < 0
            && !endHandle;
    if (normalizeGridCoordinates) {
        double minX = qMin(startTikz.x(), endTikz.x());
        double maxX = qMax(startTikz.x(), endTikz.x());
        double minY = qMin(startTikz.y(), endTikz.y());
        double maxY = qMax(startTikz.y(), endTikz.y());
        startTikz = QPointF(minX, minY);
        endTikz = QPointF(maxX, maxY);
    }

    QString startPiece;
    if (rectangleStartHandle >= 0)
        startPiece = "(" + ensureCoordinateAlias(rectangleStartHandle, usedNames, starts, lengths, replacements) + ")";
    else
        startPiece = formatCoordinate(startTikz.x(), startTikz.y());

    QString endPiece;
    if (endHandle)
        endPiece = "(" + ensureCoordinateAlias(endHandle->index(), usedNames, starts, lengths, replacements) + ")";
    else
        endPiece = formatCoordinate(endTikz.x(), endTikz.y());

    if (!starts.isEmpty())
        emit sourceCoordinatesChanged(starts, lengths, replacements);
    QString op = activeTool == TOOL_GRID ? " grid " : " rectangle ";
    QString options = activeTool == TOOL_GRID ? "[help lines,step=1cm]" : commandOptions(edgeStyle);
    emit tikzCommandRequested("\\draw" + options + " " + startPiece + op + endPiece + ";");
}

void PictureScene::updateGridPreviewLines(const QRectF &previewRect)
{
    clearShapePreviewLines();

    QRectF rect = previewRect.normalized();
    if (rect.width() < 1 || rect.height() < 1 || pixelsPerCentimeter <= 0)
        return;

    QPointF tikzTopLeft = sceneToTikz(rect.topLeft());
    QPointF tikzBottomRight = sceneToTikz(rect.bottomRight());
    double minX = qMin(tikzTopLeft.x(), tikzBottomRight.x());
    double maxX = qMax(tikzTopLeft.x(), tikzBottomRight.x());
    double minY = qMin(tikzTopLeft.y(), tikzBottomRight.y());
    double maxY = qMax(tikzTopLeft.y(), tikzBottomRight.y());
    const double step = 1.0;

    QPen pen(QColor(120, 120, 120, 150), 1, Qt::DashLine);
    pen.setCosmetic(true);

    double firstX = qCeil(minX / step) * step;
    for (double x = firstX; x <= maxX + step / 2; x += step) {
        QGraphicsLineItem *line = addLine(QLineF(tikzToScene(x, minY), tikzToScene(x, maxY)), pen);
        line->setZValue(4.5);
        shapePreviewLines.append(line);
    }

    double firstY = qCeil(minY / step) * step;
    for (double y = firstY; y <= maxY + step / 2; y += step) {
        QGraphicsLineItem *line = addLine(QLineF(tikzToScene(minX, y), tikzToScene(maxX, y)), pen);
        line->setZValue(4.5);
        shapePreviewLines.append(line);
    }
}

void PictureScene::clearShapePreviewLines()
{
    for (QGraphicsLineItem *line : shapePreviewLines) {
        removeItem(line);
        delete line;
    }
    shapePreviewLines.clear();
}

void PictureScene::updateEllipsePreview(const QPointF &scenePos, Qt::KeyboardModifiers modifiers)
{
    QPointF endPoint = scenePos;
    if (gridEnabled) {
        QPointF snapped = snappedTikzPoint(sceneToTikz(scenePos));
        endPoint = tikzToScene(snapped.x(), snapped.y());
    }
    QPointF delta = endPoint - toolPressOrigin;
    double radiusX = qAbs(delta.x());
    double radiusY = qAbs(delta.y());
    if (modifiers & Qt::ControlModifier)
        radiusX = radiusY = qMax(radiusX, radiusY);

    ellipsePreview->setRect(QRectF(toolPressOrigin.x() - radiusX,
                                   toolPressOrigin.y() - radiusY,
                                   2 * radiusX,
                                   2 * radiusY));
}

void PictureScene::finishEllipse(const QPointF &scenePos, Qt::KeyboardModifiers modifiers)
{
    QPointF center = rectangleStartHandle >= 0
            ? QPointF(coordinates[rectangleStartHandle].x, coordinates[rectangleStartHandle].y)
            : rectangleStartPoint;
    QPointF edge = snappedTikzPoint(sceneToTikz(scenePos));
    double radiusX = qAbs(edge.x() - center.x());
    double radiusY = qAbs(edge.y() - center.y());
    if (modifiers & Qt::ControlModifier)
        radiusX = radiusY = qMax(radiusX, radiusY);

    QSet<QString> usedNames = collectUsedNodeNames();
    QVector<int> starts;
    QVector<int> lengths;
    QVector<QString> replacements;
    QString centerPiece = rectangleStartHandle >= 0
            ? "(" + ensureCoordinateAlias(rectangleStartHandle, usedNames, starts, lengths, replacements) + ")"
            : formatCoordinate(center.x(), center.y());

    if (!starts.isEmpty())
        emit sourceCoordinatesChanged(starts, lengths, replacements);

    QString shape = (modifiers & Qt::ControlModifier)
            ? " circle (" + QString::number(radiusX, 'f', 2) + ")"
            : " ellipse (" + QString::number(radiusX, 'f', 2) + " and " + QString::number(radiusY, 'f', 2) + ")";
    emit tikzCommandRequested("\\draw" + commandOptions(edgeStyle) + " " + centerPiece + shape + ";");
}

void PictureScene::selectHandle(int index, bool exclusive)
{
    if (index < 0 || index >= handles.size())
        return;

    if (exclusive)
        selectedHandles.clear();

    selectedHandles.insert(index);
    syncHandleSelection();
}

void PictureScene::toggleHandle(int index)
{
    if (index < 0 || index >= handles.size())
        return;

    if (selectedHandles.contains(index))
        selectedHandles.remove(index);
    else
        selectedHandles.insert(index);

    syncHandleSelection();
}

void PictureScene::syncHandleSelection()
{
    for (int i = 0; i < handles.size(); ++i)
        handles[i]->setSelectedVisual(selectedHandles.contains(i));
}

void PictureScene::selectHandlesInRect(const QRectF &rect, bool additive)
{
    if (!additive)
        selectedHandles.clear();

    QRectF normalized = rect.normalized();
    for (int i = 0; i < handles.size(); ++i) {
        if (normalized.contains(handles[i]->pos()))
            selectedHandles.insert(i);
    }

    syncHandleSelection();
}

void PictureScene::clearToolPreview()
{
    if (pathRubberLine) {
        removeItem(pathRubberLine);
        delete pathRubberLine;
        pathRubberLine = 0;
    }

    for (QGraphicsLineItem *line : toolPreviewLines) {
        removeItem(line);
        delete line;
    }
    toolPreviewLines.clear();

    for (QGraphicsEllipseItem *node : pathPreviewNodes) {
        removeItem(node);
        delete node;
    }
    pathPreviewNodes.clear();
}

void PictureScene::addPathPreviewNode(const QPointF &tikzPoint)
{
    QPointF scenePoint = tikzToScene(tikzPoint.x(), tikzPoint.y());
    QGraphicsEllipseItem *node = addEllipse(QRectF(-5, -5, 10, 10),
                                            QPen(QColor(95, 95, 95), 1.4),
                                            QBrush(QColor(165, 165, 165, 210)));
    node->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    node->setZValue(5);
    node->setPos(scenePoint);
    pathPreviewNodes.append(node);
}

void PictureScene::updatePathRubberLine(const QPointF &scenePos)
{
    if ((activeTool != TOOL_PATH && activeTool != TOOL_SMOOTH && activeTool != TOOL_BEZIER) || pathPoints.isEmpty()) {
        if (pathRubberLine)
            pathRubberLine->hide();
        return;
    }

    QPointF endTikz = snappedTikzPoint(sceneToTikz(scenePos));
    CoordinateHandle *handle = handleAt(scenePos);
    if (handle)
        endTikz = QPointF(coordinates[handle->index()].x, coordinates[handle->index()].y);

    QPointF start = activeTool == TOOL_BEZIER && bezierControlCount == 1
            ? tikzToScene(bezierControl1.x(), bezierControl1.y())
            : activeTool == TOOL_BEZIER && bezierControlCount == 2
              ? tikzToScene(bezierControl2.x(), bezierControl2.y())
              : tikzToScene(pathPoints.last().x(), pathPoints.last().y());

    QLineF line(start, tikzToScene(endTikz.x(), endTikz.y()));
    if (!pathRubberLine) {
        QPen pen(QColor(120, 120, 120), 1.4, Qt::DashLine);
        pen.setCosmetic(true);
        pathRubberLine = addLine(line, pen);
        pathRubberLine->setZValue(4);
    } else {
        pathRubberLine->setLine(line);
        pathRubberLine->show();
    }
}

void PictureScene::updateToolCursor()
{
    Qt::CursorShape cursor = Qt::ArrowCursor;
    Qt::CursorShape handleCursor = Qt::OpenHandCursor;
    if (activeTool == TOOL_NODE
            || activeTool == TOOL_PATH
            || activeTool == TOOL_SMOOTH
            || activeTool == TOOL_BEZIER
            || activeTool == TOOL_RECTANGLE
            || activeTool == TOOL_ELLIPSE
            || activeTool == TOOL_GRID) {
        cursor = Qt::CrossCursor;
        handleCursor = cursor;
    } else if (activeTool == TOOL_EDGE) {
        cursor = Qt::UpArrowCursor;
        handleCursor = cursor;
    }

    for (QGraphicsView *view : views())
        view->viewport()->setCursor(cursor);
    for (CoordinateHandle *handle : handles)
        handle->setCursor(QCursor(handleCursor));
}

void PictureScene::addPathPoint(const QPointF &tikzPoint)
{
    QPointF snapped = snappedTikzPoint(tikzPoint);
    if (!pathPoints.isEmpty()) {
        QPen previewPen(QColor(180, 70, 20), 1.5, Qt::DashLine);
        previewPen.setCosmetic(true);
        QGraphicsLineItem *line = addLine(QLineF(tikzToScene(pathPoints.last().x(), pathPoints.last().y()),
                                                tikzToScene(snapped.x(), snapped.y())),
                                          previewPen);
        line->setZValue(4);
        toolPreviewLines.append(line);
    }

    pathPoints.append(snapped);
    pathPieces.append(modifiedCoordinate(snapped));
    addPathPreviewNode(snapped);
    QString toolName = activeTool == TOOL_SMOOTH ? "Smooth curve" : "Path";
    emit statusMessage(toolName + " point added " + modifiedCoordinate(snapped) + ". Right click or double click to finish.", false);
}

void PictureScene::addPathReferencePoint(int index)
{
    if (index < 0 || index >= coordinates.size())
        return;

    if (pathUsedNames.isEmpty())
        pathUsedNames = collectUsedNodeNames();

    QString alias;
    if (pathPendingAliases.contains(index)) {
        alias = pathPendingAliases.value(index);
    } else {
        alias = ensureCoordinateAlias(index,
                                      pathUsedNames,
                                      pathAliasStarts,
                                      pathAliasLengths,
                                      pathAliasReplacements);
        pathPendingAliases.insert(index, alias);
    }

    QPointF point(coordinates[index].x, coordinates[index].y);
    if (!pathPoints.isEmpty()) {
        QPen previewPen(QColor(180, 70, 20), 1.5, Qt::DashLine);
        previewPen.setCosmetic(true);
        QGraphicsLineItem *line = addLine(QLineF(tikzToScene(pathPoints.last().x(), pathPoints.last().y()),
                                                tikzToScene(point.x(), point.y())),
                                          previewPen);
        line->setZValue(4);
        toolPreviewLines.append(line);
    }

    pathPoints.append(point);
    pathPieces.append("(" + alias + ")");
    addPathPreviewNode(point);
    QString toolName = activeTool == TOOL_SMOOTH ? "Smooth curve" : "Path";
    emit statusMessage(toolName + " point added (" + alias + "). Right click or double click to finish.", false);
}

void PictureScene::finishPath(bool closeCycle)
{
    if (pathPieces.size() < 2) {
        clearPathState();
        clearToolPreview();
        return;
    }

    if (!pathAliasStarts.isEmpty())
        emit sourceCoordinatesChanged(pathAliasStarts, pathAliasLengths, pathAliasReplacements);

    QStringList pieces;
    for (const QString &piece : pathPieces)
        pieces << piece;

    QString command;
    if (activeTool == TOOL_SMOOTH) {
        QStringList plotOptions;
        plotOptions << (closeCycle ? "smooth cycle" : "smooth") << "tension=.7";
        command = "\\draw" + commandOptions(edgeStyle)
                + " plot[" + plotOptions.join(",") + "] coordinates { "
                + pieces.join(" ") + " };";
    } else {
        command = "\\draw" + commandOptions(edgeStyle) + " " + pieces.join(" -- ");
        if (closeCycle)
            command += " -- cycle";
        command += ";";
    }

    emit tikzCommandRequested(command);
    clearPathState();
    clearToolPreview();
}

void PictureScene::clearPathState()
{
    pathPoints.clear();
    pathPieces.clear();
    pathAliasStarts.clear();
    pathAliasLengths.clear();
    pathAliasReplacements.clear();
    pathPendingAliases.clear();
    pathUsedNames.clear();
    bezierPieces.clear();
    bezierCurrentCommand.clear();
    bezierControlCount = 0;
}

void PictureScene::addBezierPoint(const QPointF &tikzPoint)
{
    QPointF snapped = snappedTikzPoint(tikzPoint);

    if (pathPoints.isEmpty()) {
        pathPoints.append(snapped);
        pathPieces.append(modifiedCoordinate(snapped));
        bezierPieces.append(modifiedCoordinate(snapped));
        addPathPreviewNode(snapped);
        emit statusMessage("Bezier start point added " + modifiedCoordinate(snapped) + ". Add two control points, then an endpoint.", false);
        return;
    }

    if (bezierControlCount < 2) {
        addBezierControlPoint(snapped);
        return;
    }

    finishBezierSegment(snapped, modifiedCoordinate(snapped));
}

void PictureScene::addBezierReferencePoint(int index)
{
    if (index < 0 || index >= coordinates.size())
        return;

    if (pathPoints.isEmpty()) {
        if (pathUsedNames.isEmpty())
            pathUsedNames = collectUsedNodeNames();
        QString alias = ensureCoordinateAlias(index,
                                              pathUsedNames,
                                              pathAliasStarts,
                                              pathAliasLengths,
                                              pathAliasReplacements);
        QPointF point(coordinates[index].x, coordinates[index].y);
        pathPoints.append(point);
        pathPieces.append("(" + alias + ")");
        bezierPieces.append("(" + alias + ")");
        addPathPreviewNode(point);
        emit statusMessage("Bezier start point added (" + alias + "). Add two control points, then an endpoint.", false);
        return;
    }

    if (bezierControlCount < 2) {
        addBezierControlPoint(QPointF(coordinates[index].x, coordinates[index].y));
        return;
    }

    if (pathUsedNames.isEmpty())
        pathUsedNames = collectUsedNodeNames();
    QString alias = ensureCoordinateAlias(index,
                                          pathUsedNames,
                                          pathAliasStarts,
                                          pathAliasLengths,
                                          pathAliasReplacements);
    finishBezierSegment(QPointF(coordinates[index].x, coordinates[index].y), "(" + alias + ")");
}

void PictureScene::addBezierControlPoint(const QPointF &tikzPoint)
{
    if (bezierControlCount == 0)
        bezierControl1 = tikzPoint;
    else
        bezierControl2 = tikzPoint;

    QPointF scenePoint = tikzToScene(tikzPoint.x(), tikzPoint.y());
    QGraphicsEllipseItem *preview = addEllipse(QRectF(-4, -4, 8, 8),
                                               QPen(QColor(65, 110, 180), 1.4),
                                               QBrush(QColor(90, 150, 240, 210)));
    preview->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    preview->setZValue(5);
    preview->setPos(scenePoint);
    bezierControlPreviews.append(preview);

    QPen previewPen(QColor(65, 110, 180), 1.2, Qt::DashLine);
    previewPen.setCosmetic(true);
    if (bezierControlCount == 0) {
        QPointF start = tikzToScene(pathPoints.last().x(), pathPoints.last().y());
        QGraphicsLineItem *line = addLine(QLineF(start, scenePoint), previewPen);
        line->setZValue(4);
        toolPreviewLines.append(line);
    }

    ++bezierControlCount;
    emit statusMessage(QString("Bezier control point %1 added.").arg(bezierControlCount), false);
}

void PictureScene::finishBezierSegment(const QPointF &endPoint, const QString &endPiece)
{
    if (pathPoints.isEmpty() || bezierControlCount < 2)
        return;

    bezierPieces.append(" .. controls " + modifiedCoordinate(bezierControl1)
                        + " and " + modifiedCoordinate(bezierControl2)
                        + " .. " + endPiece);

    QPen controlPen(QColor(65, 110, 180), 1.2, Qt::DashLine);
    controlPen.setCosmetic(true);
    QGraphicsLineItem *controlLine = addLine(QLineF(tikzToScene(bezierControl2.x(), bezierControl2.y()),
                                                   tikzToScene(endPoint.x(), endPoint.y())),
                                             controlPen);
    controlLine->setZValue(4);
    toolPreviewLines.append(controlLine);

    pathPoints.clear();
    pathPieces.clear();
    pathPoints.append(endPoint);
    pathPieces.append(endPiece);
    addPathPreviewNode(endPoint);
    clearBezierControlPreviews();
    emit statusMessage("Bezier segment inserted. Add two control points for the next segment, or right click to finish.", false);
    updateBezierCommandInSource();
}

void PictureScene::finishBezierPath()
{
    clearPathState();
    clearToolPreview();
    clearBezierControlPreviews();
}

void PictureScene::updateBezierCommandInSource()
{
    if (bezierPieces.size() < 2)
        return;

    QVector<int> aliasStarts = pathAliasStarts;
    QVector<int> aliasLengths = pathAliasLengths;
    QVector<QString> aliasReplacements = pathAliasReplacements;
    pathAliasStarts.clear();
    pathAliasLengths.clear();
    pathAliasReplacements.clear();

    QStringList pieces;
    for (const QString &piece : bezierPieces)
        pieces << piece;
    QString command = "\\draw" + commandOptions(edgeStyle) + " " + pieces.join("") + ";";

    QString previousCommand = bezierCurrentCommand;
    bezierCurrentCommand = command;
    QTimer::singleShot(0, this, [this, aliasStarts, aliasLengths, aliasReplacements, previousCommand, command]() {
        if (!aliasStarts.isEmpty())
            emit sourceCoordinatesChanged(aliasStarts, aliasLengths, aliasReplacements);

        if (previousCommand.isEmpty()) {
            emit tikzCommandRequested(command);
            return;
        }

        int start = sourceCode.lastIndexOf(previousCommand);
        if (start >= 0)
            emit sourceCoordinateChanged(start, previousCommand.length(), command);
        else
            emit tikzCommandRequested(command);
    });
}

void PictureScene::clearBezierControlPreviews()
{
    for (QGraphicsEllipseItem *preview : bezierControlPreviews) {
        removeItem(preview);
        delete preview;
    }
    bezierControlPreviews.clear();
    bezierControlCount = 0;
}

void PictureScene::clearBezierOverlays()
{
    for (QGraphicsItem *item : bezierOverlayItems) {
        removeItem(item);
        delete item;
    }
    bezierOverlayItems.clear();
}

void PictureScene::rebuildBezierOverlays()
{
    clearBezierOverlays();
    if (sourceCode.isEmpty())
        return;

    QString number = "[+-]?\\d+(?:\\.\\d+)?";
    QString coordinatePattern = "\\((" + number + "),\\s*(" + number + ")\\)";
    QRegularExpression controlExpression(
                "\\.\\.\\s*controls\\s*" + coordinatePattern
                + "\\s*and\\s*" + coordinatePattern
                + "\\s*\\.\\.\\s*" + coordinatePattern);
    QRegularExpression coordinateExpression(coordinatePattern);

    QPen controlPen(QColor(65, 110, 180), 1.2, Qt::DashLine);
    controlPen.setCosmetic(true);
    QPen pointPen(QColor(65, 110, 180), 1.4);
    pointPen.setCosmetic(true);
    QBrush pointBrush(QColor(90, 150, 240, 210));

    QRegularExpressionMatchIterator it = controlExpression.globalMatch(sourceCode);
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();

        QString previousText = sourceCode.left(match.capturedStart(0));
        QRegularExpressionMatchIterator before = coordinateExpression.globalMatch(previousText);
        QRegularExpressionMatch startMatch;
        while (before.hasNext())
            startMatch = before.next();
        if (!startMatch.hasMatch())
            continue;

        QPointF start(startMatch.captured(1).toDouble(), startMatch.captured(2).toDouble());
        QPointF cp1(match.captured(1).toDouble(), match.captured(2).toDouble());
        QPointF cp2(match.captured(3).toDouble(), match.captured(4).toDouble());
        QPointF end(match.captured(5).toDouble(), match.captured(6).toDouble());

        QGraphicsLineItem *line1 = addLine(QLineF(tikzToScene(start.x(), start.y()),
                                                 tikzToScene(cp1.x(), cp1.y())),
                                           controlPen);
        QGraphicsLineItem *line2 = addLine(QLineF(tikzToScene(cp2.x(), cp2.y()),
                                                 tikzToScene(end.x(), end.y())),
                                           controlPen);
        line1->setZValue(3.5);
        line2->setZValue(3.5);
        bezierOverlayItems.append(line1);
        bezierOverlayItems.append(line2);

        QVector<QPointF> controlPoints;
        controlPoints << cp1 << cp2;
        for (const QPointF &point : controlPoints) {
            QGraphicsEllipseItem *preview = addEllipse(QRectF(-4, -4, 8, 8), pointPen, pointBrush);
            preview->setFlag(QGraphicsItem::ItemIgnoresTransformations);
            preview->setZValue(5);
            preview->setPos(tikzToScene(point.x(), point.y()));
            bezierOverlayItems.append(preview);
        }
    }
}

QString PictureScene::commandOptions(const QString &style) const
{
    QString trimmed = style.trimmed();
    return trimmed.isEmpty() ? QString() : "[" + trimmed + "]";
}

QString PictureScene::modifiedCoordinate(const QPointF &point) const
{
    QString coordinate = formatCoordinate(point.x(), point.y());
    if (coordinateModifier == "+" || coordinateModifier == "++")
        return coordinateModifier + coordinate;
    return coordinate;
}

QSet<QString> PictureScene::collectUsedNodeNames() const
{
    QSet<QString> names;
    QRegularExpression nameExpression("\\(([A-Za-z_][A-Za-z0-9_:.\\-]*)\\)");
    QRegularExpressionMatchIterator it = nameExpression.globalMatch(sourceCode);
    while (it.hasNext())
        names.insert(it.next().captured(1));
    return names;
}

QString PictureScene::nextUniqueNodeName(QSet<QString> &usedNames) const
{
    for (int i = 1; i < 1000; ++i) {
        QString candidate = "v" + QString::number(i);
        if (!usedNames.contains(candidate)) {
            usedNames.insert(candidate);
            return candidate;
        }
    }

    QString fallback = "v1000";
    int suffix = 1000;
    while (usedNames.contains(fallback))
        fallback = "v" + QString::number(++suffix);
    usedNames.insert(fallback);
    return fallback;
}

QString PictureScene::existingAliasForCoordinate(int index) const
{
    if (index < 0 || index >= coordinates.size())
        return QString();

    const TikzCoordinateRef &coordinate = coordinates[index];
    int statementStart = sourceCode.lastIndexOf(';', coordinate.start);
    statementStart = statementStart < 0 ? 0 : statementStart + 1;
    int statementEnd = sourceCode.indexOf(';', coordinate.start + coordinate.length);
    statementEnd = statementEnd < 0 ? sourceCode.length() : statementEnd;

    QString before = sourceCode.mid(statementStart, coordinate.start - statementStart);
    QRegularExpression commandExpression("\\\\(node|coordinate)\\b");
    QRegularExpressionMatchIterator commands = commandExpression.globalMatch(before);
    QRegularExpressionMatch lastCommand;
    while (commands.hasNext())
        lastCommand = commands.next();

    if (lastCommand.hasMatch()) {
        QString commandTail = before.mid(lastCommand.capturedEnd(0));
        if (commandTail.contains(QRegularExpression("\\bat\\s*$"))) {
            QRegularExpression nameExpression("\\(([A-Za-z_][A-Za-z0-9_:.\\-]*)\\)");
            QRegularExpressionMatchIterator names = nameExpression.globalMatch(commandTail);
            QRegularExpressionMatch lastName;
            while (names.hasNext())
                lastName = names.next();
            if (lastName.hasMatch())
                return lastName.captured(1);
        }
    }

    QString after = sourceCode.mid(coordinate.start + coordinate.length,
                                   statementEnd - coordinate.start - coordinate.length);
    QRegularExpression trailingNodeExpression(
                "^\\s*node\\b(?:\\s*\\[[^\\]]*\\])?\\s*\\(([A-Za-z_][A-Za-z0-9_:.\\-]*)\\)");
    QRegularExpressionMatch trailingNode = trailingNodeExpression.match(after);
    if (trailingNode.hasMatch())
        return trailingNode.captured(1);

    return QString();
}

int PictureScene::namingCommandInsertPosition(int index) const
{
    if (index < 0 || index >= coordinates.size())
        return -1;

    const TikzCoordinateRef &coordinate = coordinates[index];
    int statementStart = sourceCode.lastIndexOf(';', coordinate.start);
    statementStart = statementStart < 0 ? 0 : statementStart + 1;
    QString before = sourceCode.mid(statementStart, coordinate.start - statementStart);

    QRegularExpression commandExpression("\\\\(node|coordinate)\\b");
    QRegularExpressionMatchIterator commands = commandExpression.globalMatch(before);
    QRegularExpressionMatch lastCommand;
    while (commands.hasNext())
        lastCommand = commands.next();

    if (!lastCommand.hasMatch())
        return -1;

    QString commandTail = before.mid(lastCommand.capturedEnd(0));
    QRegularExpression atEndExpression("\\bat\\s*$");
    QRegularExpressionMatch atEnd = atEndExpression.match(commandTail);
    if (!atEnd.hasMatch())
        return -1;

    QRegularExpression nameExpression("\\(([A-Za-z_][A-Za-z0-9_:.\\-]*)\\)");
    if (nameExpression.match(commandTail).hasMatch())
        return -1;

    return statementStart + lastCommand.capturedEnd(0) + atEnd.capturedStart(0);
}

QString PictureScene::ensureCoordinateAlias(int index,
                                            QSet<QString> &usedNames,
                                            QVector<int> &starts,
                                            QVector<int> &lengths,
                                            QVector<QString> &replacements) const
{
    QString alias = existingAliasForCoordinate(index);
    if (!alias.isEmpty())
        return alias;

    alias = nextUniqueNodeName(usedNames);
    int insertPosition = namingCommandInsertPosition(index);
    if (insertPosition >= 0) {
        starts.append(insertPosition);
        lengths.append(0);
        replacements.append("(" + alias + ") ");
    } else {
        const TikzCoordinateRef &coordinate = coordinates[index];
        starts.append(coordinate.start + coordinate.length);
        lengths.append(0);
        replacements.append(" node (" + alias + ") {}");
    }

    return alias;
}

CoordinateHandle *PictureScene::handleAt(const QPointF &scenePos) const
{
    for (QGraphicsItem *item : items(scenePos)) {
        CoordinateHandle *handle = dynamic_cast<CoordinateHandle*>(item);
        if (handle)
            return handle;
    }

    return 0;
}

void PictureScene::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    toolPressOrigin = event->scenePos();

    if ((activeTool == TOOL_RECTANGLE || activeTool == TOOL_GRID || activeTool == TOOL_ELLIPSE)
            && event->button() == Qt::LeftButton) {
        CoordinateHandle *handle = handleAt(event->scenePos());
        rectangleStartHandle = handle ? handle->index() : -1;
        rectangleStartPoint = rectangleStartHandle >= 0
                ? QPointF(coordinates[rectangleStartHandle].x, coordinates[rectangleStartHandle].y)
                : snappedTikzPoint(sceneToTikz(event->scenePos()));
        toolPressOrigin = rectangleStartHandle >= 0
                ? handles[rectangleStartHandle]->pos()
                : tikzToScene(rectangleStartPoint.x(), rectangleStartPoint.y());
        clearShapePreviewLines();
        if (activeTool == TOOL_ELLIPSE) {
            drawingEllipse = true;
            ellipsePreview->setRect(QRectF(toolPressOrigin, toolPressOrigin));
            ellipsePreview->show();
        } else {
            drawingRectangle = true;
            rectanglePreview->setRect(QRectF(toolPressOrigin, toolPressOrigin));
            rectanglePreview->show();
        }
        event->accept();
        return;
    }

    if (activeTool != TOOL_MOVE) {
        event->accept();
        return;
    }

    bool handleUnderCursor = handleAt(event->scenePos()) != 0;

    if (event->button() == Qt::LeftButton && !handleUnderCursor) {
        selectionOrigin = event->scenePos();
        selectingByArea = true;
        selectionRect->setRect(QRectF(selectionOrigin, selectionOrigin));
        selectionRect->show();
        event->accept();
        return;
    }

    QGraphicsScene::mousePressEvent(event);
}

void PictureScene::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH || activeTool == TOOL_BEZIER) {
        updatePathRubberLine(event->scenePos());
        event->accept();
        return;
    }

    if (drawingRectangle) {
        updateRectanglePreview(event->scenePos(), event->modifiers());
        event->accept();
        return;
    }

    if (drawingEllipse) {
        updateEllipsePreview(event->scenePos(), event->modifiers());
        event->accept();
        return;
    }

    if (selectingByArea) {
        selectionRect->setRect(QRectF(selectionOrigin, event->scenePos()).normalized());
        event->accept();
        return;
    }

    QGraphicsScene::mouseMoveEvent(event);
}

void PictureScene::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (activeTool != TOOL_MOVE) {
        if (activeTool == TOOL_RECTANGLE || activeTool == TOOL_GRID) {
            if (event->button() == Qt::RightButton) {
                drawingRectangle = false;
                rectangleStartHandle = -1;
                rectanglePreview->hide();
                clearShapePreviewLines();
                event->accept();
                return;
            }

            if (event->button() == Qt::LeftButton && drawingRectangle) {
                finishRectangle(event->scenePos(), event->modifiers());
                drawingRectangle = false;
                rectangleStartHandle = -1;
                rectanglePreview->hide();
                clearShapePreviewLines();
                event->accept();
                return;
            }
        }

        if (activeTool == TOOL_ELLIPSE) {
            if (event->button() == Qt::RightButton) {
                drawingEllipse = false;
                rectangleStartHandle = -1;
                ellipsePreview->hide();
                clearShapePreviewLines();
                event->accept();
                return;
            }

            if (event->button() == Qt::LeftButton && drawingEllipse) {
                finishEllipse(event->scenePos(), event->modifiers());
                drawingEllipse = false;
                rectangleStartHandle = -1;
                ellipsePreview->hide();
                clearShapePreviewLines();
                event->accept();
                return;
            }
        }

        if (event->button() == Qt::RightButton
                && (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH)) {
            finishPath(false);
            event->accept();
            return;
        }

        if (event->button() == Qt::RightButton && activeTool == TOOL_BEZIER) {
            finishBezierPath();
            emit defaultToolRequested();
            event->accept();
            return;
        }

        if (event->button() == Qt::RightButton && activeTool == TOOL_EDGE) {
            if (pendingEdgeStart >= 0) {
                pendingEdgeStart = -1;
                selectedHandles.clear();
                syncHandleSelection();
                emit statusMessage("Edge start cancelled.", false);
            }
            event->accept();
            return;
        }

        if (event->button() == Qt::LeftButton
                && QLineF(toolPressOrigin, event->scenePos()).length() < 4.0) {
            CoordinateHandle *handle = handleAt(event->scenePos());
            if (handle && (activeTool == TOOL_EDGE || activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH || activeTool == TOOL_BEZIER)) {
                handlePressed(handle->index(), event->modifiers());
                event->accept();
                return;
            }

            if (activeTool == TOOL_EDGE) {
                pendingEdgeStart = -1;
                selectedHandles.clear();
                syncHandleSelection();
                emit statusMessage("Only existing vertices can be connected with the edge tool.", true);
                event->accept();
                return;
            }

            QPointF tikzPoint = snappedTikzPoint(sceneToTikz(event->scenePos()));

            if (activeTool == TOOL_NODE) {
                emit tikzCommandRequested("\\node" + commandOptions(nodeStyle)
                                          + " at " + formatCoordinate(tikzPoint.x(), tikzPoint.y()) + " {};");
            } else if (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH) {
                addPathPoint(tikzPoint);
            } else if (activeTool == TOOL_BEZIER) {
                addBezierPoint(tikzPoint);
            }
        }

        event->accept();
        return;
    }

    if (selectingByArea && event->button() == Qt::LeftButton) {
        selectingByArea = false;
        selectionRect->hide();
        selectHandlesInRect(QRectF(selectionOrigin, event->scenePos()),
                            event->modifiers() & Qt::ControlModifier);
        event->accept();
        return;
    }

    QGraphicsScene::mouseReleaseEvent(event);
}

void PictureScene::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
    if ((activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH) && event->button() == Qt::LeftButton) {
        finishPath(true);
        emit defaultToolRequested();
        event->accept();
        return;
    }

    if (activeTool == TOOL_BEZIER && event->button() == Qt::LeftButton) {
        finishBezierPath();
        emit defaultToolRequested();
        event->accept();
        return;
    }

    QGraphicsScene::mouseDoubleClickEvent(event);
}

void PictureScene::handleMoved(int index, QPointF scenePos)
{
    if (index < 0 || index >= coordinates.size())
        return;

    QPointF tikzPoint = snappedTikzPoint(sceneToTikz(scenePos));
    QPointF shift(tikzPoint.x() - coordinates[index].x,
                  tikzPoint.y() - coordinates[index].y);

    if (!selectedHandles.contains(index))
        selectHandle(index, true);

    for (int selectedIndex : selectedHandles) {
        if (selectedIndex < 0 || selectedIndex >= coordinates.size())
            continue;

        QPointF shifted(coordinates[selectedIndex].x + shift.x(),
                        coordinates[selectedIndex].y + shift.y());
        handles[selectedIndex]->setPos(tikzToScene(shifted.x(), shifted.y()));
        handles[selectedIndex]->setToolTip(formatCoordinate(shifted.x(), shifted.y()));
    }
}

void PictureScene::handleDragFinished(int index, QPointF scenePos)
{
    if (index < 0 || index >= coordinates.size())
        return;

    QPointF tikzPoint = snappedTikzPoint(sceneToTikz(scenePos));
    QPointF shift(tikzPoint.x() - coordinates[index].x,
                  tikzPoint.y() - coordinates[index].y);

    if (!selectedHandles.contains(index))
        selectHandle(index, true);

    QVector<int> starts;
    QVector<int> lengths;
    QVector<QString> replacements;
    for (int selectedIndex : selectedHandles) {
        if (selectedIndex < 0 || selectedIndex >= coordinates.size())
            continue;

        QPointF shifted(coordinates[selectedIndex].x + shift.x(),
                        coordinates[selectedIndex].y + shift.y());
        starts.append(coordinates[selectedIndex].start);
        lengths.append(coordinates[selectedIndex].length);
        replacements.append(formatCoordinate(shifted.x(), shifted.y()));
    }

    if (starts.size() == 1) {
        emit sourceCoordinateChanged(starts.first(), lengths.first(), replacements.first());
    } else if (!starts.isEmpty()) {
        emit sourceCoordinatesChanged(starts, lengths, replacements);
    }
}

void PictureScene::handlePressed(int index, Qt::KeyboardModifiers modifiers)
{
    if (index < 0 || index >= coordinates.size())
        return;

    if (activeTool == TOOL_EDGE) {
        if (pendingEdgeStart < 0) {
            pendingEdgeStart = index;
            selectHandle(index, true);
            emit statusMessage("Edge start selected. Click another vertex to create the edge.", false);
        } else {
            QSet<QString> usedNames = collectUsedNodeNames();
            QVector<int> starts;
            QVector<int> lengths;
            QVector<QString> replacements;
            QString startAlias = ensureCoordinateAlias(pendingEdgeStart, usedNames, starts, lengths, replacements);
            QString endAlias = pendingEdgeStart == index
                    ? startAlias
                    : ensureCoordinateAlias(index, usedNames, starts, lengths, replacements);

            if (!starts.isEmpty())
                emit sourceCoordinatesChanged(starts, lengths, replacements);

            QString edgeOperator = pendingEdgeStart == index
                    ? " edge[loop, looseness=20] "
                    : " edge ";
            emit tikzCommandRequested("\\draw" + commandOptions(edgeStyle)
                                      + " (" + startAlias + ")" + edgeOperator + "(" + endAlias + ");");
            pendingEdgeStart = -1;
            selectHandle(index, true);
        }
        emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
        return;
    }

    if (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH) {
        addPathReferencePoint(index);
        emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
        return;
    }

    if (activeTool == TOOL_BEZIER) {
        addBezierReferencePoint(index);
        emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
        return;
    }

    if (activeTool != TOOL_MOVE)
        return;

    if (modifiers & Qt::ControlModifier)
        toggleHandle(index);
    else if (!selectedHandles.contains(index))
        selectHandle(index, true);

    emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
}
