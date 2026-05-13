
#include <QtWidgets>
#include <algorithm>

#include "mycodeeditor.h"

MyCodeEditor::MyCodeEditor(QWidget *parent) : QPlainTextEdit(parent)
{
    lineNumberArea = new LineNumberArea(this);
    QFont codeFont;
    codeFont.setStyleHint(QFont::Monospace);
    codeFont.setFamily("Monospace");
    codeFont.setFixedPitch(true);
    setFont(codeFont);
    normalCursorWidth = cursorWidth();

    connect(this, SIGNAL(blockCountChanged(int)), this, SLOT(updateLineNumberAreaWidth(int)));
    connect(this, SIGNAL(updateRequest(QRect,int)), this, SLOT(updateLineNumberArea(QRect,int)));
    connect(this, SIGNAL(cursorPositionChanged()), this, SLOT(highlightCurrentLine()));
    connect(this, SIGNAL(textChanged()), this, SLOT(updateEditorHighlights()));

    secondaryCaretBlinkTimer = new QTimer(this);
    secondaryCaretBlinkTimer->setInterval(530);
    connect(secondaryCaretBlinkTimer, &QTimer::timeout, this, [this]() {
        secondaryCaretsVisible = !secondaryCaretsVisible;
        viewport()->update();
    });
    secondaryCaretBlinkTimer->start();

    updateLineNumberAreaWidth(0);
    highlightCurrentLine();

    highlighter = new TexHighlighter(this->document());
}

void MyCodeEditor::updateLineNumberAreaWidth(int)
{
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

int MyCodeEditor::lineNumberAreaWidth()
{
    int digits = 1;
    int max = qMax(1, blockCount());
    while (max >= 10) {
        max /= 10;
        ++digits;
    }

    int space = 3 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;

    return space;
}


void MyCodeEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy)
        lineNumberArea->scroll(0, dy);
    else
        lineNumberArea->update(0, rect.y(), lineNumberArea->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateLineNumberAreaWidth(0);
}

void MyCodeEditor::resizeEvent(QResizeEvent *e)
{
    QPlainTextEdit::resizeEvent(e);

    QRect cr = contentsRect();
    lineNumberArea->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
}

void MyCodeEditor::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Undo) || event->matches(QKeySequence::Redo)) {
        clearSecondaryCursors();
        QPlainTextEdit::keyPressEvent(event);
        syncNativeCursorVisibility();
        updateEditorHighlights();
        event->accept();
        return;
    }

    if (event->matches(QKeySequence::Copy)) {
        copyLineAware();
        event->accept();
        return;
    }

    if (event->matches(QKeySequence::Cut)) {
        cutLineAware();
        event->accept();
        return;
    }

    if (event->matches(QKeySequence::Paste)) {
        paste();
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_D && (event->modifiers() & Qt::ControlModifier)) {
        addNextOccurrenceCursor();
        event->accept();
        return;
    }

    if ((event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)
            && (event->modifiers() & Qt::AltModifier)
            && !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
        bool down = event->key() == Qt::Key_Down;
        if (event->modifiers() & Qt::ShiftModifier) {
            if (addVerticalSecondaryCursor(down)) {
                event->accept();
                return;
            }
        } else if (moveCurrentLineBlock(down)) {
            event->accept();
            return;
        }
    }

    if (hasMultiCursorState()) {
        if (event->key() == Qt::Key_Escape) {
            clearSecondaryCursors();
            event->accept();
            return;
        }

        if (event->key() == Qt::Key_Backspace) {
            applyBackspaceToCursors();
            event->accept();
            return;
        }

        if (event->key() == Qt::Key_Delete) {
            applyDeleteToCursors();
            event->accept();
            return;
        }

        if (handleMultiCursorNavigation(event)) {
            event->accept();
            return;
        }

        if (!event->text().isEmpty()
                && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            applyTextToCursors(event->text());
            event->accept();
            return;
        }
    }

    if (event->matches(QKeySequence::InsertParagraphSeparator)
            || event->key() == Qt::Key_Return
            || event->key() == Qt::Key_Enter) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }

    if (multiLineEditEnabled && hasMultiBlockSelection()) {
        if (event->key() == Qt::Key_Backspace) {
            backspaceInSelectedBlocks();
            event->accept();
            return;
        }

        if (!event->text().isEmpty()
                && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
            insertTextInSelectedBlocks(event->text());
            event->accept();
            return;
        }
    }

    QPlainTextEdit::keyPressEvent(event);
}

void MyCodeEditor::copyLineAware()
{
    if (hasMultiCursorState()) {
        copyMultiCursorAware();
        return;
    }

    if (textCursor().hasSelection()) {
        copy();
        return;
    }

    QApplication::clipboard()->setText(currentLineForClipboard());
}

void MyCodeEditor::cutLineAware()
{
    if (hasMultiCursorState()) {
        cutMultiCursorAware();
        return;
    }

    if (textCursor().hasSelection()) {
        cut();
        return;
    }

    QApplication::clipboard()->setText(currentLineForClipboard());
    removeCurrentLine();
}

void MyCodeEditor::paste()
{
    QString text = QApplication::clipboard()->text();
    if (text.isEmpty())
        return;

    QString normalized = text;
    normalized.replace("\r\n", "\n");
    normalized.replace('\r', '\n');

    QStringList lines = normalized.split('\n');
    if (normalized.endsWith('\n'))
        lines.removeLast();

    if (hasMultiCursorState()) {
        QVector<QTextCursor> cursors = allEditCursors();
        bool distributeLines = lines.size() == cursors.size();

        if (distributeLines) {
            QVector<QString> texts;
            for (const QString &line : lines)
                texts.append(line);
            applyTextsToCursors(texts);
        } else {
            applyTextToCursors(text);
        }
        return;
    }

    if (multiLineEditEnabled && hasMultiBlockSelection()) {
        QVector<QString> texts;
        for (const QString &line : lines)
            texts.append(line);
        if (insertTextsInSelectedBlocks(texts))
            return;
    }

    QPlainTextEdit::paste();
}

void MyCodeEditor::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier)) {
        QTextCursor cursor = cursorForPosition(event->pos());
        cursor.clearSelection();
        addSecondaryCursor(cursor);
        event->accept();
        return;
    }

    if (!(event->modifiers() & Qt::ControlModifier))
        clearSecondaryCursors();

    QPlainTextEdit::mousePressEvent(event);
}

void MyCodeEditor::paintEvent(QPaintEvent *event)
{
    QPlainTextEdit::paintEvent(event);
    drawSecondaryCarets();
}

void MyCodeEditor::toggleCommentSelection()
{
    if (hasMultiCursorState()) {
        QVector<QTextCursor> cursors = allEditCursors();
        QSet<int> blockNumbers;
        for (const QTextCursor &cursor : cursors) {
            int start = qMin(cursor.selectionStart(), cursor.selectionEnd());
            int end = qMax(cursor.selectionStart(), cursor.selectionEnd());
            QTextBlock startBlock = document()->findBlock(start);
            QTextBlock endBlock = document()->findBlock(end);
            if (end > start && endBlock.position() == end)
                endBlock = endBlock.previous();
            if (!startBlock.isValid() || !endBlock.isValid())
                continue;

            for (QTextBlock block = startBlock; block.isValid() && block.blockNumber() <= endBlock.blockNumber(); block = block.next()) {
                blockNumbers.insert(block.blockNumber());
                if (block == endBlock)
                    break;
            }
        }

        if (blockNumbers.isEmpty())
            return;

        bool uncomment = true;
        for (int blockNumber : blockNumbers) {
            QTextBlock block = document()->findBlockByNumber(blockNumber);
            QString text = block.text();
            int firstNonSpace = 0;
            while (firstNonSpace < text.length() && text[firstNonSpace].isSpace())
                ++firstNonSpace;
            if (firstNonSpace >= text.length())
                continue;
            if (text[firstNonSpace] != '%') {
                uncomment = false;
                break;
            }
        }

        QVector<int> orderedBlocks = blockNumbers.values().toVector();
        std::sort(orderedBlocks.begin(), orderedBlocks.end(), [](int left, int right) {
            return left > right;
        });

        QTextCursor editCursor(document());
        editCursor.beginEditBlock();
        for (int blockNumber : orderedBlocks) {
            QTextBlock block = document()->findBlockByNumber(blockNumber);
            if (!block.isValid())
                continue;
            QString text = block.text();
            int firstNonSpace = 0;
            while (firstNonSpace < text.length() && text[firstNonSpace].isSpace())
                ++firstNonSpace;

            editCursor.setPosition(block.position() + firstNonSpace);
            if (uncomment) {
                if (firstNonSpace < text.length() && text[firstNonSpace] == '%') {
                    editCursor.deleteChar();
                    if (editCursor.document()->characterAt(editCursor.position()) == QLatin1Char(' '))
                        editCursor.deleteChar();
                }
            } else {
                editCursor.insertText("% ");
            }
        }
        editCursor.endEditBlock();
        clearSecondaryCursors();
        return;
    }

    QTextCursor cursor = textCursor();
    int start = qMin(cursor.selectionStart(), cursor.selectionEnd());
    int end = qMax(cursor.selectionStart(), cursor.selectionEnd());

    QTextBlock startBlock = document()->findBlock(start);
    QTextBlock endBlock = document()->findBlock(end);
    if (end > start && endBlock.position() == end)
        endBlock = endBlock.previous();

    bool uncomment = true;
    for (QTextBlock block = startBlock; block.isValid() && block.blockNumber() <= endBlock.blockNumber(); block = block.next()) {
        QString text = block.text();
        int firstNonSpace = 0;
        while (firstNonSpace < text.length() && text[firstNonSpace].isSpace())
            ++firstNonSpace;
        if (firstNonSpace >= text.length())
            continue;
        if (text[firstNonSpace] != '%') {
            uncomment = false;
            break;
        }
    }

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (QTextBlock block = endBlock; block.isValid() && block.blockNumber() >= startBlock.blockNumber(); block = block.previous()) {
        QString text = block.text();
        int firstNonSpace = 0;
        while (firstNonSpace < text.length() && text[firstNonSpace].isSpace())
            ++firstNonSpace;

        editCursor.setPosition(block.position() + firstNonSpace);
        if (uncomment) {
            if (firstNonSpace < text.length() && text[firstNonSpace] == '%') {
                editCursor.deleteChar();
                if (editCursor.document()->characterAt(editCursor.position()) == QLatin1Char(' '))
                    editCursor.deleteChar();
            }
        } else {
            editCursor.insertText("% ");
        }

        if (block == startBlock)
            break;
    }
    editCursor.endEditBlock();
}

void MyCodeEditor::setMultiLineEditEnabled(bool enabled)
{
    multiLineEditEnabled = enabled;
}

QString MyCodeEditor::currentLineForClipboard() const
{
    QTextBlock block = textCursor().block();
    QString text = block.text();
    if (block.next().isValid())
        text += "\n";
    return text;
}

void MyCodeEditor::removeCurrentLine()
{
    QTextBlock block = textCursor().block();
    if (!block.isValid())
        return;

    QTextCursor cursor(document());
    int start = block.position();
    int end = start + block.text().length();
    if (block.next().isValid())
        ++end;
    else if (block.previous().isValid())
        start = block.previous().position() + block.previous().text().length();

    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
    setTextCursor(cursor);
}

void MyCodeEditor::copyMultiCursorAware()
{
    QVector<QTextCursor> cursors = allEditCursors();
    std::sort(cursors.begin(), cursors.end(), [](const QTextCursor &left, const QTextCursor &right) {
        return left.selectionStart() < right.selectionStart();
    });

    bool hasSelection = false;
    for (const QTextCursor &cursor : cursors)
        hasSelection = hasSelection || cursor.hasSelection();

    QStringList parts;
    for (const QTextCursor &cursor : cursors) {
        QString text = hasSelection
                ? cursor.selectedText()
                : cursorLineForClipboard(cursor);
        text.replace(QChar::ParagraphSeparator, '\n');
        parts << text;
    }

    QApplication::clipboard()->setText(parts.join("\n"));
}

void MyCodeEditor::cutMultiCursorAware()
{
    copyMultiCursorAware();

    QVector<QTextCursor> cursors = allEditCursors();
    std::sort(cursors.begin(), cursors.end(), [](const QTextCursor &left, const QTextCursor &right) {
        return left.selectionStart() > right.selectionStart();
    });

    bool hasSelection = false;
    for (const QTextCursor &cursor : cursors)
        hasSelection = hasSelection || cursor.hasSelection();

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();

    if (hasSelection) {
        for (QTextCursor cursor : cursors) {
            if (cursor.hasSelection())
                cursor.removeSelectedText();
        }
    } else {
        QSet<int> removedBlocks;
        for (QTextCursor cursor : cursors) {
            int blockNumber = cursor.blockNumber();
            if (removedBlocks.contains(blockNumber))
                continue;
            removedBlocks.insert(blockNumber);
            removeCursorLine(cursor);
        }
    }

    editCursor.endEditBlock();
    clearSecondaryCursors();
}

QString MyCodeEditor::cursorLineForClipboard(const QTextCursor &cursor) const
{
    QTextBlock block = cursor.block();
    QString text = block.text();
    if (block.next().isValid())
        text += "\n";
    return text;
}

void MyCodeEditor::removeCursorLine(QTextCursor &cursor)
{
    QTextBlock block = cursor.block();
    if (!block.isValid())
        return;

    int start = block.position();
    int end = start + block.text().length();
    if (block.next().isValid())
        ++end;
    else if (block.previous().isValid())
        start = block.previous().position() + block.previous().text().length();

    cursor.setPosition(start);
    cursor.setPosition(end, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
}

void MyCodeEditor::setSearchText(const QString &text)
{
    searchText = text;
    updateEditorHighlights();
}

void MyCodeEditor::clearSearch()
{
    searchText.clear();
    updateEditorHighlights();
}

bool MyCodeEditor::findNextSearchMatch()
{
    if (searchText.isEmpty())
        return false;

    QTextCursor found = document()->find(searchText, textCursor());
    if (found.isNull()) {
        QTextCursor start(document());
        start.movePosition(QTextCursor::Start);
        found = document()->find(searchText, start);
    }

    if (found.isNull())
        return false;

    setTextCursor(found);
    ensureCursorVisible();
    return true;
}

bool MyCodeEditor::findPreviousSearchMatch()
{
    if (searchText.isEmpty())
        return false;

    QTextCursor found = document()->find(searchText, textCursor(), QTextDocument::FindBackward);
    if (found.isNull()) {
        QTextCursor end(document());
        end.movePosition(QTextCursor::End);
        found = document()->find(searchText, end, QTextDocument::FindBackward);
    }

    if (found.isNull())
        return false;

    setTextCursor(found);
    ensureCursorVisible();
    return true;
}

void MyCodeEditor::highlightCurrentLine()
{
    updateEditorHighlights();
}

void MyCodeEditor::updateEditorHighlights()
{
    QList<QTextEdit::ExtraSelection> extraSelections;

    if (!isReadOnly()) {
        QTextEdit::ExtraSelection selection;

        QColor lineColor = QColor(Qt::yellow).lighter(160);

        selection.format.setBackground(lineColor);
        selection.format.setProperty(QTextFormat::FullWidthSelection, true);
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        extraSelections.append(selection);
    }

    updateSearchMatches(extraSelections);
    updateMultiCursorSelections(extraSelections);
    updateBracketMatches(extraSelections);

    setExtraSelections(extraSelections);
    lineNumberArea->update();
    viewport()->update();
}

void MyCodeEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    QPainter painter(lineNumberArea);
    painter.fillRect(event->rect(), QColor(238, 240, 244));


    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = (int) blockBoundingGeometry(block).translated(contentOffset()).top();
    int bottom = top + (int) blockBoundingRect(block).height();

    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            QString number = QString::number(blockNumber + 1);
            painter.setPen(textCursor().blockNumber() == blockNumber
                           ? QColor(35, 65, 120)
                           : QColor(110, 115, 125));
            painter.drawText(0, top, lineNumberArea->width() - 4, fontMetrics().height(),
                             Qt::AlignRight, number);
        }

        block = block.next();
        top = bottom;
        bottom = top + (int) blockBoundingRect(block).height();
        ++blockNumber;
    }
}

bool MyCodeEditor::hasMultiBlockSelection() const
{
    QTextCursor cursor = textCursor();
    if (!cursor.hasSelection())
        return false;

    QTextBlock startBlock = document()->findBlock(cursor.selectionStart());
    QTextBlock endBlock = document()->findBlock(cursor.selectionEnd());
    return startBlock.isValid() && endBlock.isValid() && startBlock.blockNumber() != endBlock.blockNumber();
}

void MyCodeEditor::insertTextInSelectedBlocks(const QString &text)
{
    QTextCursor cursor = textCursor();
    int start = qMin(cursor.selectionStart(), cursor.selectionEnd());
    int end = qMax(cursor.selectionStart(), cursor.selectionEnd());
    int column = cursor.positionInBlock();

    QTextBlock startBlock = document()->findBlock(start);
    QTextBlock endBlock = document()->findBlock(end);
    if (endBlock.position() == end)
        endBlock = endBlock.previous();

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (QTextBlock block = endBlock; block.isValid() && block.blockNumber() >= startBlock.blockNumber(); block = block.previous()) {
        int insertColumn = qMin(column, block.length() - 1);
        editCursor.setPosition(block.position() + insertColumn);
        editCursor.insertText(text);

        if (block == startBlock)
            break;
    }
    editCursor.endEditBlock();
}

bool MyCodeEditor::insertTextsInSelectedBlocks(const QVector<QString> &texts)
{
    QTextCursor cursor = textCursor();
    int start = qMin(cursor.selectionStart(), cursor.selectionEnd());
    int end = qMax(cursor.selectionStart(), cursor.selectionEnd());
    int column = cursor.positionInBlock();

    QTextBlock startBlock = document()->findBlock(start);
    QTextBlock endBlock = document()->findBlock(end);
    if (endBlock.position() == end)
        endBlock = endBlock.previous();
    if (!startBlock.isValid() || !endBlock.isValid())
        return false;

    QVector<int> blockNumbers;
    for (QTextBlock block = startBlock; block.isValid() && block.blockNumber() <= endBlock.blockNumber(); block = block.next()) {
        blockNumbers.append(block.blockNumber());
        if (block == endBlock)
            break;
    }

    if (texts.size() != blockNumbers.size())
        return false;

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (int i = blockNumbers.size() - 1; i >= 0; --i) {
        QTextBlock block = document()->findBlockByNumber(blockNumbers[i]);
        if (!block.isValid())
            continue;
        int insertColumn = qMin(column, block.length() - 1);
        editCursor.setPosition(block.position() + insertColumn);
        editCursor.insertText(texts[i]);
    }
    editCursor.endEditBlock();
    return true;
}

void MyCodeEditor::backspaceInSelectedBlocks()
{
    QTextCursor cursor = textCursor();
    int start = qMin(cursor.selectionStart(), cursor.selectionEnd());
    int end = qMax(cursor.selectionStart(), cursor.selectionEnd());
    int column = cursor.positionInBlock();
    if (column <= 0)
        return;

    QTextBlock startBlock = document()->findBlock(start);
    QTextBlock endBlock = document()->findBlock(end);
    if (endBlock.position() == end)
        endBlock = endBlock.previous();

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (QTextBlock block = endBlock; block.isValid() && block.blockNumber() >= startBlock.blockNumber(); block = block.previous()) {
        if (block.length() - 1 >= column) {
            editCursor.setPosition(block.position() + column - 1);
            editCursor.deleteChar();
        }

        if (block == startBlock)
            break;
    }
    editCursor.endEditBlock();
}

bool MyCodeEditor::moveCurrentLineBlock(bool down)
{
    QTextCursor cursor = textCursor();
    int selectionStart = cursor.selectionStart();
    int selectionEnd = cursor.selectionEnd();
    bool hadSelection = cursor.hasSelection();

    QTextBlock startBlock = document()->findBlock(selectionStart);
    QTextBlock endBlock = document()->findBlock(selectionEnd);
    if (!startBlock.isValid() || !endBlock.isValid())
        return false;
    if (hadSelection && endBlock.position() == selectionEnd)
        endBlock = endBlock.previous();
    if (!endBlock.isValid())
        return false;

    QTextBlock neighbor = down ? endBlock.next() : startBlock.previous();
    if (!neighbor.isValid())
        return false;

    int blockStart = startBlock.position();
    int blockEnd = endBlock.next().isValid()
            ? endBlock.next().position()
            : document()->characterCount() - 1;
    QString blockText = document()->toPlainText().mid(blockStart, blockEnd - blockStart);

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();

    int newBlockStart = blockStart;
    if (down) {
        int neighborStart = blockEnd;
        int neighborEnd = neighbor.next().isValid()
                ? neighbor.next().position()
                : document()->characterCount() - 1;
        QString neighborText = document()->toPlainText().mid(neighborStart, neighborEnd - neighborStart);

        editCursor.setPosition(blockStart);
        editCursor.setPosition(neighborEnd, QTextCursor::KeepAnchor);
        editCursor.insertText(neighborText + blockText);
        newBlockStart = blockStart + neighborText.length();
    } else {
        int neighborStart = neighbor.position();
        QString neighborText = document()->toPlainText().mid(neighborStart, blockStart - neighborStart);

        editCursor.setPosition(neighborStart);
        editCursor.setPosition(blockEnd, QTextCursor::KeepAnchor);
        editCursor.insertText(blockText + neighborText);
        newBlockStart = neighborStart;
    }

    editCursor.endEditBlock();

    QTextCursor restored(document());
    int newStart = newBlockStart + (selectionStart - blockStart);
    int newEnd = newBlockStart + (selectionEnd - blockStart);
    restored.setPosition(newStart);
    if (hadSelection)
        restored.setPosition(newEnd, QTextCursor::KeepAnchor);
    setTextCursor(restored);
    ensureCursorVisible();
    updateEditorHighlights();
    return true;
}

bool MyCodeEditor::addVerticalSecondaryCursor(bool down)
{
    QVector<QTextCursor> cursors = allEditCursors();
    QTextCursor base = textCursor();
    for (const QTextCursor &cursor : cursors) {
        if ((down && cursor.blockNumber() > base.blockNumber())
                || (!down && cursor.blockNumber() < base.blockNumber()))
            base = cursor;
    }

    QTextBlock targetBlock = down ? base.block().next() : base.block().previous();
    if (!targetBlock.isValid())
        return false;

    addSecondaryCursor(cursorAtBlockColumn(targetBlock, base.positionInBlock()));
    return true;
}

QTextCursor MyCodeEditor::cursorAtBlockColumn(const QTextBlock &block, int column) const
{
    QTextCursor cursor(document());
    int clampedColumn = qBound(0, column, block.length() - 1);
    cursor.setPosition(block.position() + clampedColumn);
    return cursor;
}

void MyCodeEditor::addSecondaryCursor(const QTextCursor &cursor)
{
    for (const QTextCursor &existing : secondaryCursors) {
        if (cursorHasSameRange(existing, cursor))
            return;
    }

    if (!cursorHasSameRange(textCursor(), cursor))
        secondaryCursors.append(cursor);

    secondaryCaretsVisible = true;
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

void MyCodeEditor::addNextOccurrenceCursor()
{
    QTextCursor primary = textCursor();
    if (!primary.hasSelection()) {
        primary = cursorForWordUnderPrimaryCursor();
        if (!primary.hasSelection())
            return;
        setTextCursor(primary);
    }

    QString needle = primary.selectedText();
    if (needle.isEmpty())
        return;

    QTextCursor start = primary;
    for (const QTextCursor &cursor : secondaryCursors) {
        if (cursor.selectionEnd() > start.selectionEnd())
            start = cursor;
    }
    start.setPosition(start.selectionEnd());

    QTextCursor searchCursor = start;
    bool wrapped = false;
    while (true) {
        QTextCursor found = document()->find(needle, searchCursor);
        if (found.isNull()) {
            if (wrapped)
                return;
            wrapped = true;
            searchCursor = QTextCursor(document());
            searchCursor.movePosition(QTextCursor::Start);
            continue;
        }

        bool exists = cursorHasSameRange(primary, found);
        for (const QTextCursor &cursor : secondaryCursors)
            exists = exists || cursorHasSameRange(cursor, found);

        if (!exists) {
            addSecondaryCursor(found);
            return;
        }

        searchCursor = found;
        searchCursor.setPosition(found.selectionEnd());
    }
}

void MyCodeEditor::clearSecondaryCursors()
{
    if (secondaryCursors.isEmpty())
        return;

    secondaryCursors.clear();
    secondaryCaretsVisible = true;
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

bool MyCodeEditor::hasMultiCursorState() const
{
    return !secondaryCursors.isEmpty();
}

void MyCodeEditor::applyTextToCursors(const QString &text)
{
    QVector<QTextCursor> cursors = allEditCursors();
    QVector<int> order;
    for (int i = 0; i < cursors.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        return cursors[left].selectionStart() > cursors[right].selectionStart();
    });

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (int index : order)
        cursors[index].insertText(text);
    editCursor.endEditBlock();

    secondaryCursors.clear();
    for (int i = 1; i < cursors.size(); ++i)
        secondaryCursors.append(cursors[i]);

    if (!cursors.isEmpty())
        setTextCursor(cursors.first());
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

void MyCodeEditor::applyTextsToCursors(const QVector<QString> &texts)
{
    QVector<QTextCursor> cursors = allEditCursors();
    if (texts.size() != cursors.size())
        return;

    QVector<int> textOrder;
    for (int i = 0; i < cursors.size(); ++i)
        textOrder.append(i);
    std::sort(textOrder.begin(), textOrder.end(), [&](int left, int right) {
        return cursors[left].selectionStart() < cursors[right].selectionStart();
    });

    QVector<QString> textForCursor(cursors.size());
    for (int i = 0; i < textOrder.size(); ++i)
        textForCursor[textOrder[i]] = texts[i];

    QVector<int> order;
    for (int i = 0; i < cursors.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        return cursors[left].selectionStart() > cursors[right].selectionStart();
    });

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (int index : order)
        cursors[index].insertText(textForCursor[index]);
    editCursor.endEditBlock();

    secondaryCursors.clear();
    for (int i = 1; i < cursors.size(); ++i)
        secondaryCursors.append(cursors[i]);

    if (!cursors.isEmpty())
        setTextCursor(cursors.first());
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

void MyCodeEditor::applyBackspaceToCursors()
{
    QVector<QTextCursor> cursors = allEditCursors();
    QVector<int> order;
    for (int i = 0; i < cursors.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        return cursors[left].selectionStart() > cursors[right].selectionStart();
    });

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (int index : order) {
        QTextCursor &cursor = cursors[index];
        if (cursor.hasSelection()) {
            cursor.removeSelectedText();
        } else if (cursor.position() > 0) {
            cursor.deletePreviousChar();
        }
    }
    editCursor.endEditBlock();

    secondaryCursors.clear();
    for (int i = 1; i < cursors.size(); ++i)
        secondaryCursors.append(cursors[i]);

    if (!cursors.isEmpty())
        setTextCursor(cursors.first());
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

void MyCodeEditor::applyDeleteToCursors()
{
    QVector<QTextCursor> cursors = allEditCursors();
    QVector<int> order;
    for (int i = 0; i < cursors.size(); ++i)
        order.append(i);
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        return cursors[left].selectionStart() > cursors[right].selectionStart();
    });

    QTextCursor editCursor(document());
    editCursor.beginEditBlock();
    for (int index : order) {
        QTextCursor &cursor = cursors[index];
        if (cursor.hasSelection())
            cursor.removeSelectedText();
        else
            cursor.deleteChar();
    }
    editCursor.endEditBlock();

    secondaryCursors.clear();
    for (int i = 1; i < cursors.size(); ++i)
        secondaryCursors.append(cursors[i]);

    if (!cursors.isEmpty())
        setTextCursor(cursors.first());
    syncNativeCursorVisibility();
    updateEditorHighlights();
}

bool MyCodeEditor::moveAllCursors(QTextCursor::MoveOperation operation, QTextCursor::MoveMode mode)
{
    QVector<QTextCursor> cursors = allEditCursors();
    if (cursors.isEmpty())
        return false;

    for (QTextCursor &cursor : cursors)
        cursor.movePosition(operation, mode);

    setTextCursor(cursors.first());
    secondaryCursors.clear();
    for (int i = 1; i < cursors.size(); ++i)
        secondaryCursors.append(cursors[i]);

    secondaryCaretsVisible = true;
    syncNativeCursorVisibility();
    ensureCursorVisible();
    updateEditorHighlights();
    return true;
}

bool MyCodeEditor::handleMultiCursorNavigation(QKeyEvent *event)
{
    QTextCursor::MoveMode mode = (event->modifiers() & Qt::ShiftModifier)
            ? QTextCursor::KeepAnchor
            : QTextCursor::MoveAnchor;

    bool wordMode = event->modifiers() & Qt::ControlModifier;
    switch (event->key()) {
    case Qt::Key_Left:
        return moveAllCursors(wordMode ? QTextCursor::WordLeft : QTextCursor::Left, mode);
    case Qt::Key_Right:
        return moveAllCursors(wordMode ? QTextCursor::WordRight : QTextCursor::Right, mode);
    case Qt::Key_Up:
        return moveAllCursors(QTextCursor::Up, mode);
    case Qt::Key_Down:
        return moveAllCursors(QTextCursor::Down, mode);
    case Qt::Key_Home:
        return moveAllCursors(event->modifiers() & Qt::ControlModifier
                              ? QTextCursor::Start
                              : QTextCursor::StartOfLine,
                              mode);
    case Qt::Key_End:
        return moveAllCursors(event->modifiers() & Qt::ControlModifier
                              ? QTextCursor::End
                              : QTextCursor::EndOfLine,
                              mode);
    default:
        return false;
    }
}

void MyCodeEditor::syncNativeCursorVisibility()
{
    setCursorWidth(hasMultiCursorState() ? 0 : normalCursorWidth);
}

QVector<QTextCursor> MyCodeEditor::allEditCursors() const
{
    QVector<QTextCursor> cursors;
    cursors.append(textCursor());
    for (const QTextCursor &cursor : secondaryCursors)
        cursors.append(cursor);
    return cursors;
}

bool MyCodeEditor::cursorHasSameRange(const QTextCursor &left, const QTextCursor &right) const
{
    return left.selectionStart() == right.selectionStart()
            && left.selectionEnd() == right.selectionEnd();
}

QTextCursor MyCodeEditor::cursorForWordUnderPrimaryCursor() const
{
    QTextCursor cursor = textCursor();
    cursor.select(QTextCursor::WordUnderCursor);
    return cursor;
}

void MyCodeEditor::updateMultiCursorSelections(QList<QTextEdit::ExtraSelection> &selections)
{
    QTextCharFormat selectionFormat;
    selectionFormat.setBackground(QColor(120, 170, 230, 105));

    QVector<QTextCursor> cursors = allEditCursors();
    for (const QTextCursor &cursor : cursors) {
        if (!cursor.hasSelection())
            continue;

        QTextEdit::ExtraSelection selection;
        selection.cursor = cursor;
        selection.format = selectionFormat;
        selections.append(selection);
    }
}

void MyCodeEditor::drawSecondaryCarets()
{
    if (secondaryCursors.isEmpty() || !secondaryCaretsVisible)
        return;

    QPainter painter(viewport());
    QPen pen(QColor(25, 95, 210), 2);
    pen.setCosmetic(true);
    painter.setPen(pen);

    QVector<QTextCursor> cursors = allEditCursors();
    for (const QTextCursor &cursor : cursors) {
        QRect rect = cursorRect(cursor);
        painter.drawLine(rect.topLeft(), rect.bottomLeft());
    }
}

void MyCodeEditor::updateSearchMatches(QList<QTextEdit::ExtraSelection> &selections)
{
    if (searchText.isEmpty())
        return;

    QTextCursor cursor(document());
    cursor.movePosition(QTextCursor::Start);

    QTextCharFormat matchFormat;
    matchFormat.setBackground(QColor(255, 224, 120));

    while (true) {
        cursor = document()->find(searchText, cursor);
        if (cursor.isNull())
            break;

        QTextEdit::ExtraSelection selection;
        selection.cursor = cursor;
        selection.format = matchFormat;
        selections.append(selection);
    }
}

void MyCodeEditor::updateBracketMatches(QList<QTextEdit::ExtraSelection> &selections)
{
    QTextCursor cursor = textCursor();
    int position = cursor.position();
    QString text = document()->toPlainText();
    if (text.isEmpty())
        return;

    int bracketPosition = -1;
    QChar bracket;
    if (position > 0 && (isOpeningBracket(text[position - 1]) || isClosingBracket(text[position - 1]))) {
        bracketPosition = position - 1;
        bracket = text[bracketPosition];
    } else if (position < text.length()
               && (isOpeningBracket(text[position]) || isClosingBracket(text[position]))) {
        bracketPosition = position;
        bracket = text[bracketPosition];
    }

    if (bracketPosition < 0)
        return;

    int matchPosition = matchingBracketPosition(bracketPosition, bracket);

    QTextCharFormat bracketFormat;
    bracketFormat.setBackground(matchPosition >= 0 ? QColor(170, 215, 255) : QColor(255, 155, 155));
    bracketFormat.setForeground(Qt::black);

    QTextEdit::ExtraSelection current;
    current.cursor = QTextCursor(document());
    current.cursor.setPosition(bracketPosition);
    current.cursor.setPosition(bracketPosition + 1, QTextCursor::KeepAnchor);
    current.format = bracketFormat;
    selections.append(current);

    if (matchPosition >= 0) {
        QTextEdit::ExtraSelection match;
        match.cursor = QTextCursor(document());
        match.cursor.setPosition(matchPosition);
        match.cursor.setPosition(matchPosition + 1, QTextCursor::KeepAnchor);
        match.format = bracketFormat;
        selections.append(match);
    }
}

bool MyCodeEditor::isOpeningBracket(QChar ch) const
{
    return ch == '(' || ch == '[' || ch == '{';
}

bool MyCodeEditor::isClosingBracket(QChar ch) const
{
    return ch == ')' || ch == ']' || ch == '}';
}

QChar MyCodeEditor::matchingBracket(QChar ch) const
{
    if (ch == '(')
        return ')';
    if (ch == '[')
        return ']';
    if (ch == '{')
        return '}';
    if (ch == ')')
        return '(';
    if (ch == ']')
        return '[';
    if (ch == '}')
        return '{';
    return QChar();
}

int MyCodeEditor::matchingBracketPosition(int position, QChar bracket) const
{
    QString text = document()->toPlainText();
    QChar match = matchingBracket(bracket);
    if (match.isNull())
        return -1;

    int depth = 0;
    if (isOpeningBracket(bracket)) {
        for (int i = position + 1; i < text.length(); ++i) {
            if (text[i] == bracket)
                ++depth;
            else if (text[i] == match) {
                if (depth == 0)
                    return i;
                --depth;
            }
        }
    } else {
        for (int i = position - 1; i >= 0; --i) {
            if (text[i] == bracket)
                ++depth;
            else if (text[i] == match) {
                if (depth == 0)
                    return i;
                --depth;
            }
        }
    }

    return -1;
}
