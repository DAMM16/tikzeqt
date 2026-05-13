#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "texcompiler.h"
#include "pdfimageprovider.h"
#include "teglobals.h"
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QProcess>
#include <QPushButton>
#include <QSpacerItem>
#include <QTemporaryDir>
#include <QTextStream>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtXml/QDomDocument>
#include <algorithm>

namespace {
enum SnippetRoles {
    SnippetCodeRole = Qt::UserRole,
    NameRole,
    DescriptionRole,
    CategoryRole,
    SampleCodeRole,
    DependenciesRole,
    NodeStyleRole,
    EdgeStyleRole,
    IdRole,
    SearchTextRole
};

QString snippetChildText(const QDomElement &element, const QString &name)
{
    QDomElement child = element.firstChildElement(name);
    return child.isNull() ? QString() : child.text();
}

QString normalizeSnippetText(const QString &text)
{
    QString value = text;
    value.replace("\r\n", "\n");
    value.replace('\r', '\n');

    QStringList lines = value.split('\n');
    while (!lines.isEmpty() && lines.first().trimmed().isEmpty())
        lines.removeFirst();
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
        lines.removeLast();

    int commonIndent = -1;
    for (const QString &line : lines) {
        if (line.trimmed().isEmpty())
            continue;

        int indent = 0;
        while (indent < line.length() && line[indent].isSpace())
            ++indent;
        commonIndent = commonIndent < 0 ? indent : qMin(commonIndent, indent);
    }

    if (commonIndent > 0) {
        for (QString &line : lines) {
            int removeCount = qMin(commonIndent, line.length());
            line.remove(0, removeCount);
        }
    }

    return lines.join("\n");
}

bool isSnippetRow(QTreeWidgetItem *item)
{
    return item && item->parent();
}

QString defaultTikzCode()
{
    return "\\begin{tikzpicture}\n"
           "\\draw[thick] (-8.00,-8.00) rectangle (8.00,8.00);\n"
           "\\end{tikzpicture}";
}

QIcon zoomIcon(bool zoomIn)
{
    QPixmap pixmap(18, 18);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(QColor(35, 35, 35), 1.8);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);
    painter.drawEllipse(QRectF(2.5, 2.5, 9.5, 9.5));
    painter.drawLine(QPointF(10.5, 10.5), QPointF(15.5, 15.5));
    painter.drawLine(QPointF(5.0, 7.25), QPointF(9.5, 7.25));
    if (zoomIn)
        painter.drawLine(QPointF(7.25, 5.0), QPointF(7.25, 9.5));

    return QIcon(pixmap);
}

QIcon zoomFitIcon()
{
    QPixmap pixmap(18, 18);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(QColor(35, 35, 35), 1.8);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.drawRect(QRectF(3.5, 3.5, 11.0, 11.0));
    painter.drawLine(QPointF(1.8, 6.0), QPointF(1.8, 1.8));
    painter.drawLine(QPointF(1.8, 1.8), QPointF(6.0, 1.8));
    painter.drawLine(QPointF(16.2, 6.0), QPointF(16.2, 1.8));
    painter.drawLine(QPointF(16.2, 1.8), QPointF(12.0, 1.8));
    painter.drawLine(QPointF(1.8, 12.0), QPointF(1.8, 16.2));
    painter.drawLine(QPointF(1.8, 16.2), QPointF(6.0, 16.2));
    painter.drawLine(QPointF(16.2, 12.0), QPointF(16.2, 16.2));
    painter.drawLine(QPointF(16.2, 16.2), QPointF(12.0, 16.2));

    return QIcon(pixmap);
}

QIcon textIcon(const QString &text)
{
    QPixmap pixmap(18, 18);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QFont font = painter.font();
    font.setBold(true);
    font.setPixelSize(text.length() > 1 ? 10 : 15);
    painter.setFont(font);
    painter.setPen(QColor(35, 35, 35));
    painter.drawText(pixmap.rect(), Qt::AlignCenter, text);

    return QIcon(pixmap);
}

QAction *disabledToolbarAction(QObject *parent, const QIcon &icon, const QString &text, const QString &toolTip)
{
    QAction *action = new QAction(icon, text, parent);
    action->setToolTip(toolTip);
    action->setEnabled(false);
    return action;
}

QString beamerOverlayTikzOptions()
{
    return "remember picture,overlay,shift={(current page.center)}";
}

QString codeAsBeamerOverlay(const QString &code)
{
    QString result = code;
    int begin = result.indexOf("\\begin{tikzpicture}");
    if (begin >= 0) {
        int insertPos = begin + QString("\\begin{tikzpicture}").length();
        if (result.mid(insertPos).trimmed().startsWith("[")) {
            int optionsStart = result.indexOf('[', insertPos);
            if (optionsStart >= 0)
                result.insert(optionsStart + 1, beamerOverlayTikzOptions() + ",");
        } else {
            result.insert(insertPos, "[" + beamerOverlayTikzOptions() + "]");
        }
        return result;
    }

    return "\\begin{tikzpicture}[" + beamerOverlayTikzOptions() + "]\n"
            + code
            + "\n\\end{tikzpicture}";
}
}

MainWindow::MainWindow(QWidget *parent) :
    QMainWindow(parent),
    ui(new Ui::MainWindow)
{
    ui->setupUi(this);
    ui->toolBar->hide();

    pic = new PictureScene();
    pic->setRenderResolution(PdfImageProvider::Instance.resolution());
    QObject::connect(&PdfImageProvider::Instance, SIGNAL(pixmapReady(const QPixmap&)),
            pic, SLOT(onPdfImageReady(const QPixmap &)));
    QObject::connect(&PdfImageProvider::Instance, SIGNAL(pixmapReady(const QPixmap&)),
            this, SLOT(PreviewReady(const QPixmap &)));
    QObject::connect(&PdfImageProvider::Instance, SIGNAL(pageChanged(int,int)),
            this, SLOT(BeamerPageChanged(int,int)));
    QObject::connect(&TexCompiler::Instance, SIGNAL(processRunningChanged(bool)),
            this, SLOT(ProcessRunningChanged(bool)));
    QObject::connect(pic, SIGNAL(sourceCoordinateChanged(int,int,QString)),
            this, SLOT(SourceCoordinateChanged(int,int,QString)));
    QObject::connect(pic, SIGNAL(sourceCoordinatesChanged(QVector<int>,QVector<int>,QVector<QString>)),
            this, SLOT(SourceCoordinatesChanged(QVector<int>,QVector<int>,QVector<QString>)));
    QObject::connect(pic, SIGNAL(sourceCoordinateSelected(int,int)),
            this, SLOT(SourceCoordinateSelected(int,int)));
    QObject::connect(pic, SIGNAL(tikzCommandRequested(QString)),
            this, SLOT(InsertTikzCommand(QString)));
    QObject::connect(pic, SIGNAL(statusMessage(QString,bool)),
            this, SLOT(StatusMessage(QString,bool)));
    QObject::connect(pic, SIGNAL(defaultToolRequested()),
            this, SLOT(ActivateDefaultTool()));
    ui->imgView->setScene(pic);
    ui->imgView->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    ui->imgView->setDragMode(QGraphicsView::NoDrag);
    ui->imgView->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    ui->imgView->viewport()->installEventFilter(this);

    configureMainMenuAndToolBar();
    addEditorActions();
    addFindBar();
    addSnippetsPanel();
    addWysiwygToolBar();
    addBeamerToolBar();
    addUbuntuEditingControls();

    QAction *escapeToolAction = new QAction(this);
    escapeToolAction->setShortcut(QKeySequence(Qt::Key_Escape));
    escapeToolAction->setShortcutContext(Qt::ApplicationShortcut);
    addAction(escapeToolAction);
    QObject::connect(escapeToolAction, SIGNAL(triggered()), this, SLOT(ExitActiveTool()));

    recompileTimer.setSingleShot(true);
    recompileTimer.setInterval(450);
    QObject::connect(&recompileTimer, SIGNAL(timeout()), this, SLOT(on_actionCompile_triggered()));
    QObject::connect(ui->txtCode, SIGNAL(textChanged()), this, SLOT(ScheduleRecompile()));

    ui->txtCode->setPlainText(defaultTikzCode());
    pic->setSourceCode(ui->txtCode->document()->toPlainText());

    ui->actionStop->setEnabled(false);
    updateWindowTitle();
    applyPreviewCursor();
}

MainWindow::~MainWindow()
{
    delete ui;
}

bool MainWindow::openFileFromPath(const QString &fileName)
{
    return loadFile(fileName);
}

void MainWindow::StatusMessage(QString text, bool isError)
{
    if (!isError)
        ui->txtStatus->appendPlainText(text);
    else
        ui->txtStatus->appendHtml("<p style='color:#ff0000;'>"+text+"</p>");

    statusBar()->showMessage(text, 5000);
}

void MainWindow::CompilationComplete(CompilationResult res)
{
    ui->txtTexOutput->document()->setPlainText(res.TexOutput);
    if (res.succeeded)
        ui->tabWidget_2->setCurrentWidget(ui->tab_3);
    else if (!res.TexOutput.isEmpty())
        ui->tabWidget_2->setCurrentWidget(ui->tab_5);
}

void MainWindow::on_action_Re_Compile_Headers_triggered()
{
    //TexCompiler::Instance.compile(TexCompiler::PrecompileHeadersJob);
    TexCompiler::Instance.compileHeaders();
}

void MainWindow::on_actionCompile_triggered()
{
    QString code = ui->txtCode->document()->toPlainText();
    pic->setSourceCode(code);
    if (code.trimmed().isEmpty())
        return;

    CompileJob job;
    job.code = code;
    job.beamerMode = beamerModeCheck && beamerModeCheck->isChecked();
    TexCompiler::Instance.compile(job);
}

void MainWindow::on_actionStop_triggered()
{
    TexCompiler::Instance.stop();
}

void MainWindow::on_actionNew_triggered()
{
    currentFile.clear();
    ui->txtCode->setPlainText(defaultTikzCode());
    pic->setSourceCode(ui->txtCode->document()->toPlainText());
    updateWindowTitle();
}

void MainWindow::on_actionOpen_triggered()
{
    QString fileName = QFileDialog::getOpenFileName(this, "Open TikZ file", QString(),
                                                    "TeX and TikZ files (*.tex *.tikz);;All files (*)");
    if (!fileName.isEmpty())
        loadFile(fileName);
}

void MainWindow::on_actionSave_triggered()
{
    saveCurrentFile();
}

void MainWindow::on_actionSave_As_triggered()
{
    QString fileName = QFileDialog::getSaveFileName(this, "Save TikZ file", currentFile,
                                                    "TeX and TikZ files (*.tex *.tikz);;All files (*)");
    if (!fileName.isEmpty())
        saveFile(fileName);
}

void MainWindow::on_actionQuit_triggered()
{
    close();
}

void MainWindow::on_actionCut_triggered()
{
    ui->txtCode->cutLineAware();
}

void MainWindow::on_actionCopy_triggered()
{
    ui->txtCode->copyLineAware();
}

void MainWindow::on_actionPaste_triggered()
{
    ui->txtCode->paste();
}

void MainWindow::NewInNewInstance()
{
    QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList());
}

void MainWindow::OpenInNewInstance()
{
    QString fileName = QFileDialog::getOpenFileName(this, "Open TikZ file in new instance", QString(),
                                                    "TeX and TikZ files (*.tex *.tikz);;All files (*)");
    if (!fileName.isEmpty())
        QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList() << fileName);
}

void MainWindow::SavePdf()
{
    QString target = currentFile.isEmpty()
            ? QString()
            : QFileInfo(currentFile).absolutePath() + QDir::separator()
              + QFileInfo(currentFile).completeBaseName() + ".pdf";

    if (target.isEmpty())
        target = QFileDialog::getSaveFileName(this, "Save PDF", QString(),
                                              "PDF files (*.pdf);;All files (*)");
    if (!target.isEmpty())
        compilePdfToFile(target);
}

void MainWindow::SavePdfAs()
{
    QString initial = currentFile.isEmpty()
            ? QString()
            : QFileInfo(currentFile).absolutePath() + QDir::separator()
              + QFileInfo(currentFile).completeBaseName() + ".pdf";
    QString target = QFileDialog::getSaveFileName(this, "Save PDF As", initial,
                                                  "PDF files (*.pdf);;All files (*)");
    if (!target.isEmpty())
        compilePdfToFile(target);
}

void MainWindow::ExportFile()
{
    QString target = QFileDialog::getSaveFileName(this, "Export",
                                                  currentFile.isEmpty() ? QString() : QFileInfo(currentFile).completeBaseName(),
                                                  "SVG files (*.svg);;HTML files (*.html *.htm);;PDF files (*.pdf);;All files (*)");
    if (!target.isEmpty())
        exportToFile(target);
}

void MainWindow::Undo()
{
    ui->txtCode->undo();
}

void MainWindow::Redo()
{
    ui->txtCode->redo();
}

void MainWindow::ProcessRunningChanged(bool running)
{
    ui->actionCompile->setEnabled(!running);
    ui->actionStop->setEnabled(running);
}

void MainWindow::PreviewReady(const QPixmap &pixmap)
{
    if (!pixmap.isNull()) {
        pic->setSourceCode(ui->txtCode->document()->toPlainText());
        if (fitPreview)
            applyPreviewFit();
        if (initialPreviewZoomPending) {
            ui->imgView->scale(0.82, 0.82);
            fitPreview = false;
            initialPreviewZoomPending = false;
            pic->rebuildOverlay();
        }
    }
}

void MainWindow::SourceCoordinateChanged(int start, int length, const QString &replacement)
{
    QTextCursor cursor(ui->txtCode->document());
    cursor.setPosition(start);
    cursor.setPosition(start + length, QTextCursor::KeepAnchor);
    cursor.insertText(replacement);
    selectSourceRange(start, replacement.length());
    pic->setSourceCode(ui->txtCode->document()->toPlainText());
    StatusMessage("Updated TikZ coordinate " + replacement, false);

    scheduleRecompile();
}

void MainWindow::SourceCoordinatesChanged(const QVector<int> &starts,
                                          const QVector<int> &lengths,
                                          const QVector<QString> &replacements)
{
    QVector<int> order;
    for (int i = 0; i < starts.size(); ++i)
        order.append(i);

    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return starts[a] > starts[b];
    });

    QTextCursor cursor(ui->txtCode->document());
    for (int i : order) {
        if (i >= lengths.size() || i >= replacements.size())
            continue;

        cursor.setPosition(starts[i]);
        cursor.setPosition(starts[i] + lengths[i], QTextCursor::KeepAnchor);
        cursor.insertText(replacements[i]);
    }

    if (!starts.isEmpty() && !replacements.isEmpty())
        selectSourceRange(starts.first(), replacements.first().length());

    pic->setSourceCode(ui->txtCode->document()->toPlainText());
    StatusMessage("Updated " + QString::number(replacements.size()) + " TikZ coordinates", false);

    scheduleRecompile();
}

void MainWindow::SourceCoordinateSelected(int start, int length)
{
    selectSourceRange(start, length);
}

void MainWindow::InsertTikzCommand(const QString &command)
{
    QTextDocument *document = ui->txtCode->document();
    QString text = document->toPlainText();
    int insertPos = text.lastIndexOf("\\end{tikzpicture}");

    QTextCursor cursor(document);
    if (insertPos >= 0) {
        cursor.setPosition(insertPos);
        QString prefix = insertPos > 0 && text[insertPos - 1] != '\n' ? "\n" : "";
        cursor.insertText(prefix + command + "\n");
        selectSourceRange(insertPos + prefix.length(), command.length());
    } else {
        cursor.movePosition(QTextCursor::End);
        QString prefix = text.endsWith('\n') || text.isEmpty() ? "" : "\n";
        cursor.insertText(prefix + command + "\n");
        selectSourceRange(text.length() + prefix.length(), command.length());
    }

    pic->setSourceCode(ui->txtCode->document()->toPlainText());
    StatusMessage("Inserted TikZ command: " + command, false);
    scheduleRecompile();
}

void MainWindow::GridEnabledChanged(bool enabled)
{
    pic->setGridEnabled(enabled);
}

void MainWindow::GridStepChanged(double step)
{
    pic->setGridStep(step);
    StatusMessage("Grid step set to " + QString::number(step) + " cm", false);
}

void MainWindow::ArcPolarGridChanged(bool enabled)
{
    pic->setArcPolarGridEnabled(enabled);
    StatusMessage(enabled ? "Arc polar grid enabled." : "Arc polar grid disabled.", false);
}

void MainWindow::ArcPolarAngleChanged(double angle)
{
    pic->setArcPolarAngleStep(angle);
    StatusMessage("Arc polar angle step set to " + QString::number(angle, 'f', 0) + " degrees", false);
}

void MainWindow::RenderResolutionChanged(double dpi)
{
    pic->setRenderResolution(dpi);
    PdfImageProvider::Instance.setResolution(dpi);
    StatusMessage("Preview resolution set to " + QString::number(dpi, 'f', 0) + " DPI", false);
}

void MainWindow::OverlayEnabledChanged(bool enabled)
{
    pic->setVerticesVisible(enabled);
    StatusMessage(enabled ? "Overlay vertices shown." : "Overlay vertices hidden.", false);
}

void MainWindow::ZoomIn()
{
    fitPreview = false;
    ui->imgView->scale(1.2, 1.2);
    pic->rebuildOverlay();
}

void MainWindow::ZoomOut()
{
    fitPreview = false;
    ui->imgView->scale(1.0 / 1.2, 1.0 / 1.2);
    pic->rebuildOverlay();
}

void MainWindow::ZoomFit()
{
    fitPreview = true;
    applyPreviewFit();
}

void MainWindow::WysiwygToolSelected(QAction *action)
{
    if (!action)
        return;

    currentWysiwygTool = static_cast<WysiwygToolType>(action->data().toInt());
    pic->setActiveTool(currentWysiwygTool);
    applyPreviewCursor();
    StatusMessage("Selected WYSIWYG tool: " + action->text(), false);
}

void MainWindow::ClearNodeStyle()
{
    QList<QComboBox*> combos = findChildren<QComboBox*>("cmbNodeStylesQt");
    if (!combos.isEmpty()) {
        combos.first()->clearEditText();
        pic->setNodeStyle("");
    }
}

void MainWindow::ClearEdgeStyle()
{
    QList<QComboBox*> combos = findChildren<QComboBox*>("cmbEdgeStylesQt");
    if (!combos.isEmpty()) {
        combos.first()->clearEditText();
        pic->setEdgeStyle("");
    }
}

void MainWindow::NodeStyleChanged(const QString &style)
{
    pic->setNodeStyle(style);
}

void MainWindow::EdgeStyleChanged(const QString &style)
{
    pic->setEdgeStyle(style);
}

void MainWindow::CoordinateModifierChanged(const QString &modifier)
{
    pic->setCoordinateModifier(modifier == "abs" ? QString() : modifier);
}

void MainWindow::ScheduleRecompile()
{
    scheduleRecompile();
}

void MainWindow::ActivateDefaultTool()
{
    currentWysiwygTool = TOOL_MOVE;
    pic->setActiveTool(TOOL_MOVE);
    if (moveToolAction)
        moveToolAction->setChecked(true);
    applyPreviewCursor();
    StatusMessage("Selected WYSIWYG tool: Select/Move", false);
}

void MainWindow::ExitActiveTool()
{
    if (findToolBar && findToolBar->isVisible()
            && (currentWysiwygTool == TOOL_MOVE || (findEdit && findEdit->hasFocus()))) {
        HideFindBar();
        return;
    }

    if (currentWysiwygTool != TOOL_MOVE)
        pic->completeActiveToolForExit();
    ActivateDefaultTool();
}

void MainWindow::BeamerModeChanged(bool enabled)
{
    pic->setBeamerMode(enabled);
    updateBeamerPageControls();
    StatusMessage(enabled ? "Beamer mode enabled." : "Beamer mode disabled.", false);
    scheduleRecompile();
}

void MainWindow::BeamerPageChanged(int currentPage, int pageCount)
{
    if (currentPage > 0)
        pic->setBeamerPage(currentPage);
    updateBeamerPageControls(currentPage, pageCount);
}

void MainWindow::ShowAllBeamerNodesChanged(bool enabled)
{
    pic->setShowAllBeamerNodes(enabled);
    StatusMessage(enabled ? "Showing all Beamer nodes." : "Showing nodes for current Beamer page.", false);
}

void MainWindow::ShowPreviousBeamerPage()
{
    PdfImageProvider::Instance.showPreviousPage();
}

void MainWindow::ShowNextBeamerPage()
{
    PdfImageProvider::Instance.showNextPage();
}

void MainWindow::ShowFindBar()
{
    if (!findToolBar || !findEdit)
        return;

    findToolBar->show();
    QString selected = ui->txtCode->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator))
        findEdit->setText(selected);
    findEdit->setFocus();
    findEdit->selectAll();
}

void MainWindow::HideFindBar()
{
    if (findToolBar)
        findToolBar->hide();
    if (findEdit)
        findEdit->clear();
    ui->txtCode->clearSearch();
    ui->txtCode->setFocus();
}

void MainWindow::FindTextChanged(const QString &text)
{
    ui->txtCode->setSearchText(text);
    if (!text.isEmpty())
        ui->txtCode->findNextSearchMatch();
}

void MainWindow::FindNext()
{
    if (!findEdit || findEdit->text().isEmpty()) {
        ShowFindBar();
        return;
    }

    if (!ui->txtCode->findNextSearchMatch())
        statusBar()->showMessage("No matches", 2500);
}

void MainWindow::FindPrevious()
{
    if (!findEdit || findEdit->text().isEmpty()) {
        ShowFindBar();
        return;
    }

    if (!ui->txtCode->findPreviousSearchMatch())
        statusBar()->showMessage("No matches", 2500);
}

void MainWindow::InsertSnippet(QTreeWidgetItem *item, int column)
{
    Q_UNUSED(column);
    if (!isSnippetRow(item))
        return;
    if (!item)
        return;

    QString code = item->data(0, SnippetCodeRole).toString();
    if (code.isEmpty())
        return;

    insertSnippetCode(code);
    StatusMessage("Inserted snippet: " + item->data(0, NameRole).toString(), false);
    scheduleRecompile();
}

void MainWindow::FilterSnippets(const QString &text)
{
    if (!snippetList)
        return;

    QString needle = text.trimmed();
    for (int i = 0; i < snippetList->topLevelItemCount(); ++i) {
        QTreeWidgetItem *category = snippetList->topLevelItem(i);
        bool anyVisible = false;
        for (int j = 0; j < category->childCount(); ++j) {
            QTreeWidgetItem *item = category->child(j);
            QString haystack = item->data(0, SearchTextRole).toString();
            bool hidden = !needle.isEmpty() && !haystack.contains(needle, Qt::CaseInsensitive);
            item->setHidden(hidden);
            anyVisible = anyVisible || !hidden;
        }
        category->setHidden(!anyVisible);
        if (!needle.isEmpty())
            category->setExpanded(anyVisible);
    }
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && currentWysiwygTool != TOOL_MOVE) {
        ExitActiveTool();
        event->accept();
        return;
    }

    QMainWindow::keyPressEvent(event);
}

bool MainWindow::eventFilter(QObject *object, QEvent *event)
{
    if (object == ui->imgView->viewport() && event->type() == QEvent::Wheel) {
        QWheelEvent *wheelEvent = static_cast<QWheelEvent*>(event);
        if (wheelEvent->modifiers() & Qt::ControlModifier) {
            if (wheelEvent->angleDelta().y() > 0)
                ZoomIn();
            else if (wheelEvent->angleDelta().y() < 0)
                ZoomOut();
            wheelEvent->accept();
            return true;
        }
    }

    return QMainWindow::eventFilter(object, event);
}

bool MainWindow::loadFile(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Open failed", "Cannot open file:\n" + file.errorString());
        return false;
    }

    QTextStream stream(&file);
    ui->txtCode->setPlainText(stream.readAll());
    currentFile = fileName;
    updateWindowTitle();
    StatusMessage("Opened " + fileName, false);
    return true;
}

bool MainWindow::saveFile(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, "Save failed", "Cannot save file:\n" + file.errorString());
        return false;
    }

    QTextStream stream(&file);
    stream << ui->txtCode->document()->toPlainText();
    currentFile = fileName;
    updateWindowTitle();
    StatusMessage("Saved " + fileName, false);
    return true;
}

bool MainWindow::saveCurrentFile()
{
    if (!currentFile.isEmpty())
        return saveFile(currentFile);

    QString fileName = QFileDialog::getSaveFileName(this, "Save TikZ file", QString(),
                                                    "TeX and TikZ files (*.tex *.tikz);;All files (*)");
    return !fileName.isEmpty() && saveFile(fileName);
}

QString MainWindow::exportTexDocument(bool tex4ht) const
{
    QString code = ui->txtCode->document()->toPlainText();
    if (beamerModeCheck && beamerModeCheck->isChecked() && !tex4ht)
        return beamerTexDocument(code);

    if (!code.contains("\\documentclass") && !code.contains("\\begin{document}")) {
        code = TEGlobals::Instance.getTexPreamble()
                + "\n\\begin{document}\n"
                + code
                + "\n\\end{document}\n";
    }

    if (!tex4ht)
        return code;

    QStringList lines = code.split('\n');
    bool insertedDriver = false;
    for (QString &line : lines) {
        QString trimmed = line.trimmed();
        if ((trimmed.startsWith("\\usepackage") && trimmed.contains("preview"))
                || trimmed.startsWith("\\PreviewEnvironment"))
            line = "% " + line;
        if (!insertedDriver && trimmed.startsWith("\\documentclass")) {
            line += "\n\\def\\pgfsysdriver{pgfsys-tex4ht.def}";
            insertedDriver = true;
        }
    }

    return lines.join("\n");
}

QString MainWindow::beamerTexDocument(const QString &code) const
{
    if (code.contains("\\documentclass") || code.contains("\\begin{document}"))
        return code;

    QStringList preambleLines = TEGlobals::Instance.getTexPreamble().split('\n');
    QStringList beamerPreamble;
    for (const QString &line : preambleLines) {
        QString trimmed = line.trimmed();
        if (trimmed.startsWith("\\documentclass")
                || (trimmed.startsWith("\\usepackage") && trimmed.contains("geometry"))
                || (trimmed.startsWith("\\usepackage") && trimmed.contains("preview"))
                || trimmed.startsWith("\\PreviewEnvironment"))
            continue;
        beamerPreamble << line;
    }

    QString body = code;
    if (!body.contains("\\begin{frame}")) {
        body = "\\begin{frame}[plain]\n"
               + codeAsBeamerOverlay(body)
               + "\n"
               "\\end{frame}";
    }

    return "\\documentclass{beamer}\n"
            + beamerPreamble.join("\n")
            + "\n\\begin{document}\n"
            + body
            + "\n"
            + "\\end{document}\n";
}

bool MainWindow::compilePdfToFile(const QString &fileName)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        StatusMessage("Could not create temporary export directory.", true);
        return false;
    }

    QString texPath = dir.filePath("export.tex");
    QFile texFile(texPath);
    if (!texFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        StatusMessage("Could not write temporary export file.", true);
        return false;
    }

    QTextStream stream(&texFile);
    stream << exportTexDocument(false);
    texFile.close();

    QProcess process;
    process.setWorkingDirectory(dir.path());
    process.start(TEGlobals::Instance.getPdfLatexPath(),
                  QStringList() << "-interaction=nonstopmode" << "-halt-on-error" << texPath);
    if (!process.waitForStarted() || !process.waitForFinished(60000) || process.exitCode() != 0) {
        QString output = QString::fromLocal8Bit(process.readAllStandardOutput())
                + QString::fromLocal8Bit(process.readAllStandardError());
        ui->txtTexOutput->document()->setPlainText(output);
        StatusMessage("PDF export failed. Check TeX output.", true);
        return false;
    }

    QString generated = dir.filePath("export.pdf");
    QFile::remove(fileName);
    if (!QFile::copy(generated, fileName)) {
        StatusMessage("Could not write PDF export: " + fileName, true);
        return false;
    }

    StatusMessage("PDF exported: " + fileName, false);
    return true;
}

bool MainWindow::compileTex4htToFile(const QString &fileName)
{
    QTemporaryDir dir;
    if (!dir.isValid()) {
        StatusMessage("Could not create temporary export directory.", true);
        return false;
    }

    QString texPath = dir.filePath("export.tex");
    QFile texFile(texPath);
    if (!texFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        StatusMessage("Could not write temporary export file.", true);
        return false;
    }

    QTextStream stream(&texFile);
    stream << exportTexDocument(true);
    texFile.close();

    QProcess process;
    process.setWorkingDirectory(dir.path());
    process.start("htlatex", QStringList() << "export.tex");
    if (!process.waitForStarted() || !process.waitForFinished(90000) || process.exitCode() != 0) {
        QString output = QString::fromLocal8Bit(process.readAllStandardOutput())
                + QString::fromLocal8Bit(process.readAllStandardError());
        ui->txtTexOutput->document()->setPlainText(output);
        StatusMessage("Export failed. Check TeX output. htlatex may be missing.", true);
        return false;
    }

    QString suffix = QFileInfo(fileName).suffix().toLower();
    QString generated = suffix == "svg" ? dir.filePath("export.svg") : dir.filePath("export.html");
    if (!QFileInfo::exists(generated) && suffix == "svg") {
        QDir exportDir(dir.path());
        QStringList svgFiles = exportDir.entryList(QStringList() << "*.svg", QDir::Files);
        if (!svgFiles.isEmpty())
            generated = exportDir.filePath(svgFiles.first());
    }

    QFile::remove(fileName);
    if (!QFile::copy(generated, fileName)) {
        StatusMessage("Could not write export: " + fileName, true);
        return false;
    }

    StatusMessage("Exported: " + fileName, false);
    return true;
}

bool MainWindow::exportToFile(const QString &fileName)
{
    QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == "pdf")
        return compilePdfToFile(fileName);
    if (suffix == "svg" || suffix == "html" || suffix == "htm")
        return compileTex4htToFile(fileName);

    QMessageBox::warning(this, "Export", "Unsupported export type. Use PDF, SVG, HTML, or HTM.");
    return false;
}

void MainWindow::updateWindowTitle()
{
    QString title = currentFile.isEmpty()
            ? "TikzEqt"
            : QFileInfo(currentFile).fileName() + " - TikzEqt";
    setWindowTitle(title);
}

void MainWindow::selectSourceRange(int start, int length)
{
    QTextCursor cursor(ui->txtCode->document());
    cursor.setPosition(start);
    cursor.setPosition(start + length, QTextCursor::KeepAnchor);
    ui->txtCode->setTextCursor(cursor);
    ui->txtCode->setFocus();
}

void MainWindow::configureMainMenuAndToolBar()
{
    QAction *newInNew = new QAction(QIcon(":/icons/images/16x16/actions/window-new.png"), "New in New Instance", this);
    newInNew->setToolTip("New in new instance");
    QObject::connect(newInNew, SIGNAL(triggered()), this, SLOT(NewInNewInstance()));

    QAction *openInNew = new QAction(QIcon(":/icons/images/16x16/actions/tab-new.png"), "Open in New Instance...", this);
    openInNew->setToolTip("Open in new instance");
    QObject::connect(openInNew, SIGNAL(triggered()), this, SLOT(OpenInNewInstance()));

    QAction *savePdf = new QAction(QIcon(":/icons/images/16x16/actions/document-print.png"), "Save PDF", this);
    savePdf->setToolTip("Save PDF");
    QObject::connect(savePdf, SIGNAL(triggered()), this, SLOT(SavePdf()));

    QAction *savePdfAs = new QAction(QIcon(":/icons/images/16x16/actions/document-print-preview.png"), "Save PDF As...", this);
    QObject::connect(savePdfAs, SIGNAL(triggered()), this, SLOT(SavePdfAs()));

    QAction *exportAction = new QAction(QIcon(":/icons/images/16x16/actions/document-properties.png"), "Export...", this);
    QObject::connect(exportAction, SIGNAL(triggered()), this, SLOT(ExportFile()));

    QAction *undoAction = new QAction(QIcon(":/icons/images/16x16/actions/edit-undo.png"), "Undo", this);
    undoAction->setShortcut(QKeySequence::Undo);
    undoAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(undoAction, SIGNAL(triggered()), this, SLOT(Undo()));

    QAction *redoAction = new QAction(QIcon(":/icons/images/16x16/actions/edit-redo.png"), "Redo", this);
    redoAction->setShortcut(QKeySequence::Redo);
    redoAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    QObject::connect(redoAction, SIGNAL(triggered()), this, SLOT(Redo()));

    QAction *showPdfAction = disabledToolbarAction(this,
                                                   QIcon(":/icons/images/16x16/actions/document-print-preview.png"),
                                                   "Show PDF in external viewer",
                                                   "Show PDF in external viewer. Not implemented in TikzEqt yet.");
    QAction *replaceAction = disabledToolbarAction(this,
                                                   QIcon(":/icons/images/16x16/actions/edit-find-replace.png"),
                                                   "Replace",
                                                   "Replace. Not implemented in TikzEqt yet.");
    QAction *figureCopyAction = disabledToolbarAction(this,
                                                      textIcon("fig"),
                                                      "Copy all with Figure environment",
                                                      "Copy all with Figure environment. Not implemented in TikzEqt yet.");
    QAction *snippetManagerAction = disabledToolbarAction(this,
                                                          textIcon("Sn"),
                                                          "Snippet Manager",
                                                          "Snippet Manager. Not implemented in TikzEqt yet.");
    QAction *settingsAction = disabledToolbarAction(this,
                                                    textIcon("*"),
                                                    "Settings",
                                                    "Settings. Not implemented in TikzEqt yet.");
    QAction *colorDefinitionAction = disabledToolbarAction(this,
                                                           textIcon("C"),
                                                           "Create color definition",
                                                           "Create color definition. Not implemented in TikzEqt yet.");
    QAction *uniqueNamesAction = disabledToolbarAction(this,
                                                       textIcon("v1"),
                                                       "Unique-ify node names",
                                                       "Unique-ify node names. Not implemented in TikzEqt yet.");

    ui->mainToolBar->clear();
    ui->mainToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    ui->mainToolBar->addAction(ui->actionNew);
    ui->mainToolBar->addAction(newInNew);
    ui->mainToolBar->addAction(ui->actionOpen);
    ui->mainToolBar->addAction(openInNew);
    ui->mainToolBar->addAction(ui->actionSave);
    ui->mainToolBar->addAction(ui->actionSave_As);
    ui->mainToolBar->addAction(savePdf);
    ui->mainToolBar->addAction(savePdfAs);
    ui->mainToolBar->addAction(exportAction);
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(ui->actionPaste);
    ui->mainToolBar->addAction(ui->actionCopy);
    ui->mainToolBar->addAction(ui->actionCut);
    ui->mainToolBar->addAction(undoAction);
    ui->mainToolBar->addAction(redoAction);
    ui->mainToolBar->addAction(figureCopyAction);
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(ui->actionCompile);
    ui->mainToolBar->addAction(ui->actionStop);
    ui->mainToolBar->addAction(ui->action_Re_Compile_Headers);
    ui->mainToolBar->addAction(showPdfAction);
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(replaceAction);
    ui->mainToolBar->addAction(snippetManagerAction);
    ui->mainToolBar->addAction(settingsAction);
    ui->mainToolBar->addSeparator();
    ui->mainToolBar->addAction(colorDefinitionAction);
    ui->mainToolBar->addAction(uniqueNamesAction);

    ui->menu_File->clear();
    ui->menu_File->addAction(ui->actionNew);
    ui->menu_File->addAction(newInNew);
    ui->menu_File->addAction(ui->actionOpen);
    ui->menu_File->addAction(openInNew);
    ui->menu_File->addSeparator();
    ui->menu_File->addAction(ui->actionSave);
    ui->menu_File->addAction(ui->actionSave_As);
    ui->menu_File->addAction(savePdf);
    ui->menu_File->addAction(savePdfAs);
    ui->menu_File->addAction(exportAction);
    ui->menu_File->addSeparator();
    ui->menu_File->addAction(ui->actionQuit);

    QAction *commentMenuAction = new QAction(textIcon("%"), "Comment", this);
    QObject::connect(commentMenuAction, SIGNAL(triggered()), ui->txtCode, SLOT(toggleCommentSelection()));
    QAction *uncommentMenuAction = new QAction(textIcon("%-"), "Uncomment", this);
    uncommentMenuAction->setToolTip("Uncomment selected lines");
    QObject::connect(uncommentMenuAction, SIGNAL(triggered()), ui->txtCode, SLOT(toggleCommentSelection()));
    QAction *findMenuAction = new QAction(QIcon(":/icons/images/16x16/actions/edit-find.png"), "Find...", this);
    QObject::connect(findMenuAction, SIGNAL(triggered()), this, SLOT(ShowFindBar()));
    QAction *findNextMenuAction = new QAction("Find Next", this);
    QObject::connect(findNextMenuAction, SIGNAL(triggered()), this, SLOT(FindNext()));
    QAction *findPreviousMenuAction = new QAction("Find Previous", this);
    QObject::connect(findPreviousMenuAction, SIGNAL(triggered()), this, SLOT(FindPrevious()));

    ui->menu_Edit->clear();
    ui->menu_Edit->addAction(undoAction);
    ui->menu_Edit->addAction(redoAction);
    ui->menu_Edit->addSeparator();
    ui->menu_Edit->addAction(ui->actionCopy);
    ui->menu_Edit->addAction(ui->actionPaste);
    ui->menu_Edit->addAction(ui->actionCut);
    ui->menu_Edit->addAction(figureCopyAction);
    ui->menu_Edit->addSeparator();
    ui->menu_Edit->addAction(findMenuAction);
    ui->menu_Edit->addAction(replaceAction);
    ui->menu_Edit->addAction(findNextMenuAction);
    ui->menu_Edit->addAction(findPreviousMenuAction);
    ui->menu_Edit->addSeparator();
    ui->menu_Edit->addAction(commentMenuAction);
    ui->menu_Edit->addAction(uncommentMenuAction);

    QMenu *viewMenu = findChild<QMenu*>("menu_View");
    if (!viewMenu) {
        viewMenu = new QMenu("&View", this);
        viewMenu->setObjectName("menu_View");
        ui->menuBar->insertMenu(ui->menuCompile->menuAction(), viewMenu);
    }
    viewMenu->clear();
    viewMenu->addAction(showPdfAction);
    viewMenu->addSeparator();
    viewMenu->addAction(disabledToolbarAction(this, textIcon("W"), "WYSIWYG Mode", "WYSIWYG Mode. Not implemented in TikzEqt yet."));
    viewMenu->addAction(disabledToolbarAction(this, textIcon("P"), "Preview Mode", "Preview Mode. Not implemented in TikzEqt yet."));
    viewMenu->addAction(disabledToolbarAction(this, textIcon("Pr"), "Production Mode", "Production Mode. Not implemented in TikzEqt yet."));
    viewMenu->addSeparator();
    QMenu *toolbarsMenu = viewMenu->addMenu("Toolbars");
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("M"), "Main", "Toolbar visibility is not implemented in TikzEqt yet."));
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("Z"), "Zoom", "Toolbar visibility is not implemented in TikzEqt yet."));
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("T"), "WYSIWYG Tools", "Toolbar visibility is not implemented in TikzEqt yet."));
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("O"), "Other Tools", "Toolbar visibility is not implemented in TikzEqt yet."));
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("Mo"), "Mode", "Toolbar visibility is not implemented in TikzEqt yet."));
    toolbarsMenu->addAction(disabledToolbarAction(this, textIcon("G"), "Grid", "Toolbar visibility is not implemented in TikzEqt yet."));

    QAction *abortSnippetAction = disabledToolbarAction(this, textIcon("S!"), "Abort current snippet compilation", "Abort current snippet compilation. Not implemented in TikzEqt yet.");
    QAction *autoCompileAction = disabledToolbarAction(this, textIcon("A"), "Auto compilation on text change", "Auto compilation toggle is not implemented in TikzEqt yet.");
    autoCompileAction->setCheckable(true);
    autoCompileAction->setChecked(true);
    QAction *compileThumbnailsAction = disabledToolbarAction(this, textIcon("Img"), "Compile snippet thumbnails...", "Compile snippet thumbnails. Not implemented in TikzEqt yet.");
    ui->menuCompile->setTitle("&Compilation");
    ui->menuCompile->clear();
    ui->menuCompile->addAction(ui->actionCompile);
    ui->menuCompile->addAction(ui->actionStop);
    ui->menuCompile->addAction(abortSnippetAction);
    ui->menuCompile->addAction(autoCompileAction);
    ui->menuCompile->addSeparator();
    ui->menuCompile->addAction(ui->action_Re_Compile_Headers);
    ui->menuCompile->addAction(compileThumbnailsAction);

    QMenu *settingsMenu = findChild<QMenu*>("menu_Settings");
    if (!settingsMenu) {
        settingsMenu = new QMenu("&Settings", this);
        settingsMenu->setObjectName("menu_Settings");
        ui->menuBar->insertMenu(ui->menu->menuAction(), settingsMenu);
    }
    settingsMenu->clear();
    settingsMenu->addAction(snippetManagerAction);
    settingsMenu->addAction(settingsAction);
    settingsMenu->addSeparator();
    settingsMenu->addAction(disabledToolbarAction(this, textIcon("pkg"), "Try to install missing Latex packages", "Try to install missing Latex packages. Not implemented in TikzEqt yet."));

    ui->menu->clear();
    QAction *helpAction = disabledToolbarAction(this, QIcon(":/icons/images/16x16/actions/system-search.png"), "Help...", "Help is not implemented in TikzEqt yet.");
    QAction *manualAction = disabledToolbarAction(this, QIcon(":/icons/images/16x16/actions/document-open.png"), "Open PGF manual...", "Open PGF manual is not implemented in TikzEqt yet.");
    QAction *quickTourAction = disabledToolbarAction(this, textIcon("?"), "Quick Tour...", "Quick Tour is not implemented in TikzEqt yet.");
    QAction *tipsAction = disabledToolbarAction(this, textIcon("Tip"), "Show Tips&&Tricks", "Tips and tricks are not implemented in TikzEqt yet.");
    QAction *updatesAction = disabledToolbarAction(this, QIcon(":/icons/images/16x16/actions/view-refresh.png"), "Check for updates...", "Check for updates is not implemented in TikzEqt yet.");
    QAction *aboutAction = disabledToolbarAction(this, textIcon("i"), "About...", "About is not implemented in TikzEqt yet.");
    ui->menu->addAction(helpAction);
    ui->menu->addAction(manualAction);
    ui->menu->addAction(quickTourAction);
    ui->menu->addAction(tipsAction);
    ui->menu->addAction(updatesAction);
    ui->menu->addAction(aboutAction);
}

void MainWindow::addUbuntuEditingControls()
{
    QPushButton *zoomInButton = new QPushButton(this);
    zoomInButton->setIcon(zoomIcon(true));
    zoomInButton->setToolTip("Zoom in");
    zoomInButton->setAccessibleName("Zoom in");
    ui->previewControlsLayout->addWidget(zoomInButton);
    QObject::connect(zoomInButton, SIGNAL(clicked()), this, SLOT(ZoomIn()));

    QPushButton *zoomOutButton = new QPushButton(this);
    zoomOutButton->setIcon(zoomIcon(false));
    zoomOutButton->setToolTip("Zoom out");
    zoomOutButton->setAccessibleName("Zoom out");
    ui->previewControlsLayout->addWidget(zoomOutButton);
    QObject::connect(zoomOutButton, SIGNAL(clicked()), this, SLOT(ZoomOut()));

    QPushButton *zoomFitButton = new QPushButton(this);
    zoomFitButton->setIcon(zoomFitIcon());
    zoomFitButton->setToolTip("Fit preview");
    zoomFitButton->setAccessibleName("Fit preview");
    ui->previewControlsLayout->addWidget(zoomFitButton);
    QObject::connect(zoomFitButton, SIGNAL(clicked()), this, SLOT(ZoomFit()));

    QCheckBox *overlayCheck = new QCheckBox("Overlay", this);
    overlayCheck->setChecked(true);
    overlayCheck->setToolTip("Show or hide drawing vertices");
    ui->previewControlsLayout->addWidget(overlayCheck);
    QObject::connect(overlayCheck, SIGNAL(toggled(bool)), this, SLOT(OverlayEnabledChanged(bool)));

    QCheckBox *gridCheck = new QCheckBox("Grid", this);
    gridCheck->setChecked(true);
    ui->previewControlsLayout->addWidget(gridCheck);
    QObject::connect(gridCheck, SIGNAL(toggled(bool)), this, SLOT(GridEnabledChanged(bool)));

    QLabel *stepLabel = new QLabel("Step", this);
    ui->previewControlsLayout->addWidget(stepLabel);

    QDoubleSpinBox *gridStep = new QDoubleSpinBox(this);
    gridStep->setDecimals(2);
    gridStep->setRange(0.05, 10.0);
    gridStep->setSingleStep(0.05);
    gridStep->setSuffix(" cm");
    gridStep->setValue(0.5);
    ui->previewControlsLayout->addWidget(gridStep);
    QObject::connect(gridStep, SIGNAL(valueChanged(double)), this, SLOT(GridStepChanged(double)));

    QCheckBox *arcPolarCheck = new QCheckBox("Polar arc", this);
    arcPolarCheck->setToolTip("Use a polar grid while drawing arcs");
    ui->previewControlsLayout->addWidget(arcPolarCheck);
    QObject::connect(arcPolarCheck, SIGNAL(toggled(bool)), this, SLOT(ArcPolarGridChanged(bool)));

    QLabel *angleLabel = new QLabel("Angle", this);
    ui->previewControlsLayout->addWidget(angleLabel);

    QDoubleSpinBox *arcAngle = new QDoubleSpinBox(this);
    arcAngle->setDecimals(0);
    arcAngle->setRange(1, 180);
    arcAngle->setSingleStep(5);
    arcAngle->setSuffix(" deg");
    arcAngle->setValue(15);
    ui->previewControlsLayout->addWidget(arcAngle);
    QObject::connect(arcAngle, SIGNAL(valueChanged(double)), this, SLOT(ArcPolarAngleChanged(double)));

    QLabel *dpiLabel = new QLabel("DPI", this);
    ui->previewControlsLayout->addWidget(dpiLabel);

    QDoubleSpinBox *dpiSpin = new QDoubleSpinBox(this);
    dpiSpin->setDecimals(0);
    dpiSpin->setRange(72, 600);
    dpiSpin->setSingleStep(24);
    dpiSpin->setValue(PdfImageProvider::Instance.resolution());
    ui->previewControlsLayout->addWidget(dpiSpin);
    QObject::connect(dpiSpin, SIGNAL(valueChanged(double)), this, SLOT(RenderResolutionChanged(double)));

    ui->previewControlsLayout->addStretch();
}

void MainWindow::addBeamerToolBar()
{
    QToolBar *toolBar = addToolBar("Beamer");
    toolBar->setObjectName("tlbBeamerQt");
    toolBar->setMovable(true);
    toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolBar->setIconSize(QSize(16, 16));

    beamerModeCheck = new QCheckBox("Beamer mode", this);
    beamerModeCheck->setToolTip("Compile the TikZ source inside a single Beamer frame and preview overlay pages");
    toolBar->addWidget(beamerModeCheck);
    QObject::connect(beamerModeCheck, SIGNAL(toggled(bool)), this, SLOT(BeamerModeChanged(bool)));

    beamerAllNodesCheck = new QCheckBox("All nodes", this);
    beamerAllNodesCheck->setToolTip("Show all editable nodes in Beamer mode, ignoring overlay timing");
    toolBar->addWidget(beamerAllNodesCheck);
    QObject::connect(beamerAllNodesCheck, SIGNAL(toggled(bool)), this, SLOT(ShowAllBeamerNodesChanged(bool)));

    toolBar->addSeparator();

    beamerPreviousButton = new QPushButton(this);
    beamerPreviousButton->setIcon(QIcon(":/icons/images/16x16/actions/go-previous.png"));
    beamerPreviousButton->setToolTip("Previous Beamer page");
    beamerPreviousButton->setAccessibleName("Previous Beamer page");
    toolBar->addWidget(beamerPreviousButton);
    QObject::connect(beamerPreviousButton, SIGNAL(clicked()), this, SLOT(ShowPreviousBeamerPage()));

    toolBar->addWidget(new QLabel("Page:", this));

    beamerPageLabel = new QLabel("0/0", this);
    beamerPageLabel->setMinimumWidth(44);
    beamerPageLabel->setAlignment(Qt::AlignCenter);
    beamerPageLabel->setToolTip("Current Beamer page / total pages");
    toolBar->addWidget(beamerPageLabel);

    beamerNextButton = new QPushButton(this);
    beamerNextButton->setIcon(QIcon(":/icons/images/16x16/actions/go-next.png"));
    beamerNextButton->setToolTip("Next Beamer page");
    beamerNextButton->setAccessibleName("Next Beamer page");
    toolBar->addWidget(beamerNextButton);
    QObject::connect(beamerNextButton, SIGNAL(clicked()), this, SLOT(ShowNextBeamerPage()));

    updateBeamerPageControls();
}

void MainWindow::addWysiwygToolBar()
{
    addToolBarBreak(Qt::TopToolBarArea);
    QToolBar *toolBar = addToolBar("WYSIWYG Tools");
    toolBar->setObjectName("tlbWysiwygToolsQt");
    toolBar->setMovable(true);
    toolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolBar->setIconSize(QSize(16, 16));

    QActionGroup *toolGroup = new QActionGroup(this);
    toolGroup->setExclusive(true);

    moveToolAction = addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/base_cursor.png"), "Select/Move", TOOL_MOVE,
                                    "Select and move tool. Select vertices, use area selection, and move selected vertices.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/bmpvert.png"), "Node", TOOL_NODE,
                   "Node tool. Creates nodes using the selected node style.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/edge.png"), "Edge", TOOL_EDGE,
                   "Edge tool. Connects nodes or coordinates by edges.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/path.png"), "Path", TOOL_PATH,
                   "Path tool. Creates a path of straight lines.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/Smooth.png"), "Smooth", TOOL_SMOOTH,
                   "Smooth curve tool. Creates a TikZ plot[smooth,tension=.7] coordinates curve. Double click closes it as smooth cycle.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/Bezier.png"), "Bezier", TOOL_BEZIER,
                   "Bezier tool. Click a start point, two control points, then an endpoint. Right click finishes.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/Rectangle.png"), "Rect", TOOL_RECTANGLE,
                   "Rectangle tool. Creates a rectangle. Ctrl constrains to square in the original tool.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/Ellipse.png"), "Ellipse", TOOL_ELLIPSE,
                   "Ellipse tool. Creates an ellipse. Ctrl constrains to circle in the original tool.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/arc.png"), "Arc/Pie", TOOL_ARC,
                   "Arc/Pie tool. Click center, start, and end point. Hold Ctrl on the end point to close as pie.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/arcedit.png"), "Arc Edit", TOOL_ARC_EDIT,
                   "Arc/Pie editing tool. Drag arc points to update radius and angle.");
    addWysiwygTool(toolBar, toolGroup, QIcon(":/wysiwyg/images/wysiwyg/grid.png"), "Grid Tool", TOOL_GRID,
                   "Grid tool. Draws a TikZ grid command.");

    moveToolAction->setChecked(true);
    QObject::connect(toolGroup, SIGNAL(triggered(QAction*)), this, SLOT(WysiwygToolSelected(QAction*)));

    toolBar->addSeparator();
    toolBar->addWidget(new QLabel("Node style:", this));

    QComboBox *nodeStyles = new QComboBox(this);
    nodeStyles->setObjectName("cmbNodeStylesQt");
    nodeStyles->setEditable(true);
    nodeStyles->setMinimumWidth(120);
    nodeStyles->addItems(QStringList() << "" << "draw" << "fill" << "circle" << "rectangle");
    toolBar->addWidget(nodeStyles);
    QObject::connect(nodeStyles, SIGNAL(editTextChanged(QString)), this, SLOT(NodeStyleChanged(QString)));
    QObject::connect(nodeStyles, SIGNAL(currentTextChanged(QString)), this, SLOT(NodeStyleChanged(QString)));

    QToolButton *clearNode = new QToolButton(this);
    clearNode->setText("x");
    clearNode->setToolTip("Clear node style");
    toolBar->addWidget(clearNode);
    QObject::connect(clearNode, SIGNAL(clicked()), this, SLOT(ClearNodeStyle()));

    toolBar->addWidget(new QLabel("Edge style:", this));

    QComboBox *edgeStyles = new QComboBox(this);
    edgeStyles->setObjectName("cmbEdgeStylesQt");
    edgeStyles->setEditable(true);
    edgeStyles->setMinimumWidth(120);
    edgeStyles->addItems(QStringList() << "" << "->" << "<-" << "<->" << "dashed" << "thick");
    toolBar->addWidget(edgeStyles);
    QObject::connect(edgeStyles, SIGNAL(editTextChanged(QString)), this, SLOT(EdgeStyleChanged(QString)));
    QObject::connect(edgeStyles, SIGNAL(currentTextChanged(QString)), this, SLOT(EdgeStyleChanged(QString)));

    QToolButton *clearEdge = new QToolButton(this);
    clearEdge->setText("x");
    clearEdge->setToolTip("Clear edge style");
    toolBar->addWidget(clearEdge);
    QObject::connect(clearEdge, SIGNAL(clicked()), this, SLOT(ClearEdgeStyle()));

    toolBar->addSeparator();

    QAction *polarAction = toolBar->addAction(QIcon(":/wysiwyg/images/wysiwyg/radial.png"), "Polar");
    polarAction->setCheckable(true);
    polarAction->setToolTip("Use polar coordinates for newly placed nodes.");

    QComboBox *modifier = new QComboBox(this);
    modifier->setToolTip("Coordinate mode for newly placed nodes: absolute, + relative without changing current point, or ++ relative changing current point.");
    modifier->addItems(QStringList() << "abs" << "+" << "++");
    modifier->setMaximumWidth(60);
    toolBar->addWidget(modifier);
    QObject::connect(modifier, SIGNAL(currentTextChanged(QString)), this, SLOT(CoordinateModifierChanged(QString)));
}

void MainWindow::addEditorActions()
{
    ui->mainToolBar->addSeparator();

    QAction *commentAction = new QAction(textIcon("%"), "Comment", this);
    commentAction->setToolTip("Comment or uncomment selected lines");
    commentAction->setShortcut(QKeySequence("Ctrl+/"));
    ui->mainToolBar->addAction(commentAction);
    addAction(commentAction);
    QObject::connect(commentAction, SIGNAL(triggered()), ui->txtCode, SLOT(toggleCommentSelection()));

    QAction *findAction = new QAction("Find", this);
    findAction->setShortcut(QKeySequence::Find);
    findAction->setShortcutContext(Qt::ApplicationShortcut);
    addAction(findAction);
    QObject::connect(findAction, SIGNAL(triggered()), this, SLOT(ShowFindBar()));

    QAction *findNextAction = new QAction("Find Next", this);
    findNextAction->setShortcut(QKeySequence::FindNext);
    findNextAction->setShortcutContext(Qt::ApplicationShortcut);
    addAction(findNextAction);
    QObject::connect(findNextAction, SIGNAL(triggered()), this, SLOT(FindNext()));

    QAction *findPreviousAction = new QAction("Find Previous", this);
    findPreviousAction->setShortcut(QKeySequence::FindPrevious);
    findPreviousAction->setShortcutContext(Qt::ApplicationShortcut);
    addAction(findPreviousAction);
    QObject::connect(findPreviousAction, SIGNAL(triggered()), this, SLOT(FindPrevious()));
}

void MainWindow::addFindBar()
{
    findToolBar = addToolBar("Find");
    findToolBar->setObjectName("tlbFindQt");
    findToolBar->setMovable(false);
    findToolBar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    findToolBar->addWidget(new QLabel("Find:", this));
    findEdit = new QLineEdit(this);
    findEdit->setClearButtonEnabled(true);
    findEdit->setPlaceholderText("Search in TikZ source");
    findEdit->setMinimumWidth(260);
    findToolBar->addWidget(findEdit);
    QObject::connect(findEdit, SIGNAL(textChanged(QString)), this, SLOT(FindTextChanged(QString)));
    QObject::connect(findEdit, SIGNAL(returnPressed()), this, SLOT(FindNext()));

    QAction *previous = findToolBar->addAction("Previous");
    previous->setShortcut(QKeySequence::FindPrevious);
    QObject::connect(previous, SIGNAL(triggered()), this, SLOT(FindPrevious()));

    QAction *next = findToolBar->addAction("Next");
    next->setShortcut(QKeySequence::FindNext);
    QObject::connect(next, SIGNAL(triggered()), this, SLOT(FindNext()));

    QAction *close = findToolBar->addAction("Close");
    close->setShortcut(QKeySequence(Qt::Key_Escape));
    QObject::connect(close, SIGNAL(triggered()), this, SLOT(HideFindBar()));

    findToolBar->hide();
}

void MainWindow::addSnippetsPanel()
{
    QWidget *tab = ui->tabWidget->widget(0);
    if (!tab)
        return;

    QVBoxLayout *layout = new QVBoxLayout(tab);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    snippetFilter = new QLineEdit(tab);
    snippetFilter->setPlaceholderText("Filter snippets");
    snippetFilter->setClearButtonEnabled(true);
    layout->addWidget(snippetFilter);

    snippetList = new QTreeWidget(tab);
    snippetList->setHeaderHidden(true);
    snippetList->setRootIsDecorated(true);
    snippetList->setAlternatingRowColors(true);
    snippetList->setContextMenuPolicy(Qt::CustomContextMenu);
    snippetList->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(snippetList, 3);

    snippetPreview = new QPlainTextEdit(tab);
    snippetPreview->setReadOnly(true);
    snippetPreview->setMaximumHeight(130);
    snippetPreview->setLineWrapMode(QPlainTextEdit::NoWrap);
    layout->addWidget(snippetPreview, 1);

    QObject::connect(snippetFilter, SIGNAL(textChanged(QString)), this, SLOT(FilterSnippets(QString)));
    QObject::connect(snippetList, SIGNAL(itemDoubleClicked(QTreeWidgetItem*,int)), this, SLOT(InsertSnippet(QTreeWidgetItem*,int)));
    QObject::connect(snippetList, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *current) {
        if (!snippetPreview)
            return;
        if (!isSnippetRow(current)) {
            snippetPreview->clear();
            return;
        }

        QString text = current->data(0, SnippetCodeRole).toString();
        QString description = current->data(0, DescriptionRole).toString();
        QString sample = current->data(0, SampleCodeRole).toString();
        QString dependencies = current->data(0, DependenciesRole).toString();
        QStringList parts;
        if (!description.trimmed().isEmpty())
            parts << description.trimmed();
        if (!dependencies.trimmed().isEmpty())
            parts << "Needs: " + dependencies.trimmed();
        if (!text.trimmed().isEmpty())
            parts << text;
        if (!sample.trimmed().isEmpty())
            parts << "Sample:\n" + sample;
        snippetPreview->setPlainText(parts.join("\n\n"));
    });

    QObject::connect(snippetList, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTreeWidgetItem *item = snippetList ? snippetList->itemAt(pos) : 0;
        if (!isSnippetRow(item))
            return;

        QMenu menu(this);
        QAction *insertSnippet = menu.addAction("Insert Snippet");
        QAction *insertSample = menu.addAction("Insert full Code Sample");
        QAction *insertDependencies = menu.addAction("Insert Dependencies");
        QAction *insertAsStyle = menu.addAction("Insert as TikZ style");
        QAction *useStyle = menu.addAction("Use style with WYSIWYG tools");
        QAction *chosen = menu.exec(snippetList->viewport()->mapToGlobal(pos));
        if (!chosen)
            return;

        QString code;
        if (chosen == insertSnippet) {
            code = item->data(0, SnippetCodeRole).toString();
        } else if (chosen == insertSample) {
            code = item->data(0, SampleCodeRole).toString();
        } else if (chosen == insertDependencies) {
            QString dependencies = item->data(0, DependenciesRole).toString().trimmed();
            if (!dependencies.isEmpty())
                code = "\\usetikzlibrary{" + dependencies + "}\n";
        } else if (chosen == insertAsStyle) {
            insertSnippetAsTikzStyle(item);
            return;
        } else if (chosen == useStyle) {
            useSnippetStyle(item);
            return;
        }

        if (!code.isEmpty()) {
            insertSnippetCode(code);
            StatusMessage("Inserted snippet: " + item->data(0, NameRole).toString(), false);
            scheduleRecompile();
        }
    });

    QStringList candidates;
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath("Editor/TheSnippets.xml");
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath("../TikzEdt/Editor/TheSnippets.xml");
#ifdef TIKZEDT_REPO_DIR
    candidates << QDir(QStringLiteral(TIKZEDT_REPO_DIR)).filePath("TikzEdt/Editor/TheSnippets.xml");
#endif
    candidates << QDir(QDir::currentPath()).filePath("TikzEdt/Editor/TheSnippets.xml");
    candidates << QDir(QDir::currentPath()).filePath("TikzEdtQt/Editor/TheSnippets.xml");

    bool loaded = false;
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate)) {
            loaded = loadSnippetsFromFile(candidate);
            if (loaded)
                break;
        }
    }

    if (!loaded) {
        addSnippet("Basic", QString(), "TikZ picture", "Minimal tikzpicture environment",
                   "\\begin{tikzpicture}\n\\draw (0,0) -- (1,1);\n\\end{tikzpicture}",
                   QString(), QString(), QString(), QString());
        StatusMessage("Snippet XML not found; loaded fallback snippets.", true);
    }
}

bool MainWindow::loadSnippetsFromFile(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QDomDocument document;
    QString errorMessage;
    int errorLine = 0;
    int errorColumn = 0;
    if (!document.setContent(&file, &errorMessage, &errorLine, &errorColumn)) {
        StatusMessage(QString("Cannot read snippets XML at line %1, column %2: %3")
                      .arg(errorLine).arg(errorColumn).arg(errorMessage), true);
        return false;
    }

    QDomNodeList rows = document.elementsByTagName("SnippetsTable");
    for (int i = 0; i < rows.count(); ++i) {
        QDomElement row = rows.at(i).toElement();
        addSnippet(snippetChildText(row, "Category"),
                   snippetChildText(row, "ID"),
                   snippetChildText(row, "Name"),
                   normalizeSnippetText(snippetChildText(row, "Description")),
                   normalizeSnippetText(snippetChildText(row, "SnippetCode")),
                   normalizeSnippetText(snippetChildText(row, "SampleCode")),
                   normalizeSnippetText(snippetChildText(row, "Dependencies")),
                   normalizeSnippetText(snippetChildText(row, "NodeStyle")),
                   normalizeSnippetText(snippetChildText(row, "EdgeStyle")));
    }

    if (snippetList) {
        snippetList->sortItems(0, Qt::AscendingOrder);
        for (int i = 0; i < snippetList->topLevelItemCount(); ++i)
            snippetList->topLevelItem(i)->setExpanded(false);
    }
    StatusMessage("Loaded " + QString::number(rows.count()) + " snippets from " + fileName, false);
    return rows.count() > 0;
}

void MainWindow::addSnippet(const QString &category,
                            const QString &id,
                            const QString &name,
                            const QString &description,
                            const QString &code,
                            const QString &sampleCode,
                            const QString &dependencies,
                            const QString &nodeStyle,
                            const QString &edgeStyle)
{
    if (!snippetList || name.trimmed().isEmpty())
        return;

    QString categoryName = category.trimmed().isEmpty() ? "Other" : category.trimmed();
    QTreeWidgetItem *categoryItem = 0;
    for (int i = 0; i < snippetList->topLevelItemCount(); ++i) {
        QTreeWidgetItem *candidate = snippetList->topLevelItem(i);
        if (candidate->text(0) == categoryName) {
            categoryItem = candidate;
            break;
        }
    }
    if (!categoryItem) {
        categoryItem = new QTreeWidgetItem(snippetList);
        categoryItem->setText(0, categoryName);
        categoryItem->setFlags(categoryItem->flags() & ~Qt::ItemIsSelectable);
        QFont font = categoryItem->font(0);
        font.setBold(true);
        categoryItem->setFont(0, font);
    }

    QTreeWidgetItem *item = new QTreeWidgetItem(categoryItem);
    item->setText(0, QString());
    item->setData(0, SnippetCodeRole, code);
    item->setData(0, NameRole, name.trimmed());
    item->setData(0, DescriptionRole, description);
    item->setData(0, CategoryRole, categoryName);
    item->setData(0, SampleCodeRole, sampleCode);
    item->setData(0, DependenciesRole, dependencies);
    item->setData(0, NodeStyleRole, nodeStyle);
    item->setData(0, EdgeStyleRole, edgeStyle);
    item->setData(0, IdRole, id.trimmed());
    item->setData(0, SearchTextRole, QStringList() << name << categoryName << description << code << sampleCode << dependencies << nodeStyle << edgeStyle);

    QString tooltip = "<b>" + name.toHtmlEscaped() + "</b>";
    if (!description.trimmed().isEmpty())
        tooltip += "<br>" + description.toHtmlEscaped();
    if (!dependencies.trimmed().isEmpty())
        tooltip += "<br><i>Needs: " + dependencies.toHtmlEscaped() + "</i>";
    if (!code.trimmed().isEmpty())
        tooltip += "<pre>" + code.toHtmlEscaped() + "</pre>";
    item->setToolTip(0, tooltip);

    QWidget *row = new QWidget(snippetList);
    QHBoxLayout *rowLayout = new QHBoxLayout(row);
    rowLayout->setContentsMargins(4, 2, 4, 2);
    rowLayout->setSpacing(5);

    QLabel *thumb = new QLabel(row);
    thumb->setFixedSize(64, 56);
    thumb->setAlignment(Qt::AlignCenter);
    QString thumbnail = snippetThumbnailPath(id.trimmed());
    if (!thumbnail.isEmpty()) {
        QPixmap pixmap(thumbnail);
        if (!pixmap.isNull())
            thumb->setPixmap(pixmap.scaled(62, 54, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    rowLayout->addWidget(thumb);

    rowLayout->addStretch(1);

    bool hasStyle = !nodeStyle.trimmed().isEmpty() || !edgeStyle.trimmed().isEmpty();
    QToolButton *styleButton = new QToolButton(row);
    styleButton->setText("S");
    styleButton->setToolTip("Insert as \\tikzstyle{...} command");
    styleButton->setAutoRaise(true);
    styleButton->setVisible(hasStyle);
    rowLayout->addWidget(styleButton);
    QObject::connect(styleButton, &QToolButton::clicked, this, [this, item]() {
        insertSnippetAsTikzStyle(item);
    });

    QToolButton *useStyleButton = new QToolButton(row);
    useStyleButton->setIcon(QIcon(":/icons/images/16x16/actions/media-playback-start.png"));
    useStyleButton->setToolTip("Use this style with WYSIWYG tools\nCtrl adds to the current style");
    useStyleButton->setAutoRaise(true);
    useStyleButton->setVisible(hasStyle);
    rowLayout->addWidget(useStyleButton);
    QObject::connect(useStyleButton, &QToolButton::clicked, this, [this, item]() {
        useSnippetStyle(item);
    });

    snippetList->setItemWidget(item, 0, row);
}

void MainWindow::insertSnippetCode(const QString &code)
{
    if (code.isEmpty())
        return;

    QTextCursor cursor = ui->txtCode->textCursor();
    cursor.insertText(code);
    ui->txtCode->setTextCursor(cursor);
    ui->txtCode->setFocus();
}

void MainWindow::insertSnippetAsTikzStyle(QTreeWidgetItem *item)
{
    if (!isSnippetRow(item))
        return;

    QString code;
    QString nodeStyle = item->data(0, NodeStyleRole).toString().trimmed();
    QString edgeStyle = item->data(0, EdgeStyleRole).toString().trimmed();
    if (!nodeStyle.isEmpty())
        code += "\\tikzstyle{mynodestyle} = [" + nodeStyle + "]\n";
    if (!edgeStyle.isEmpty())
        code += "\\tikzstyle{myedgestyle} = [" + edgeStyle + "]\n";
    if (code.isEmpty())
        return;

    insertSnippetCode(code);
    StatusMessage("Inserted style from snippet: " + item->data(0, NameRole).toString(), false);
    scheduleRecompile();
}

void MainWindow::useSnippetStyle(QTreeWidgetItem *item)
{
    if (!isSnippetRow(item))
        return;

    QString nodeStyle = item->data(0, NodeStyleRole).toString().trimmed();
    QString edgeStyle = item->data(0, EdgeStyleRole).toString().trimmed();
    bool append = QApplication::keyboardModifiers() & Qt::ControlModifier;
    if (!nodeStyle.isEmpty()) {
        QList<QComboBox*> combos = findChildren<QComboBox*>("cmbNodeStylesQt");
        if (!combos.isEmpty()) {
            QString current = append && !combos.first()->currentText().trimmed().isEmpty()
                    ? combos.first()->currentText().trimmed() + "," + nodeStyle
                    : nodeStyle;
            combos.first()->setEditText(current);
            pic->setNodeStyle(current);
        }
    }
    if (!edgeStyle.isEmpty()) {
        QList<QComboBox*> combos = findChildren<QComboBox*>("cmbEdgeStylesQt");
        if (!combos.isEmpty()) {
            QString current = append && !combos.first()->currentText().trimmed().isEmpty()
                    ? combos.first()->currentText().trimmed() + "," + edgeStyle
                    : edgeStyle;
            combos.first()->setEditText(current);
            pic->setEdgeStyle(current);
        }
    }
    StatusMessage("Using snippet style: " + item->data(0, NameRole).toString(), false);
}

QString MainWindow::snippetThumbnailPath(const QString &id) const
{
    if (id.isEmpty())
        return QString();

    QString fileName = id + ".png";
    QStringList candidates;
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath("Snippets/img/" + fileName);
    candidates << QDir(QCoreApplication::applicationDirPath()).filePath("images/snippets/img/" + fileName);
#ifdef TIKZEDT_REPO_DIR
    candidates << QDir(QStringLiteral(TIKZEDT_REPO_DIR)).filePath("TikzEdtQt/images/snippets/img/" + fileName);
#endif
    candidates << QDir(QDir::currentPath()).filePath("TikzEdtQt/images/snippets/img/" + fileName);

    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return QString();
}

QAction *MainWindow::addWysiwygTool(QToolBar *toolBar, QActionGroup *group, const QIcon &icon, const QString &text,
                                    WysiwygToolType tool, const QString &toolTip)
{
    QAction *action = toolBar->addAction(icon, text);
    action->setCheckable(true);
    action->setData(static_cast<int>(tool));
    action->setToolTip(toolTip);
    group->addAction(action);
    return action;
}

void MainWindow::applyPreviewFit()
{
    if (pic->sceneRect().isEmpty())
        return;

    ui->imgView->resetTransform();
    ui->imgView->fitInView(pic->sceneRect(), Qt::KeepAspectRatio);
    pic->rebuildOverlay();
}

Qt::CursorShape MainWindow::previewCursorShape() const
{
    if (currentWysiwygTool == TOOL_EDGE)
        return Qt::UpArrowCursor;
    if (currentWysiwygTool == TOOL_NODE
            || currentWysiwygTool == TOOL_PATH
            || currentWysiwygTool == TOOL_RECTANGLE
            || currentWysiwygTool == TOOL_ELLIPSE
            || currentWysiwygTool == TOOL_ARC
            || currentWysiwygTool == TOOL_ARC_EDIT
            || currentWysiwygTool == TOOL_GRID)
        return Qt::CrossCursor;
    return Qt::ArrowCursor;
}

void MainWindow::applyPreviewCursor()
{
    QCursor cursor(previewCursorShape());
    ui->imgView->setCursor(cursor);
    ui->imgView->viewport()->setCursor(cursor);
}

void MainWindow::scheduleRecompile()
{
    recompileTimer.start();
}

void MainWindow::updateBeamerPageControls(int currentPage, int pageCount)
{
    if (currentPage < 0)
        currentPage = PdfImageProvider::Instance.pageCount() > 0
                ? PdfImageProvider::Instance.currentPage() + 1
                : 0;
    if (pageCount < 0)
        pageCount = PdfImageProvider::Instance.pageCount();

    bool enabled = beamerModeCheck && beamerModeCheck->isChecked() && pageCount > 0;
    if (beamerAllNodesCheck)
        beamerAllNodesCheck->setEnabled(beamerModeCheck && beamerModeCheck->isChecked());
    if (beamerPageLabel)
        beamerPageLabel->setText(QString::number(currentPage) + "/" + QString::number(pageCount));
    if (beamerPreviousButton)
        beamerPreviousButton->setEnabled(enabled && currentPage > 1);
    if (beamerNextButton)
        beamerNextButton->setEnabled(enabled && currentPage < pageCount);
}
