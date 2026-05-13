#ifndef PDFIMAGEPROVIDER_H
#define PDFIMAGEPROVIDER_H

#include <poppler-qt5.h>

#include <QObject>
#include <QPixmap>
#include "texcompiler.h"

class PdfImageProvider : public QObject
{
    Q_OBJECT
public:
    explicit PdfImageProvider(QObject *parent = 0);
    ~PdfImageProvider();
    Poppler::Document *document();
    qreal resolution() const;
    int currentPage() const;
    int pageCount() const;

    static PdfImageProvider Instance;

signals:
    void pixmapReady(const QPixmap &pixmap);
    void pageChanged(int currentPage, int pageCount);
    void statusMessage(QString text, bool isError);

public slots:
    bool setDocument(const QString &filePath);
    void setResolution(qreal resolution);
    void setDocumentId(int id);
    void pdfReady(CompilationResult res);
    void showPage(int page = -1);
    void showNextPage();
    void showPreviousPage();

protected:
    void render();

    Poppler::Document *doc;
    qreal theresolution;
    int document_id;
    int current_page;
};

#endif // PDFIMAGEPROVIDER_H
