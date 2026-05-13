#include "mainwindow.h"
#include "texcompiler.h"
#include "pdfimageprovider.h"
#include "teglobals.h"
#include <QApplication>
#include <QFileInfo>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    MainWindow w;

    // wire up signals
    QObject::connect(&TexCompiler::Instance, SIGNAL(statusMessage(QString, bool)),
            &w, SLOT(StatusMessage(QString,bool)) );
    QObject::connect(&TexCompiler::Instance, SIGNAL(compilationComplete(CompilationResult)),
            &w, SLOT(CompilationComplete(CompilationResult)) );
    QObject::connect(&PdfImageProvider::Instance, SIGNAL(statusMessage(QString, bool)),
            &w, SLOT(StatusMessage(QString,bool)) );
    QObject::connect(&TexCompiler::Instance, SIGNAL(compilationComplete(CompilationResult)),
            &PdfImageProvider::Instance, SLOT(pdfReady(CompilationResult)) );

    w.show();
    w.StatusMessage("Welcome to TikzEqt", false);
    w.StatusMessage("Application directory is "+TEGlobals::Instance.getAppDirectory(), false);
    w.StatusMessage("Settings directory is "+TEGlobals::Instance.getSettingsDirectory(), false);
    if (argc > 1 && QFileInfo::exists(QString::fromLocal8Bit(argv[1])))
        w.openFileFromPath(QString::fromLocal8Bit(argv[1]));
    QTimer::singleShot(0, &w, SLOT(ScheduleRecompile()));
    return a.exec();
}
