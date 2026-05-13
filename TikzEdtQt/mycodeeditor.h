#ifndef MYCODEEDITOR_H
#define MYCODEEDITOR_H

#include <QPlainTextEdit>
#include <QObject>
#include <QVector>
#include "texhighlighter.h"

class QPaintEvent;
class QResizeEvent;
class QSize;
class QWidget;
class QMouseEvent;
class QTimer;

class LineNumberArea;

class MyCodeEditor : public QPlainTextEdit
{
    Q_OBJECT

public:
    MyCodeEditor(QWidget *parent=0);

    void lineNumberAreaPaintEvent(QPaintEvent *event);
    int lineNumberAreaWidth();

public slots:
    void copyLineAware();
    void cutLineAware();
    void paste();
    void toggleCommentSelection();
    void setMultiLineEditEnabled(bool enabled);
    void setSearchText(const QString &text);
    void clearSearch();
    bool findNextSearchMatch();
    bool findPreviousSearchMatch();

protected:
    void resizeEvent(QResizeEvent *event);
    void keyPressEvent(QKeyEvent *event);
    void mousePressEvent(QMouseEvent *event);
    void paintEvent(QPaintEvent *event);

    TexHighlighter *highlighter;

private slots:
    void updateLineNumberAreaWidth(int newBlockCount);
    void highlightCurrentLine();
    void updateEditorHighlights();
    void updateLineNumberArea(const QRect &, int);

private:
    QWidget *lineNumberArea;
    bool multiLineEditEnabled = false;
    QString searchText;
    QVector<QTextCursor> secondaryCursors;
    QTimer *secondaryCaretBlinkTimer = 0;
    bool secondaryCaretsVisible = true;
    int normalCursorWidth = 1;

    bool hasMultiBlockSelection() const;
    QString currentLineForClipboard() const;
    void removeCurrentLine();
    void copyMultiCursorAware();
    void cutMultiCursorAware();
    QString cursorLineForClipboard(const QTextCursor &cursor) const;
    void removeCursorLine(QTextCursor &cursor);
    void insertTextInSelectedBlocks(const QString &text);
    bool insertTextsInSelectedBlocks(const QVector<QString> &texts);
    void backspaceInSelectedBlocks();
    bool moveCurrentLineBlock(bool down);
    bool addVerticalSecondaryCursor(bool down);
    QTextCursor cursorAtBlockColumn(const QTextBlock &block, int column) const;
    void addSecondaryCursor(const QTextCursor &cursor);
    void addNextOccurrenceCursor();
    void clearSecondaryCursors();
    bool hasMultiCursorState() const;
    void applyTextToCursors(const QString &text);
    void applyTextsToCursors(const QVector<QString> &texts);
    void applyBackspaceToCursors();
    void applyDeleteToCursors();
    bool moveAllCursors(QTextCursor::MoveOperation operation, QTextCursor::MoveMode mode);
    bool handleMultiCursorNavigation(QKeyEvent *event);
    void syncNativeCursorVisibility();
    QVector<QTextCursor> allEditCursors() const;
    bool cursorHasSameRange(const QTextCursor &left, const QTextCursor &right) const;
    QTextCursor cursorForWordUnderPrimaryCursor() const;
    void updateMultiCursorSelections(QList<QTextEdit::ExtraSelection> &selections);
    void drawSecondaryCarets();
    void updateBracketMatches(QList<QTextEdit::ExtraSelection> &selections);
    void updateSearchMatches(QList<QTextEdit::ExtraSelection> &selections);
    bool isOpeningBracket(QChar ch) const;
    bool isClosingBracket(QChar ch) const;
    QChar matchingBracket(QChar ch) const;
    int matchingBracketPosition(int position, QChar bracket) const;
};

class LineNumberArea : public QWidget
{
public:
    LineNumberArea(MyCodeEditor *editor) : QWidget(editor) {
        codeEditor = editor;
    }

    QSize sizeHint() const {
        return QSize(codeEditor->lineNumberAreaWidth(), 0);
    }

protected:
    void paintEvent(QPaintEvent *event) {
        codeEditor->lineNumberAreaPaintEvent(event);
    }

private:
    MyCodeEditor *codeEditor;
};


#endif // MYCODEEDITOR_H
