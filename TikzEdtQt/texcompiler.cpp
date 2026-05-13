#include "texcompiler.h"
#include "teglobals.h"

namespace {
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

TexCompiler::TexCompiler(QObject *parent) :
    QObject(parent)
{
    QObject::connect(&process, SIGNAL(finished(int, QProcess::ExitStatus)),
                     this, SLOT(processFinished(int, QProcess::ExitStatus) ) );
    QObject::connect(&process, SIGNAL(started()),
                             this, SLOT(processStarted() ) );
    QObject::connect(&process, SIGNAL(readyReadStandardError()),
                             this, SLOT(processReadyErr() ) );
    QObject::connect(&process, SIGNAL(readyReadStandardOutput()),
                             this, SLOT(processReadyStd() ) );
    QObject::connect(&process, SIGNAL(error(QProcess::ProcessError )),
                             this, SLOT(processError(QProcess::ProcessError ) ) );

}

 TexCompiler TexCompiler::Instance(0);
 CompileJob TexCompiler::PrecompileHeadersJob("", "PRECOMPILE_HEADERS");

void TexCompiler::processError(QProcess::ProcessError error)
{

    emit statusMessage("Error on running Tex: "+QString::number(error), true);
    emit processRunningChanged(false);
}

void TexCompiler::processReadyErr()
{

    //emit statusMessage(process.readAllStandardError(), true);
}
void TexCompiler::processReadyStd()
{

    //emit statusMessage(process.readAllStandardError(), false);
}

void TexCompiler::processFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    bool ok = exitCode == 0 && exitStatus == QProcess::NormalExit;
    currentResult.succeeded = ok;
    emit statusMessage("Process finished "+QString::number(exitCode), !ok);

    QString output(process.readAllStandardOutput());
    QString errorOutput(process.readAllStandardError());
    if (!errorOutput.isEmpty())
        output += "\n\n[stderr]\n" + errorOutput;

    currentResult.TexOutput = output;
    emit compilationComplete(currentResult);
    emit processRunningChanged(false);
    startPendingJob();
}

void TexCompiler::processStarted()
{
    emit statusMessage("Process started", false);

}

void TexCompiler::compile(CompileJob job)
{
    emit statusMessage("Compile job received", false);

    pendingJob = job;
    pendingJob.job_id = ++jobId;
    startPendingJob();

}

void TexCompiler::stop()
{
    if (process.state() == QProcess::NotRunning)
        return;

    process.kill();
    emit statusMessage("Compilation stopped.", true);
    emit processRunningChanged(false);
}

QString TexCompiler::buildTexDocument(const QString &code, bool beamerMode) const
{
    if (code.contains("\\documentclass") || code.contains("\\begin{document}"))
        return code;

    if (beamerMode) {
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

    return TEGlobals::Instance.getTexPreamble()
            + "\n\\begin{document}\n"
            + code
            + "\n\\end{document}\n";
}

void TexCompiler::compileHeaders()
{

    QString pchPath = TEGlobals::Instance.getPrecompiledHeaderPath()+".tex";
    //process.setWorkingDirectory(TEGlobals::Instance.getSettingsDirectory());
    //QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    //env.insert("PATH", env.value("PATH") + ":/usr/texbin");
    //process.setProcessEnvironment(env);
    QFile file(pchPath);
    if (file.open(QIODevice::ReadWrite))
    {
        emit statusMessage("Generating precompiled headers...", false);
        QTextStream stream(&file);
        stream << TEGlobals::Instance.getTexPreamble() << Qt::endl;
        file.close();

        //emit processRunningChanged(true);

        //bname=\"$JOBNAME$\" \"&pdflatex $FILENAME$\\dump\" "; } set { }  }

        //string pchArgs = CompilerSettings.Instance.PrecompiledHeaderCompileCommand;
        //texProcess.StartInfo.Arguments = pchArgs.Replace("$JOBNAME$", job.name).Replace("$FILENAME$", System.IO.Path.GetFileName(job.path));

        QProcess::startDetached("/bin/bash",QStringList() << "make_headers.sh", TEGlobals::Instance.getSettingsDirectory());
        //QProcess::startDetached("/bin/bash");
        //QProcess::startDetached("make_headers.sh",QStringList(), TEGlobals::Instance.getSettingsDirectory());
    }
    else
    {
        emit statusMessage("Error: cannot write to precompiled headers file...", true);

    }
}

void TexCompiler::startPendingJob()
{
    if (pendingJob.job_id != currentJob.job_id
            && process.state() == QProcess::NotRunning)
    {
        currentJob = pendingJob;
        currentResult.job = currentJob;

        // Precompile headers, or normal job?
        if (currentJob.file == PrecompileHeadersJob.file)
        {
            emit statusMessage("Generating precompiled headers..", false);
            QString pchPath = TEGlobals::Instance.getPrecompiledHeaderPath()+".tex";
            QString jobName = TEGlobals::Instance.getPrecompiledHeaderName();
            process.setWorkingDirectory(TEGlobals::Instance.getSettingsDirectory());
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("PATH", env.value("PATH") + ":/usr/texbin");
            process.setProcessEnvironment(env);
            QFile file(pchPath);
            if (file.open(QIODevice::ReadWrite))
            {
                QTextStream stream(&file);
                stream << TEGlobals::Instance.getTexPreamble() << Qt::endl;
                file.close();

                emit processRunningChanged(true);

                //bname=\"$JOBNAME$\" \"&pdflatex $FILENAME$\\dump\" "; } set { }  }

                //string pchArgs = CompilerSettings.Instance.PrecompiledHeaderCompileCommand;
                //texProcess.StartInfo.Arguments = pchArgs.Replace("$JOBNAME$", job.name).Replace("$FILENAME$", System.IO.Path.GetFileName(job.path));

                QStringList args;
                args << "-ini"
                     <<"-jobname=\""+ jobName +"\""
                     << "&/usr/texbin/pdflatex "+pchPath+"\\dump";


                //process.start(TEGlobals::Instance.getPdfLatexPath(), args);
                process.start("sh", QStringList() <<
                              TEGlobals::appendPath(
                            TEGlobals::Instance.getSettingsDirectory(),
                                  "make_headers.sh") );
                //QProcess::startDetached(TEGlobals::Instance.getPdfLatexPath(), args);
                emit statusMessage("Running pdflatex "+args.join(" "), false);
            }
            else
            {
                emit statusMessage("Error: Cannot open precompiled header file "+pchPath+" for writing.", true);

            }

        }
        else
        {
            // save code to temp file
            QString tempPath(TEGlobals::appendPath( QDir::tempPath(),(QString)"tetemp.tex"));

            currentResult.outFile = TEGlobals::appendPath( QDir::tempPath(),(QString)"tetemp.pdf");
            currentResult.succeeded = false;
            QFile::remove(currentResult.outFile);

            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert("PATH", env.value("PATH") + ":/usr/texbin");
            process.setProcessEnvironment(env);
            process.setWorkingDirectory(QDir::tempPath());

            QFile file(tempPath);
            if (file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream stream(&file);
                stream << buildTexDocument(currentJob.code, currentJob.beamerMode);
                file.close();

                emit processRunningChanged(true);
                QStringList args;
                args << "-interaction=nonstopmode"
                     << "-halt-on-error"
                     << tempPath;
                process.start(TEGlobals::Instance.getPdfLatexPath(), args);
                emit statusMessage("Running pdflatex "+args.join(" "), false);
            }
            else
            {
                emit statusMessage("Error: Cannot open file "+tempPath+" for writing.", true);
            }
        }
    }
}
