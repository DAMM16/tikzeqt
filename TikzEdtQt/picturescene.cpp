#include "picturescene.h"
#include <QBrush>
#include <QCursor>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QRegularExpression>
#include <QTimer>
#include <QtMath>
#include <climits>

namespace {
const int ArcHandleBase = 1000000;
const qreal CoordinateHandleRadius = 4.0;

QRegularExpression numericCoordinateExpression()
{
    return QRegularExpression("([+-]?\\d+(?:\\.\\d+)?)\\s*,\\s*([+-]?\\d+(?:\\.\\d+)?)");
}

bool isEscaped(const QString &text, int index)
{
    int slashCount = 0;
    for (int i = index - 1; i >= 0 && text[i] == '\\'; --i)
        ++slashCount;
    return slashCount % 2 == 1;
}

int matchingBrace(const QString &text, int openBrace)
{
    int depth = 0;
    for (int i = openBrace; i < text.length(); ++i) {
        if (text[i] == '%' && !isEscaped(text, i)) {
            while (i < text.length() && text[i] != '\n')
                ++i;
            continue;
        }
        if (text[i] == '{')
            ++depth;
        else if (text[i] == '}') {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return -1;
}

int nextNonSpace(const QString &text, int index)
{
    while (index < text.length() && text[index].isSpace())
        ++index;
    return index;
}

int nextBraceStart(const QString &text, int index)
{
    index = nextNonSpace(text, index);
    return index < text.length() && text[index] == '{' ? index : -1;
}

bool overlaySpecMatches(const QString &spec, int page)
{
    if (spec.trimmed().isEmpty())
        return true;

    for (const QString &rawPart : spec.split(',', Qt::SkipEmptyParts)) {
        QString part = rawPart.trimmed();
        if (part == "-")
            return true;
        if (part.contains('+'))
            return true;

        int dash = part.indexOf('-');
        if (dash >= 0) {
            QString startText = part.left(dash).trimmed();
            QString endText = part.mid(dash + 1).trimmed();
            bool startOk = false;
            bool endOk = false;
            int start = startText.isEmpty() ? 1 : startText.toInt(&startOk);
            int end = endText.isEmpty() ? INT_MAX : endText.toInt(&endOk);
            if ((startText.isEmpty() || startOk) && (endText.isEmpty() || endOk)
                    && page >= start && page <= end)
                return true;
            continue;
        }

        bool ok = false;
        int single = part.toInt(&ok);
        if (ok && page == single)
            return true;
    }

    return false;
}

QVector<bool> visibleSourceMask(const QString &sourceCode, bool beamerMode, int beamerPage, bool showAllBeamerNodes)
{
    QVector<bool> mask(sourceCode.length(), true);

    for (int i = 0; i < sourceCode.length(); ++i) {
        if (sourceCode[i] != '%' || isEscaped(sourceCode, i))
            continue;
        while (i < sourceCode.length() && sourceCode[i] != '\n') {
            mask[i] = false;
            ++i;
        }
    }

    if (!beamerMode || showAllBeamerNodes)
        return mask;

    auto applyRange = [&](int start, int end, bool visible) {
        start = qMax(0, start);
        end = qMin(end, sourceCode.length());
        for (int i = start; i < end; ++i)
            mask[i] = mask[i] && visible;
    };

    QRegularExpression commandExpression("\\\\(only|uncover|visible|invisible|onslide|alt)\\s*<([^>]*)>");
    QRegularExpressionMatchIterator commandMatches = commandExpression.globalMatch(sourceCode);
    while (commandMatches.hasNext()) {
        QRegularExpressionMatch match = commandMatches.next();
        QString command = match.captured(1);
        bool visible = overlaySpecMatches(match.captured(2), beamerPage);
        int firstBrace = nextBraceStart(sourceCode, match.capturedEnd(0));
        if (firstBrace < 0)
            continue;
        int firstEnd = matchingBrace(sourceCode, firstBrace);
        if (firstEnd < 0)
            continue;

        if (command == "alt") {
            applyRange(firstBrace + 1, firstEnd, visible);
            int secondBrace = nextBraceStart(sourceCode, firstEnd + 1);
            if (secondBrace >= 0) {
                int secondEnd = matchingBrace(sourceCode, secondBrace);
                if (secondEnd >= 0)
                    applyRange(secondBrace + 1, secondEnd, !visible);
            }
        } else {
            applyRange(firstBrace + 1, firstEnd, command == "invisible" ? !visible : visible);
        }
    }

    QRegularExpression tikzCommandExpression("\\\\(draw|path|node|coordinate|fill|filldraw)\\b\\s*<([^>]*)>");
    QRegularExpressionMatchIterator tikzCommandMatches = tikzCommandExpression.globalMatch(sourceCode);
    while (tikzCommandMatches.hasNext()) {
        QRegularExpressionMatch match = tikzCommandMatches.next();
        int end = sourceCode.indexOf(';', match.capturedEnd(0));
        if (end < 0)
            end = sourceCode.length();
        else
            ++end;
        applyRange(match.capturedEnd(0), end, overlaySpecMatches(match.captured(2), beamerPage));
    }

    QRegularExpression envExpression("\\\\begin\\{(onlyenv|uncoverenv|visibleenv|invisibleenv|altenv)\\}\\s*<([^>]*)>");
    QRegularExpressionMatchIterator envMatches = envExpression.globalMatch(sourceCode);
    while (envMatches.hasNext()) {
        QRegularExpressionMatch match = envMatches.next();
        QString env = match.captured(1);
        bool visible = overlaySpecMatches(match.captured(2), beamerPage);
        QString endToken = "\\end{" + env + "}";
        int end = sourceCode.indexOf(endToken, match.capturedEnd(0));
        if (end < 0)
            continue;
        applyRange(match.capturedEnd(0), end, env == "invisibleenv" ? !visible : visible);
    }

    return mask;
}

bool rangeVisible(const QVector<bool> &mask, int start, int length)
{
    if (start < 0 || length <= 0 || start >= mask.size())
        return false;
    int end = qMin(start + length, mask.size());
    for (int i = start; i < end; ++i) {
        if (mask[i])
            return true;
    }
    return false;
}

bool containsVisibleSemicolon(const QString &text, const QVector<bool> &mask, int start, int end)
{
    start = qMax(0, start);
    end = qMin(end, text.length());
    for (int i = start; i < end && i < mask.size(); ++i) {
        if (text[i] == ';' && mask[i])
            return true;
    }
    return false;
}

double tikzLengthToCentimeters(const QString &raw, bool *ok = 0)
{
    QRegularExpression lengthExpression("^\\s*([+-]?\\d+(?:\\.\\d+)?)\\s*([a-zA-Z]*)\\s*$");
    QRegularExpressionMatch match = lengthExpression.match(raw);
    if (!match.hasMatch()) {
        if (ok)
            *ok = false;
        return 0.0;
    }

    bool numberOk = false;
    double value = match.captured(1).toDouble(&numberOk);
    QString unit = match.captured(2).toLower();
    if (!numberOk) {
        if (ok)
            *ok = false;
        return 0.0;
    }

    if (unit.isEmpty() || unit == "cm") {
        if (ok)
            *ok = true;
        return value;
    }
    if (unit == "mm") {
        if (ok)
            *ok = true;
        return value / 10.0;
    }
    if (unit == "pt") {
        if (ok)
            *ok = true;
        return value * 2.54 / 72.27;
    }
    if (unit == "bp") {
        if (ok)
            *ok = true;
        return value * 2.54 / 72.0;
    }
    if (unit == "in") {
        if (ok)
            *ok = true;
        return value * 2.54;
    }

    if (ok)
        *ok = false;
    return 0.0;
}

QPointF translationFromOptions(const QString &options)
{
    QPointF offset;
    QString number = "[+-]?\\d+(?:\\.\\d+)?";

    QRegularExpression shiftExpression("\\bshift\\s*=\\s*\\{?\\(\\s*(" + number + ")\\s*,\\s*(" + number + ")\\s*\\)\\}?");
    QRegularExpressionMatchIterator shifts = shiftExpression.globalMatch(options);
    while (shifts.hasNext()) {
        QRegularExpressionMatch match = shifts.next();
        offset += QPointF(match.captured(1).toDouble(), match.captured(2).toDouble());
    }

    QRegularExpression xshiftExpression("\\bxshift\\s*=\\s*([^,\\]\\}]+)");
    QRegularExpressionMatchIterator xshifts = xshiftExpression.globalMatch(options);
    while (xshifts.hasNext()) {
        QRegularExpressionMatch match = xshifts.next();
        bool ok = false;
        double value = tikzLengthToCentimeters(match.captured(1), &ok);
        if (ok)
            offset.rx() += value;
    }

    QRegularExpression yshiftExpression("\\byshift\\s*=\\s*([^,\\]\\}]+)");
    QRegularExpressionMatchIterator yshifts = yshiftExpression.globalMatch(options);
    while (yshifts.hasNext()) {
        QRegularExpressionMatch match = yshifts.next();
        bool ok = false;
        double value = tikzLengthToCentimeters(match.captured(1), &ok);
        if (ok)
            offset.ry() += value;
    }

    return offset;
}

int matchingBracket(const QString &text, int openBracket)
{
    int depth = 0;
    for (int i = openBracket; i < text.length(); ++i) {
        if (text[i] == '%' && !isEscaped(text, i)) {
            while (i < text.length() && text[i] != '\n')
                ++i;
            continue;
        }
        if (text[i] == '[')
            ++depth;
        else if (text[i] == ']') {
            --depth;
            if (depth == 0)
                return i;
        }
    }
    return -1;
}

int nextOptionStart(const QString &text, int index)
{
    index = nextNonSpace(text, index);
    return index < text.length() && text[index] == '[' ? index : -1;
}

bool isInsideRange(const QVector<QPair<int, int> > &ranges, int index)
{
    for (const QPair<int, int> &range : ranges) {
        if (index >= range.first && index < range.second)
            return true;
    }
    return false;
}

QVector<QPair<int, int> > optionRangesBefore(const QString &sourceCode, int limit)
{
    QVector<QPair<int, int> > ranges;
    QRegularExpression optionExpression("\\[[^\\]]*\\]");
    QRegularExpressionMatchIterator it = optionExpression.globalMatch(sourceCode.left(limit));
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        ranges.append(qMakePair(match.capturedStart(0), match.capturedEnd(0)));
    }
    return ranges;
}

QPointF transformedCurrentPoint(const QPointF &localPoint, const QPointF &base,
                                const QString &modifier, const QPointF &transformOffset)
{
    if (modifier == "+" || modifier == "++")
        return base + localPoint;
    return localPoint + transformOffset;
}

QPointF translationOffsetAt(const QString &sourceCode, int index)
{
    QVector<QPointF> scopeStack;
    QSet<int> consumedOptionStarts;
    QPointF scopeOffset;
    QPointF pathOffset;
    int lastStatementStart = 0;

    QRegularExpression tokenExpression("\\\\begin\\{(tikzpicture|scope)\\}|\\\\end\\{(tikzpicture|scope)\\}|\\\\(?:draw|path|node|coordinate|fill|filldraw)\\b|\\[[^\\]]*\\]|;");
    QRegularExpressionMatchIterator it = tokenExpression.globalMatch(sourceCode.left(index));
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        int start = match.capturedStart(0);
        QString token = match.captured(0);

        if (token == ";") {
            pathOffset = QPointF();
            lastStatementStart = match.capturedEnd(0);
            continue;
        }

        if (token.startsWith("\\end")) {
            if (!scopeStack.isEmpty()) {
                scopeOffset -= scopeStack.takeLast();
                pathOffset = QPointF();
            }
            continue;
        }

        if (token.startsWith("\\begin")) {
            QString env = match.captured(1);
            int optionStart = nextOptionStart(sourceCode, match.capturedEnd(0));
            QPointF offset;
            if (optionStart >= 0) {
                int optionEnd = matchingBracket(sourceCode, optionStart);
                if (optionEnd >= 0 && optionEnd < index) {
                    offset = translationFromOptions(sourceCode.mid(optionStart + 1, optionEnd - optionStart - 1));
                    consumedOptionStarts.insert(optionStart);
                }
            }
            Q_UNUSED(env);
            scopeStack.append(offset);
            scopeOffset += offset;
            pathOffset = QPointF();
            continue;
        }

        if (token.startsWith("\\")) {
            continue;
        }

        if (token.startsWith("[") && start >= lastStatementStart && !consumedOptionStarts.contains(start)) {
            pathOffset += translationFromOptions(token.mid(1, token.length() - 2));
            continue;
        }
    }

    return scopeOffset + pathOffset;
}

double tikzPictureScaleFromSource(const QString &sourceCode)
{
    QRegularExpression beginExpression("\\\\begin\\{tikzpicture\\}");
    QRegularExpressionMatch beginMatch = beginExpression.match(sourceCode);
    if (!beginMatch.hasMatch())
        return 1.0;

    int optionStart = nextOptionStart(sourceCode, beginMatch.capturedEnd(0));
    if (optionStart < 0)
        return 1.0;

    int optionEnd = matchingBracket(sourceCode, optionStart);
    if (optionEnd < 0)
        return 1.0;

    QString options = sourceCode.mid(optionStart + 1, optionEnd - optionStart - 1);
    QRegularExpression scaleExpression("(?:^|,)\\s*scale\\s*=\\s*([+-]?\\d+(?:\\.\\d+)?)");
    QRegularExpressionMatch scaleMatch = scaleExpression.match(options);
    if (!scaleMatch.hasMatch())
        return 1.0;

    double scale = scaleMatch.captured(1).toDouble();
    return qFuzzyIsNull(scale) ? 1.0 : scale;
}

bool isLikelyNamedCoordinateDefinition(const QString &sourceCode, int tokenStart, int tokenEnd)
{
    int statementStart = sourceCode.lastIndexOf(';', tokenStart);
    statementStart = statementStart < 0 ? 0 : statementStart + 1;
    int statementEnd = sourceCode.indexOf(';', tokenEnd);
    statementEnd = statementEnd < 0 ? sourceCode.length() : statementEnd;

    QString before = sourceCode.mid(statementStart, tokenStart - statementStart).trimmed();
    QString after = sourceCode.mid(tokenEnd, statementEnd - tokenEnd);
    if (before.endsWith("node") || before.endsWith("coordinate"))
        return true;

    QRegularExpression commandExpression("\\\\(node|coordinate)\\b");
    if (commandExpression.match(before).hasMatch()
            && QRegularExpression("^\\s*at\\b").match(after).hasMatch())
        return true;

    return false;
}

QHash<QString, QPointF> collectNamedCoordinatePositions(const QString &sourceCode, const QVector<bool> &mask)
{
    QHash<QString, QPointF> names;
    const QVector<QPair<int, int> > optionRanges = optionRangesBefore(sourceCode, sourceCode.length());
    QString number = "[+-]?\\d+(?:\\.\\d+)?";
    QString name = "[A-Za-z_][A-Za-z0-9_:.\\-]*";

    QRegularExpression namedAtExpression("\\\\(?:node|coordinate)\\b[^;]*?\\((" + name
                                         + ")\\)\\s*at\\s*\\((" + number + ")\\s*,\\s*("
                                         + number + ")\\)");
    QRegularExpressionMatchIterator namedAt = namedAtExpression.globalMatch(sourceCode);
    while (namedAt.hasNext()) {
        QRegularExpressionMatch match = namedAt.next();
        if (!rangeVisible(mask, match.capturedStart(0), match.capturedLength(0)))
            continue;
        if (isInsideRange(optionRanges, match.capturedStart(0)))
            continue;
        QPointF offset = translationOffsetAt(sourceCode, match.capturedStart(0));
        names.insert(match.captured(1), QPointF(match.captured(2).toDouble(),
                                                match.captured(3).toDouble()) + offset);
    }

    QRegularExpression trailingNodeExpression("\\((" + number + ")\\s*,\\s*(" + number
                                              + ")\\)\\s*node\\b(?:\\s*\\[[^\\]]*\\])?\\s*\\(("
                                              + name + ")\\)");
    QRegularExpressionMatchIterator trailingNodes = trailingNodeExpression.globalMatch(sourceCode);
    while (trailingNodes.hasNext()) {
        QRegularExpressionMatch match = trailingNodes.next();
        if (!rangeVisible(mask, match.capturedStart(0), match.capturedLength(0)))
            continue;
        if (isInsideRange(optionRanges, match.capturedStart(0)))
            continue;
        QPointF offset = translationOffsetAt(sourceCode, match.capturedStart(0));
        names.insert(match.captured(3), QPointF(match.captured(1).toDouble(),
                                                match.captured(2).toDouble()) + offset);
    }

    return names;
}
}

CoordinateHandle::CoordinateHandle(int index, QGraphicsItem *parent) :
    QGraphicsObject(parent),
    coordinateIndex(index)
{
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptHoverEvents(true);
    setFlag(QGraphicsItem::ItemIgnoresTransformations);
}

QRectF CoordinateHandle::boundingRect() const
{
    return QRectF(-CoordinateHandleRadius,
                  -CoordinateHandleRadius,
                  2 * CoordinateHandleRadius,
                  2 * CoordinateHandleRadius);
}

QPainterPath CoordinateHandle::shape() const
{
    QPainterPath path;
    path.addEllipse(boundingRect());
    return path;
}

void CoordinateHandle::paint(QPainter *painter, const QStyleOptionGraphicsItem *, QWidget *)
{
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(isSelected ? QColor(180, 70, 20) : QColor(20, 70, 160), 1.5));
    painter->setBrush(isSelected ? QColor(255, 150, 60, 225) : QColor(60, 140, 255, 210));
    painter->drawEllipse(boundingRect());
    painter->setPen(QPen(Qt::white, 1));
    painter->drawLine(QPointF(-4.5, 0), QPointF(4.5, 0));
    painter->drawLine(QPointF(0, -4.5), QPointF(0, 4.5));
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
    dragMovedEnough = false;
    dragPressScenePos = event->scenePos();
    emit pressed(coordinateIndex, event->modifiers());
    event->accept();
}

void CoordinateHandle::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    if (QLineF(dragPressScenePos, event->scenePos()).length() > 5.0)
        dragMovedEnough = true;

    if (dragMovedEnough)
        emit moved(coordinateIndex, event->scenePos());
    event->accept();
}

void CoordinateHandle::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (dragMovedEnough)
        emit dragFinished(coordinateIndex, event->scenePos());
    dragMovedEnough = false;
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

    pageBorder = new QGraphicsRectItem();
    QPen pageBorderPen(Qt::red, 1.0, Qt::DashLine);
    pageBorderPen.setCosmetic(true);
    pageBorder->setPen(pageBorderPen);
    pageBorder->setBrush(Qt::NoBrush);
    pageBorder->setZValue(1.5);
    pageBorder->hide();
    addItem(pageBorder);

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

    arcPreview = new QGraphicsPathItem();
    QPen arcPen(QColor(180, 70, 20), 1.5, Qt::DashLine);
    arcPen.setCosmetic(true);
    arcPreview->setPen(arcPen);
    arcPreview->setZValue(4.5);
    arcPreview->hide();
    addItem(arcPreview);
}


void PictureScene::onPdfImageReady(const QPixmap &pic)
{
    pdfView->setPixmap(pic);
    setSceneRect(pdfView->boundingRect());
    if (pageBorder) {
        pageBorder->setRect(pdfView->boundingRect().adjusted(0.5, 0.5, -0.5, -0.5));
        pageBorder->setVisible(beamerMode && !pic.isNull());
    }
    rebuildOverlay();
}

void PictureScene::setSourceCode(const QString &code)
{
    sourceCode = code;
    tikzPictureScale = tikzPictureScaleFromSource(sourceCode);
    coordinates.clear();
    arcs.clear();

    const QVector<bool> visibleMask = visibleSourceMask(sourceCode, beamerMode, beamerPage, showAllBeamerNodes);
    const QVector<QPair<int, int> > optionRanges = optionRangesBefore(sourceCode, sourceCode.length());
    const QHash<QString, QPointF> namedCoordinates = collectNamedCoordinatePositions(sourceCode, visibleMask);
    const QRegularExpression numericExpression = numericCoordinateExpression();
    QRegularExpression coordinateExpression(
                "(\\+\\+|\\+)?\\(\\s*([A-Za-z_][A-Za-z0-9_:.\\-]*|[+-]?\\d+(?:\\.\\d+)?\\s*,\\s*[+-]?\\d+(?:\\.\\d+)?)\\s*\\)");
    QRegularExpressionMatchIterator it = coordinateExpression.globalMatch(sourceCode);
    QPointF currentPoint;
    bool hasCurrentPoint = false;
    int previousEnd = 0;
    while (it.hasNext()) {
        QRegularExpressionMatch match = it.next();
        int matchStart = match.capturedStart(0);
        int matchEnd = match.capturedEnd(0);
        if (containsVisibleSemicolon(sourceCode, visibleMask, previousEnd, matchStart))
            hasCurrentPoint = false;

        previousEnd = matchEnd;
        if (!rangeVisible(visibleMask, matchStart, match.capturedLength(0)))
            continue;
        if (isInsideRange(optionRanges, matchStart))
            continue;

        const QString modifier = match.captured(1);
        const QString content = match.captured(2).trimmed();
        const bool relative = modifier == "+" || modifier == "++";

        TikzCoordinateRef coordinate;
        coordinate.start = match.capturedStart(0);
        coordinate.length = match.capturedLength(0);
        coordinate.modifier = modifier;
        coordinate.base = hasCurrentPoint ? currentPoint : QPointF();
        coordinate.transformOffset = translationOffsetAt(sourceCode, matchStart);

        QRegularExpressionMatch numericMatch = numericExpression.match(content);
        if (numericMatch.hasMatch() && numericMatch.capturedStart(0) == 0
                && numericMatch.capturedLength(0) == content.length()) {
            coordinate.localX = numericMatch.captured(1).toDouble();
            coordinate.localY = numericMatch.captured(2).toDouble();
            QPointF absolutePoint = transformedCurrentPoint(QPointF(coordinate.localX, coordinate.localY),
                                                            coordinate.base,
                                                            modifier,
                                                            coordinate.transformOffset);
            coordinate.x = absolutePoint.x();
            coordinate.y = absolutePoint.y();
        } else {
            if (isLikelyNamedCoordinateDefinition(sourceCode, coordinate.start,
                                                  coordinate.start + coordinate.length))
                continue;
            if (!namedCoordinates.contains(content))
                continue;

            QPointF namedPoint = namedCoordinates.value(content);
            coordinate.name = content;
            coordinate.named = true;
            coordinate.editable = false;
            coordinate.localX = namedPoint.x();
            coordinate.localY = namedPoint.y();
            QPointF absolutePoint = transformedCurrentPoint(namedPoint,
                                                            coordinate.base,
                                                            modifier,
                                                            coordinate.transformOffset);
            coordinate.x = absolutePoint.x();
            coordinate.y = absolutePoint.y();
        }

        if (!coordinate.editable) {
            if (modifier != "+") {
                currentPoint = QPointF(coordinate.x, coordinate.y);
                hasCurrentPoint = true;
            }
            continue;
        }

        coordinates.append(coordinate);
        if (modifier != "+") {
            currentPoint = QPointF(coordinate.x, coordinate.y);
            hasCurrentPoint = true;
        }
    }

    parseArcReferences();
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

void PictureScene::setArcPolarGridEnabled(bool enabled)
{
    if (arcPolarGridEnabled == enabled)
        return;

    arcPolarGridEnabled = enabled;
    update();
}

void PictureScene::setArcPolarAngleStep(double angle)
{
    if (angle <= 0)
        return;

    arcPolarAngleStep = angle;
    update();
}

void PictureScene::setRenderResolution(double dpi)
{
    if (dpi <= 0)
        return;

    pixelsPerCentimeter = dpi / 2.54;
    rebuildOverlay();
}

void PictureScene::setBeamerMode(bool enabled)
{
    if (beamerMode == enabled)
        return;

    beamerMode = enabled;
    if (pageBorder)
        pageBorder->setVisible(beamerMode && !pdfView->pixmap().isNull());
    setSourceCode(sourceCode);
}

void PictureScene::setBeamerPage(int page)
{
    page = qMax(1, page);
    if (beamerPage == page)
        return;

    beamerPage = page;
    setSourceCode(sourceCode);
}

void PictureScene::setShowAllBeamerNodes(bool enabled)
{
    if (showAllBeamerNodes == enabled)
        return;

    showAllBeamerNodes = enabled;
    setSourceCode(sourceCode);
}

void PictureScene::setActiveTool(WysiwygToolType tool)
{
    WysiwygToolType previousTool = activeTool;
    activeTool = tool;
    if (tool == TOOL_ARC_EDIT)
        arcEditHandlesVisible = true;
    else if (previousTool == TOOL_ARC_EDIT) {
        arcEditHandlesVisible = false;
        clearArcHandles();
        clearArcEditGuides();
    }
    pendingEdgeStart = -1;
    drawingRectangle = false;
    drawingEllipse = false;
    rectangleStartHandle = -1;
    if (rectanglePreview)
        rectanglePreview->hide();
    if (ellipsePreview)
        ellipsePreview->hide();
    if (arcPreview)
        arcPreview->hide();
    clearPathState();
    clearArcState();
    clearToolPreview();
    clearBezierControlPreviews();
    clearShapePreviewLines();
    if (tool == TOOL_ARC_EDIT)
        rebuildArcHandles();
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

void PictureScene::setVerticesVisible(bool visible)
{
    if (verticesVisible == visible)
        return;

    verticesVisible = visible;
    rebuildOverlay();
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

    if (activeTool == TOOL_ARC) {
        clearArcState();
        return true;
    }

    if (activeTool == TOOL_ARC_EDIT)
        return true;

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
    clearArcHandles();
    clearArcEditGuides();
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

    if (!verticesVisible) {
        updateToolCursor();
        return;
    }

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
    if (arcEditHandlesVisible || activeTool == TOOL_ARC_EDIT) {
        rebuildArcEditGuides();
        rebuildArcHandles();
    }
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
    if (beamerMode) {
        return QRectF(-pdfWidthCm / 2.0,
                      -pdfHeightCm / 2.0,
                      pdfWidthCm,
                      pdfHeightCm);
    }

    QPointF center = coords.center();

    return QRectF(center.x() - pdfWidthCm / 2.0,
                  center.y() - pdfHeightCm / 2.0,
                  pdfWidthCm,
                  pdfHeightCm);
}

QRectF PictureScene::coordinateBounds() const
{
    if (coordinates.isEmpty() && arcs.isEmpty())
        return QRectF(-1, -1, 2, 2);

    QPointF firstPoint;
    if (!coordinates.isEmpty())
        firstPoint = scaledTikzPoint(QPointF(coordinates.first().x, coordinates.first().y));
    else
        firstPoint = scaledTikzPoint(arcs.first().center);

    double minX = firstPoint.x();
    double maxX = firstPoint.x();
    double minY = firstPoint.y();
    double maxY = firstPoint.y();

    for (const TikzCoordinateRef &coordinate : coordinates) {
        QPointF point = scaledTikzPoint(QPointF(coordinate.x, coordinate.y));
        minX = qMin(minX, point.x());
        maxX = qMax(maxX, point.x());
        minY = qMin(minY, point.y());
        maxY = qMax(maxY, point.y());
    }

    for (const TikzArcRef &arc : arcs) {
        QVector<QPointF> points;
        points << arc.center << arc.startPoint << arc.endPoint;
        for (const QPointF &point : points) {
            QPointF scaled = scaledTikzPoint(point);
            minX = qMin(minX, scaled.x());
            maxX = qMax(maxX, scaled.x());
            minY = qMin(minY, scaled.y());
            maxY = qMax(maxY, scaled.y());
        }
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

QPointF PictureScene::beamerPreviewOffsetCm() const
{
    return QPointF();
}

QPointF PictureScene::scaledTikzPoint(const QPointF &point) const
{
    return QPointF(point.x() * tikzPictureScale, point.y() * tikzPictureScale);
}

QPointF PictureScene::unscaledTikzPoint(const QPointF &point) const
{
    if (qFuzzyIsNull(tikzPictureScale))
        return point;
    return QPointF(point.x() / tikzPictureScale, point.y() / tikzPictureScale);
}

QPointF PictureScene::tikzToScene(double x, double y) const
{
    QRectF source = tikzBounds();
    QPointF offset = beamerPreviewOffsetCm();
    QPointF scaled = scaledTikzPoint(QPointF(x, y));

    double sceneX = (scaled.x() - source.left() + offset.x()) * pixelsPerCentimeter;
    double sceneY = (source.bottom() - scaled.y() - offset.y()) * pixelsPerCentimeter;
    return QPointF(sceneX, sceneY);
}

QPointF PictureScene::sceneToTikz(const QPointF &scenePoint) const
{
    QRectF source = tikzBounds();
    QPointF offset = beamerPreviewOffsetCm();

    double scaledX = scenePoint.x() / pixelsPerCentimeter + source.left() - offset.x();
    double scaledY = source.bottom() - scenePoint.y() / pixelsPerCentimeter - offset.y();
    return unscaledTikzPoint(QPointF(scaledX, scaledY));
}

QString PictureScene::formatCoordinate(double x, double y) const
{
    return QString("(%1,%2)")
            .arg(QString::number(x, 'f', 2))
            .arg(QString::number(y, 'f', 2));
}

QString PictureScene::replacementForCoordinate(const TikzCoordinateRef &coordinate,
                                               const QPointF &absolutePoint) const
{
    if (coordinate.modifier == "+" || coordinate.modifier == "++") {
        QPointF localPoint(absolutePoint.x() - coordinate.base.x(),
                           absolutePoint.y() - coordinate.base.y());
        return coordinate.modifier + formatCoordinate(localPoint.x(), localPoint.y());
    }

    QPointF localPoint = absolutePoint - coordinate.transformOffset;
    return formatCoordinate(localPoint.x(), localPoint.y());
}

QPointF PictureScene::snappedTikzPoint(const QPointF &point) const
{
    if (!gridEnabled || gridStep <= 0)
        return point;

    return QPointF(qRound(point.x() / gridStep) * gridStep,
                   qRound(point.y() / gridStep) * gridStep);
}

QPointF PictureScene::snappedArcPoint(const QPointF &point) const
{
    if (!arcPolarGridEnabled || activeTool != TOOL_ARC || pathPoints.isEmpty())
        return snappedTikzPoint(point);

    QPointF center = pathPoints.first();
    double dx = point.x() - center.x();
    double dy = point.y() - center.y();
    double radius = qSqrt(dx * dx + dy * dy);
    if (gridStep > 0)
        radius = qRound(radius / gridStep) * gridStep;

    double angle = qRadiansToDegrees(qAtan2(dy, dx));
    if (arcPolarAngleStep > 0)
        angle = qRound(angle / arcPolarAngleStep) * arcPolarAngleStep;

    double radians = qDegreesToRadians(angle);
    return QPointF(center.x() + radius * qCos(radians),
                   center.y() + radius * qSin(radians));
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

void PictureScene::parseArcReferences()
{
    arcs.clear();
    const QVector<bool> visibleMask = visibleSourceMask(sourceCode, beamerMode, beamerPage, showAllBeamerNodes);

    const QString number = "([+-]?\\d+(?:\\.\\d+)?)";
    const QString coordinatePattern = "\\(" + number + "\\s*,\\s*" + number + "\\)";
    QRegularExpression drawExpression("\\\\draw\\b([^;]*?\\barc\\s*\\([^;]*?\\)\\s*(?:--\\s*cycle\\s*)?);");
    QRegularExpression coordinateExpression(coordinatePattern);
    QRegularExpression arcExpression("\\barc\\s*\\(\\s*" + number + "\\s*:\\s*" + number + "\\s*:\\s*" + number + "\\s*\\)");

    QRegularExpressionMatchIterator statements = drawExpression.globalMatch(sourceCode);
    while (statements.hasNext()) {
        QRegularExpressionMatch statement = statements.next();
        if (!rangeVisible(visibleMask, statement.capturedStart(0), statement.capturedLength(0)))
            continue;

        QString body = statement.captured(1);
        QRegularExpressionMatch arcMatch = arcExpression.match(body);
        if (!arcMatch.hasMatch())
            continue;

        QString beforeArc = body.left(arcMatch.capturedStart(0));
        QVector<QRegularExpressionMatch> pointMatches;
        QRegularExpressionMatchIterator points = coordinateExpression.globalMatch(beforeArc);
        while (points.hasNext())
            pointMatches.append(points.next());
        if (pointMatches.isEmpty())
            continue;

        QRegularExpressionMatch startMatch = pointMatches.last();
        QPointF startPoint(startMatch.captured(1).toDouble(), startMatch.captured(2).toDouble());
        double startAngle = arcMatch.captured(1).toDouble();
        double endAngle = arcMatch.captured(2).toDouble();
        double radius = arcMatch.captured(3).toDouble();
        double startRadians = qDegreesToRadians(startAngle);
        QPointF center(startPoint.x() - radius * qCos(startRadians),
                       startPoint.y() - radius * qSin(startRadians));
        bool pie = body.mid(arcMatch.capturedEnd(0)).contains(QRegularExpression("--\\s*cycle"));
        if (pie && pointMatches.size() >= 2) {
            QRegularExpressionMatch centerMatch = pointMatches.first();
            center = QPointF(centerMatch.captured(1).toDouble(), centerMatch.captured(2).toDouble());
        }

        double endRadians = qDegreesToRadians(endAngle);
        QPointF endPoint(center.x() + radius * qCos(endRadians),
                         center.y() + radius * qSin(endRadians));

        TikzArcRef arc;
        arc.start = statement.capturedStart(0);
        arc.length = statement.capturedLength(0);
        arc.center = center;
        arc.startPoint = startPoint;
        arc.endPoint = endPoint;
        arc.pie = pie;
        arc.options = beforeArc.left(pointMatches.first().capturedStart(0)).trimmed();
        arcs.append(arc);
    }
}

QString PictureScene::arcCommand(const TikzArcRef &arc) const
{
    double radius = QLineF(arc.center, arc.startPoint).length();
    double startAngle = qRadiansToDegrees(qAtan2(arc.startPoint.y() - arc.center.y(),
                                                arc.startPoint.x() - arc.center.x()));
    double endAngle = qRadiansToDegrees(qAtan2(arc.endPoint.y() - arc.center.y(),
                                              arc.endPoint.x() - arc.center.x()));
    double span = endAngle - startAngle;
    while (span > 180.0)
        span -= 360.0;
    while (span <= -180.0)
        span += 360.0;
    endAngle = startAngle + span;

    QString prefix = "\\draw";
    if (!arc.options.isEmpty())
        prefix += " " + arc.options;

    QString arcPart = QString(" arc (%1:%2:%3)")
            .arg(QString::number(startAngle, 'f', 2))
            .arg(QString::number(endAngle, 'f', 2))
            .arg(QString::number(radius, 'f', 2));

    if (arc.pie) {
        return prefix + " " + formatCoordinate(arc.center.x(), arc.center.y())
                + " -- " + formatCoordinate(arc.startPoint.x(), arc.startPoint.y())
                + arcPart + " -- cycle;";
    }

    return prefix + " " + formatCoordinate(arc.startPoint.x(), arc.startPoint.y()) + arcPart + ";";
}

int PictureScene::arcHandleIndex(int arcIndex, int pointIndex) const
{
    return ArcHandleBase + arcIndex * 3 + pointIndex;
}

bool PictureScene::decodeArcHandleIndex(int index, int &arcIndex, int &pointIndex) const
{
    if (index < ArcHandleBase)
        return false;

    int offset = index - ArcHandleBase;
    arcIndex = offset / 3;
    pointIndex = offset % 3;
    return arcIndex >= 0 && arcIndex < arcs.size() && pointIndex >= 0 && pointIndex < 3;
}

int PictureScene::arcPointAt(const QPointF &scenePos) const
{
    const double tolerance = 8.0;
    for (int arcIndex = 0; arcIndex < arcs.size(); ++arcIndex) {
        QVector<QPointF> points;
        points << arcs[arcIndex].center << arcs[arcIndex].startPoint << arcs[arcIndex].endPoint;
        for (int pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
            QPointF scenePoint = tikzToScene(points[pointIndex].x(), points[pointIndex].y());
            if (QLineF(scenePoint, scenePos).length() <= tolerance)
                return arcHandleIndex(arcIndex, pointIndex);
        }
    }
    return -1;
}

void PictureScene::rebuildArcHandles()
{
    clearArcHandles();
    for (int arcIndex = 0; arcIndex < arcs.size(); ++arcIndex) {
        QVector<QPointF> points;
        points << arcs[arcIndex].center << arcs[arcIndex].startPoint << arcs[arcIndex].endPoint;
        QStringList names;
        names << "Arc center" << "Arc start" << "Arc end";
        for (int pointIndex = 0; pointIndex < points.size(); ++pointIndex) {
            CoordinateHandle *handle = new CoordinateHandle(arcHandleIndex(arcIndex, pointIndex));
            handle->setToolTip(names[pointIndex] + " " + formatCoordinate(points[pointIndex].x(), points[pointIndex].y()));
            handle->setZValue(pointIndex == 0 ? 6.3 : 6);
            handle->setPos(tikzToScene(points[pointIndex].x(), points[pointIndex].y()));
            connect(handle, SIGNAL(moved(int,QPointF)), this, SLOT(handleMoved(int,QPointF)));
            connect(handle, SIGNAL(dragFinished(int,QPointF)), this, SLOT(handleDragFinished(int,QPointF)));
            connect(handle, SIGNAL(pressed(int,Qt::KeyboardModifiers)), this, SLOT(handlePressed(int,Qt::KeyboardModifiers)));
            addItem(handle);
            arcHandles.append(handle);
        }
    }
}

void PictureScene::clearArcHandles()
{
    for (CoordinateHandle *handle : arcHandles) {
        removeItem(handle);
        handle->deleteLater();
    }
    arcHandles.clear();
}

void PictureScene::rebuildArcEditGuides()
{
    clearArcEditGuides();
    QPen guidePen(QColor(180, 70, 20), 1.2, Qt::DashLine);
    guidePen.setCosmetic(true);
    for (const TikzArcRef &arc : arcs) {
        QPointF centerScene = tikzToScene(arc.center.x(), arc.center.y());
        QPointF startScene = tikzToScene(arc.startPoint.x(), arc.startPoint.y());
        QPointF endScene = tikzToScene(arc.endPoint.x(), arc.endPoint.y());

        QGraphicsLineItem *startRadius = addLine(QLineF(centerScene, startScene), guidePen);
        QGraphicsLineItem *endRadius = addLine(QLineF(centerScene, endScene), guidePen);
        startRadius->setZValue(4.2);
        endRadius->setZValue(4.2);
        arcEditGuideItems.append(startRadius);
        arcEditGuideItems.append(endRadius);
    }
}

void PictureScene::clearArcEditGuides()
{
    for (QGraphicsItem *item : arcEditGuideItems) {
        removeItem(item);
        delete item;
    }
    arcEditGuideItems.clear();
}

void PictureScene::finishArcHandleDrag(int index, const QPointF &scenePos)
{
    int arcIndex = -1;
    int pointIndex = -1;
    if (!decodeArcHandleIndex(index, arcIndex, pointIndex))
        return;

    TikzArcRef arc = arcs[arcIndex];
    QPointF movedPoint = snappedTikzPoint(sceneToTikz(scenePos));
    if (pointIndex == 0) {
        QPointF delta = movedPoint - arc.center;
        arc.center = movedPoint;
        arc.startPoint += delta;
        arc.endPoint += delta;
        emit sourceCoordinateChanged(arc.start, arc.length, arcCommand(arc));
        return;
    }

    double oldStartAngle = qAtan2(arc.startPoint.y() - arc.center.y(),
                                  arc.startPoint.x() - arc.center.x());
    double oldEndAngle = qAtan2(arc.endPoint.y() - arc.center.y(),
                                arc.endPoint.x() - arc.center.x());
    double newRadius = QLineF(arc.center, movedPoint).length();
    if (newRadius <= 0.0001) {
        emit statusMessage("Arc radius is too small.", true);
        rebuildOverlay();
        return;
    }

    double movedAngle = qAtan2(movedPoint.y() - arc.center.y(),
                              movedPoint.x() - arc.center.x());
    if (pointIndex == 1)
        oldStartAngle = movedAngle;
    else
        oldEndAngle = movedAngle;

    arc.startPoint = QPointF(arc.center.x() + newRadius * qCos(oldStartAngle),
                             arc.center.y() + newRadius * qSin(oldStartAngle));
    arc.endPoint = QPointF(arc.center.x() + newRadius * qCos(oldEndAngle),
                           arc.center.y() + newRadius * qSin(oldEndAngle));

    emit sourceCoordinateChanged(arc.start, arc.length, arcCommand(arc));
}

void PictureScene::drawForeground(QPainter *painter, const QRectF &rect)
{
    QGraphicsScene::drawForeground(painter, rect);
    if (gridEnabled && gridStep > 0 && pixelsPerCentimeter > 0) {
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

    if (arcPolarGridEnabled && activeTool == TOOL_ARC && !pathPoints.isEmpty()
            && gridStep > 0 && arcPolarAngleStep > 0 && pixelsPerCentimeter > 0) {
        QPointF centerTikz = pathPoints.first();
        QPointF centerScene = tikzToScene(centerTikz.x(), centerTikz.y());
        QPointF topLeft = sceneToTikz(rect.topLeft());
        QPointF topRight = sceneToTikz(rect.topRight());
        QPointF bottomLeft = sceneToTikz(rect.bottomLeft());
        QPointF bottomRight = sceneToTikz(rect.bottomRight());
        double maxRadius = qMax(QLineF(centerTikz, topLeft).length(),
                                qMax(QLineF(centerTikz, topRight).length(),
                                     qMax(QLineF(centerTikz, bottomLeft).length(),
                                          QLineF(centerTikz, bottomRight).length())));

        QPen polarPen(QColor(180, 70, 20, 95), 1, Qt::DashLine);
        polarPen.setCosmetic(true);
        QPen polarAxisPen(QColor(180, 70, 20, 145), 1.5);
        polarAxisPen.setCosmetic(true);

        painter->setPen(polarPen);
        for (double r = gridStep; r <= maxRadius + gridStep / 2; r += gridStep) {
            double rs = qAbs(r * tikzPictureScale) * pixelsPerCentimeter;
            painter->drawEllipse(centerScene, rs, rs);
        }

        for (double angle = 0; angle < 360.0; angle += arcPolarAngleStep) {
            double radians = qDegreesToRadians(angle);
            QPointF endTikz(centerTikz.x() + maxRadius * qCos(radians),
                            centerTikz.y() + maxRadius * qSin(radians));
            painter->setPen(qFuzzyIsNull(qSin(radians)) || qFuzzyIsNull(qCos(radians))
                            ? polarAxisPen
                            : polarPen);
            painter->drawLine(QLineF(centerScene, tikzToScene(endTikz.x(), endTikz.y())));
        }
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

void PictureScene::updateArcPreview(const QPointF &scenePos)
{
    if (activeTool != TOOL_ARC || pathPoints.isEmpty()) {
        if (arcPreview)
            arcPreview->hide();
        clearShapePreviewLines();
        return;
    }

    QPointF currentTikz = snappedArcPoint(sceneToTikz(scenePos));
    CoordinateHandle *handle = handleAt(scenePos);
    if (handle)
        currentTikz = QPointF(coordinates[handle->index()].x, coordinates[handle->index()].y);

    clearShapePreviewLines();

    QPen guidePen(QColor(180, 70, 20), 1.2, Qt::DashLine);
    guidePen.setCosmetic(true);

    QPointF centerTikz = pathPoints.first();
    QPointF centerScene = tikzToScene(centerTikz.x(), centerTikz.y());
    QPointF currentScene = tikzToScene(currentTikz.x(), currentTikz.y());

    QGraphicsLineItem *currentRadius = addLine(QLineF(centerScene, currentScene), guidePen);
    currentRadius->setZValue(4);
    shapePreviewLines.append(currentRadius);

    if (pathPoints.size() < 2) {
        if (arcPreview)
            arcPreview->hide();
        return;
    }

    QPointF startTikz = pathPoints.at(1);
    QPointF startScene = tikzToScene(startTikz.x(), startTikz.y());
    QGraphicsLineItem *startRadius = addLine(QLineF(centerScene, startScene), guidePen);
    startRadius->setZValue(4);
    shapePreviewLines.append(startRadius);

    double radius = QLineF(centerTikz, startTikz).length();
    if (radius <= 0.0001) {
        if (arcPreview)
            arcPreview->hide();
        return;
    }

    double startAngle = qRadiansToDegrees(qAtan2(startTikz.y() - centerTikz.y(),
                                                startTikz.x() - centerTikz.x()));
    double endAngle = qRadiansToDegrees(qAtan2(currentTikz.y() - centerTikz.y(),
                                              currentTikz.x() - centerTikz.x()));
    double span = endAngle - startAngle;
    while (span > 180.0)
        span -= 360.0;
    while (span <= -180.0)
        span += 360.0;

    double radiusScene = qAbs(radius * tikzPictureScale) * pixelsPerCentimeter;
    QRectF arcRect(centerScene.x() - radiusScene,
                   centerScene.y() - radiusScene,
                   2 * radiusScene,
                   2 * radiusScene);

    QPainterPath path(startScene);
    path.arcTo(arcRect, startAngle, span);
    arcPreview->setPath(path);
    arcPreview->show();
}

void PictureScene::addArcPoint(const QPointF &tikzPoint)
{
    QPointF snapped = pathPoints.isEmpty() ? snappedTikzPoint(tikzPoint) : snappedArcPoint(tikzPoint);
    pathPoints.append(snapped);
    addPathPreviewNode(snapped);

    if (pathPoints.size() == 1) {
        emit statusMessage("Arc/Pie center added " + modifiedCoordinate(snapped) + ". Click the arc start point.", false);
        update();
    } else if (pathPoints.size() == 2) {
        emit statusMessage("Arc/Pie start added " + modifiedCoordinate(snapped) + ". Click the end point; hold Ctrl for pie.", false);
    } else {
        finishArc(snapped, false);
    }
}

void PictureScene::finishArc(const QPointF &endPoint, bool makePie)
{
    if (pathPoints.size() < 2) {
        clearArcState();
        return;
    }

    QPointF center = pathPoints.first();
    QPointF start = pathPoints.at(1);
    QPointF end = snappedArcPoint(endPoint);
    double radius = QLineF(center, start).length();
    if (radius <= 0.0001) {
        emit statusMessage("Arc radius is too small.", true);
        clearArcState();
        return;
    }

    double startAngle = qRadiansToDegrees(qAtan2(start.y() - center.y(), start.x() - center.x()));
    double endAngle = qRadiansToDegrees(qAtan2(end.y() - center.y(), end.x() - center.x()));
    double span = endAngle - startAngle;
    while (span > 180.0)
        span -= 360.0;
    while (span <= -180.0)
        span += 360.0;
    endAngle = startAngle + span;

    QString startPiece = formatCoordinate(start.x(), start.y());
    QString centerPiece = formatCoordinate(center.x(), center.y());
    QString arc = QString(" arc (%1:%2:%3)")
            .arg(QString::number(startAngle, 'f', 2))
            .arg(QString::number(endAngle, 'f', 2))
            .arg(QString::number(radius, 'f', 2));

    QString command = "\\draw" + commandOptions(edgeStyle) + " ";
    if (makePie)
        command += centerPiece + " -- " + startPiece + arc + " -- cycle;";
    else
        command += startPiece + arc + ";";

    emit tikzCommandRequested(command);
    clearArcState();
}

void PictureScene::clearArcState()
{
    pathPoints.clear();
    if (arcPreview)
        arcPreview->hide();
    clearShapePreviewLines();
    clearToolPreview();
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
    QRectF normalized = rect.normalized();
    for (int i = 0; i < handles.size(); ++i) {
        if (!handles[i] || !handles[i]->isVisible())
            continue;

        bool nowSelected = handles[i]->sceneBoundingRect().intersects(normalized);
        bool shouldBeSelected = nowSelected;
        if (additive)
            shouldBeSelected = nowSelected ? !selectedHandlesBak.contains(i) : selectedHandlesBak.contains(i);

        if (shouldBeSelected)
            selectedHandles.insert(i);
        else
            selectedHandles.remove(i);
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
    if (activeTool == TOOL_NODE
            || activeTool == TOOL_PATH
            || activeTool == TOOL_SMOOTH
            || activeTool == TOOL_BEZIER
            || activeTool == TOOL_RECTANGLE
            || activeTool == TOOL_ELLIPSE
            || activeTool == TOOL_ARC
            || activeTool == TOOL_ARC_EDIT
            || activeTool == TOOL_GRID) {
        cursor = Qt::CrossCursor;
    } else if (activeTool == TOOL_EDGE) {
        cursor = Qt::UpArrowCursor;
    }

    for (QGraphicsView *view : views())
        view->viewport()->setCursor(cursor);
    for (CoordinateHandle *handle : handles)
        handle->unsetCursor();
    for (CoordinateHandle *handle : arcHandles)
        handle->unsetCursor();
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
        if (handle && handle->index() < ArcHandleBase)
            return handle;
    }

    CoordinateHandle *nearestHandle = 0;
    qreal nearestDistance = CoordinateHandleRadius;
    QGraphicsView *view = views().isEmpty() ? 0 : views().first();
    QPointF cursorPixel = view ? QPointF(view->mapFromScene(scenePos)) : scenePos;
    for (CoordinateHandle *handle : handles) {
        if (!handle || !handle->isVisible())
            continue;
        QPointF handlePixel = view ? QPointF(view->mapFromScene(handle->scenePos())) : handle->scenePos();
        qreal distance = QLineF(cursorPixel, handlePixel).length();
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            nearestHandle = handle;
        }
    }

    return nearestHandle;
}

CoordinateHandle *PictureScene::arcHandleAt(const QPointF &scenePos) const
{
    int arcIndex = -1;
    int pointIndex = -1;
    for (QGraphicsItem *item : items(scenePos)) {
        CoordinateHandle *handle = dynamic_cast<CoordinateHandle*>(item);
        if (handle && decodeArcHandleIndex(handle->index(), arcIndex, pointIndex))
            return handle;
    }

    CoordinateHandle *nearestHandle = 0;
    qreal nearestDistance = CoordinateHandleRadius;
    QGraphicsView *view = views().isEmpty() ? 0 : views().first();
    QPointF cursorPixel = view ? QPointF(view->mapFromScene(scenePos)) : scenePos;
    for (CoordinateHandle *handle : arcHandles) {
        if (!handle || !handle->isVisible())
            continue;
        if (!decodeArcHandleIndex(handle->index(), arcIndex, pointIndex))
            continue;
        QPointF handlePixel = view ? QPointF(view->mapFromScene(handle->scenePos())) : handle->scenePos();
        qreal distance = QLineF(cursorPixel, handlePixel).length();
        if (distance <= nearestDistance) {
            nearestDistance = distance;
            nearestHandle = handle;
        }
    }

    return nearestHandle;
}

bool PictureScene::anyHandleAt(const QPointF &scenePos) const
{
    return handleAt(scenePos) || arcHandleAt(scenePos);
}

void PictureScene::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    toolPressOrigin = event->scenePos();

    if ((activeTool == TOOL_MOVE || activeTool == TOOL_ARC_EDIT) && arcHandleAt(event->scenePos())) {
        QGraphicsScene::mousePressEvent(event);
        return;
    }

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

    CoordinateHandle *handleUnderCursor = handleAt(event->scenePos());
    if (event->button() == Qt::LeftButton && handleUnderCursor) {
        QGraphicsScene::mousePressEvent(event);
        return;
    }

    if (event->button() == Qt::LeftButton && !handleUnderCursor) {
        if (!(event->modifiers() & Qt::ControlModifier)) {
            selectedHandles.clear();
            syncHandleSelection();
        }
        selectedHandlesBak = selectedHandles;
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
    if (!event->buttons()) {
        Qt::CursorShape cursor = Qt::ArrowCursor;
        if (activeTool == TOOL_MOVE && handleAt(event->scenePos()))
            cursor = Qt::OpenHandCursor;
        else if (activeTool == TOOL_ARC_EDIT && arcHandleAt(event->scenePos()))
            cursor = Qt::OpenHandCursor;
        else if (activeTool == TOOL_NODE
                 || activeTool == TOOL_PATH
                 || activeTool == TOOL_SMOOTH
                 || activeTool == TOOL_BEZIER
                 || activeTool == TOOL_RECTANGLE
                 || activeTool == TOOL_ELLIPSE
                 || activeTool == TOOL_ARC
                 || activeTool == TOOL_ARC_EDIT
                 || activeTool == TOOL_GRID)
            cursor = Qt::CrossCursor;
        else if (activeTool == TOOL_EDGE)
            cursor = Qt::UpArrowCursor;

        for (QGraphicsView *view : views())
            view->viewport()->setCursor(cursor);
    }

    if (activeTool == TOOL_ARC_EDIT) {
        QGraphicsScene::mouseMoveEvent(event);
        return;
    }

    if (activeTool == TOOL_PATH || activeTool == TOOL_SMOOTH || activeTool == TOOL_BEZIER) {
        updatePathRubberLine(event->scenePos());
        event->accept();
        return;
    }

    if (activeTool == TOOL_ARC) {
        updateArcPreview(event->scenePos());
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
        selectHandlesInRect(selectionRect->rect(), event->modifiers() & Qt::ControlModifier);
        event->accept();
        return;
    }

    QGraphicsScene::mouseMoveEvent(event);
}

void PictureScene::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    if (activeTool == TOOL_ARC_EDIT) {
        QGraphicsScene::mouseReleaseEvent(event);
        return;
    }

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

        if (event->button() == Qt::RightButton && activeTool == TOOL_ARC) {
            clearArcState();
            emit statusMessage("Arc/Pie cancelled.", false);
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
            if (handle && (activeTool == TOOL_EDGE
                           || activeTool == TOOL_PATH
                           || activeTool == TOOL_SMOOTH
                           || activeTool == TOOL_BEZIER
                           || activeTool == TOOL_ARC)) {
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
            } else if (activeTool == TOOL_ARC) {
                if (pathPoints.size() >= 2)
                    finishArc(tikzPoint, event->modifiers() & Qt::ControlModifier);
                else
                    addArcPoint(tikzPoint);
            }
        }

        event->accept();
        return;
    }

    if (selectingByArea && event->button() == Qt::LeftButton) {
        selectingByArea = false;
        selectionRect->hide();
        event->accept();
        return;
    }

    QGraphicsScene::mouseReleaseEvent(event);
}

void PictureScene::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
    int arcPoint = arcPointAt(event->scenePos());
    if (event->button() == Qt::LeftButton && arcPoint >= 0) {
        arcEditHandlesVisible = true;
        rebuildOverlay();
        emit statusMessage("Arc edit handles shown. Drag an arc point to update radius and angle.", false);
        event->accept();
        return;
    }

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

    if (activeTool == TOOL_ARC && event->button() == Qt::LeftButton) {
        if (pathPoints.size() >= 2) {
            QPointF tikzPoint = snappedTikzPoint(sceneToTikz(event->scenePos()));
            finishArc(tikzPoint, event->modifiers() & Qt::ControlModifier);
            emit defaultToolRequested();
        }
        event->accept();
        return;
    }

    QGraphicsScene::mouseDoubleClickEvent(event);
}

void PictureScene::handleMoved(int index, QPointF scenePos)
{
    if (index == ignoredDragHandle)
        return;

    int arcIndex = -1;
    int pointIndex = -1;
    if (decodeArcHandleIndex(index, arcIndex, pointIndex)) {
        QPointF tikzPoint = snappedTikzPoint(sceneToTikz(scenePos));
        QPointF scenePoint = tikzToScene(tikzPoint.x(), tikzPoint.y());
        for (CoordinateHandle *handle : arcHandles) {
            if (handle->index() == index) {
                handle->setPos(scenePoint);
                handle->setToolTip(formatCoordinate(tikzPoint.x(), tikzPoint.y()));
                break;
            }
        }
        return;
    }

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
    if (index == ignoredDragHandle) {
        ignoredDragHandle = -1;
        return;
    }

    int arcIndex = -1;
    int pointIndex = -1;
    if (decodeArcHandleIndex(index, arcIndex, pointIndex)) {
        finishArcHandleDrag(index, scenePos);
        return;
    }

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
        replacements.append(replacementForCoordinate(coordinates[selectedIndex], shifted));
    }

    if (starts.size() == 1) {
        emit sourceCoordinateChanged(starts.first(), lengths.first(), replacements.first());
    } else if (!starts.isEmpty()) {
        emit sourceCoordinatesChanged(starts, lengths, replacements);
    }
}

void PictureScene::handlePressed(int index, Qt::KeyboardModifiers modifiers)
{
    int arcIndex = -1;
    int pointIndex = -1;
    if (decodeArcHandleIndex(index, arcIndex, pointIndex))
        return;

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

    if (activeTool == TOOL_ARC) {
        QPointF point(coordinates[index].x, coordinates[index].y);
        if (pathPoints.size() >= 2)
            finishArc(point, modifiers & Qt::ControlModifier);
        else
            addArcPoint(point);
        emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
        return;
    }

    if (activeTool != TOOL_MOVE)
        return;

    if (modifiers & Qt::ControlModifier) {
        bool wasSelected = selectedHandles.contains(index);
        toggleHandle(index);
        if (wasSelected)
            ignoredDragHandle = index;
    } else if (!selectedHandles.contains(index)) {
        selectHandle(index, true);
    }

    emit sourceCoordinateSelected(coordinates[index].start, coordinates[index].length);
}
