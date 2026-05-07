#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QTimer>
#include "texcompiler.h"
#include "picturescene.h"

namespace Ui {
class MainWindow;
}

class QAction;
class QActionGroup;
class QLineEdit;
class QPlainTextEdit;
class QToolBar;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow
{
    Q_OBJECT


public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

protected:
    void keyPressEvent(QKeyEvent *event);
    bool eventFilter(QObject *object, QEvent *event);

public slots:
    void StatusMessage(QString text, bool isError);
    void CompilationComplete(CompilationResult res);

private slots:
    void on_action_Re_Compile_Headers_triggered();

    void on_actionCompile_triggered();
    void on_actionStop_triggered();
    void on_actionNew_triggered();
    void on_actionOpen_triggered();
    void on_actionSave_triggered();
    void on_actionSave_As_triggered();
    void on_actionQuit_triggered();
    void on_actionCut_triggered();
    void on_actionCopy_triggered();
    void on_actionPaste_triggered();
    void ProcessRunningChanged(bool running);
    void PreviewReady(const QPixmap &pixmap);
    void SourceCoordinateChanged(int start, int length, const QString &replacement);
    void SourceCoordinatesChanged(const QVector<int> &starts,
                                  const QVector<int> &lengths,
                                  const QVector<QString> &replacements);
    void SourceCoordinateSelected(int start, int length);
    void InsertTikzCommand(const QString &command);
    void GridEnabledChanged(bool enabled);
    void GridStepChanged(double step);
    void RenderResolutionChanged(double dpi);
    void ZoomIn();
    void ZoomOut();
    void ZoomFit();
    void WysiwygToolSelected(QAction *action);
    void ClearNodeStyle();
    void ClearEdgeStyle();
    void NodeStyleChanged(const QString &style);
    void EdgeStyleChanged(const QString &style);
    void CoordinateModifierChanged(const QString &modifier);
    void ScheduleRecompile();
    void ActivateDefaultTool();
    void ExitActiveTool();
    void ShowFindBar();
    void HideFindBar();
    void FindTextChanged(const QString &text);
    void FindNext();
    void FindPrevious();
    void InsertSnippet(QTreeWidgetItem *item, int column);
    void FilterSnippets(const QString &text);

private:
    Ui::MainWindow *ui;
    PictureScene *pic;
    QString currentFile;
    QTimer recompileTimer;
    bool fitPreview = true;
    bool initialPreviewZoomPending = true;
    WysiwygToolType currentWysiwygTool = TOOL_MOVE;
    QAction *moveToolAction = 0;
    QToolBar *findToolBar = 0;
    QLineEdit *findEdit = 0;
    QLineEdit *snippetFilter = 0;
    QTreeWidget *snippetList = 0;
    QPlainTextEdit *snippetPreview = 0;

    bool loadFile(const QString &fileName);
    bool saveFile(const QString &fileName);
    bool saveCurrentFile();
    void updateWindowTitle();
    void selectSourceRange(int start, int length);
    void addUbuntuEditingControls();
    void addWysiwygToolBar();
    void addEditorActions();
    void addFindBar();
    void addSnippetsPanel();
    bool loadSnippetsFromFile(const QString &fileName);
    void addSnippet(const QString &category,
                    const QString &id,
                    const QString &name,
                    const QString &description,
                    const QString &code,
                    const QString &sampleCode,
                    const QString &dependencies,
                    const QString &nodeStyle,
                    const QString &edgeStyle);
    void insertSnippetCode(const QString &code);
    void insertSnippetAsTikzStyle(QTreeWidgetItem *item);
    void useSnippetStyle(QTreeWidgetItem *item);
    QString snippetThumbnailPath(const QString &id) const;
    QAction *addWysiwygTool(QToolBar *toolBar, QActionGroup *group, const QIcon &icon, const QString &text,
                            WysiwygToolType tool, const QString &toolTip);
    void applyPreviewFit();
    Qt::CursorShape previewCursorShape() const;
    void applyPreviewCursor();
    void scheduleRecompile();
};

#endif // MAINWINDOW_H
