#include "pdfimageprovider.h"
#include <QImage>
#include <QFileInfo>


PdfImageProvider PdfImageProvider::Instance;

PdfImageProvider::PdfImageProvider(QObject *parent) :
    QObject(parent)
{
    doc = 0;
    theresolution=360;
    document_id = 0;
    current_page = 0;
}

PdfImageProvider::~PdfImageProvider()
{
    delete doc;
}

Poppler::Document *PdfImageProvider::document()
{
    return doc;
}

qreal PdfImageProvider::resolution() const
{
    return theresolution;
}

int PdfImageProvider::currentPage() const
{
    return current_page;
}

int PdfImageProvider::pageCount() const
{
    return doc ? doc->numPages() : 0;
}

void PdfImageProvider::render()
{
    if (doc)
    {
        int pages = pageCount();
        if (pages <= 0) {
            emit statusMessage("PDF has no pages.", true);
            emit pageChanged(0, 0);
            return;
        }

        current_page = qBound(0, current_page, pages - 1);
        Poppler::Page *page = doc->page(current_page);
        if (!page) {
            emit statusMessage("PDF has no pages.", true);
            emit pageChanged(0, pages);
            return;
        }

        QImage image = page->renderToImage(theresolution, theresolution);
        delete page;

        emit pixmapReady(QPixmap::fromImage(image));
        emit pageChanged(current_page + 1, pages);
        emit statusMessage("rendered pdf page " + QString::number(current_page + 1)
                           + "/" + QString::number(pages), false);
    }
    else
    {
        emit pageChanged(0, 0);

        //emit pixmapReady(QPixmap::fromImage(image));
    }
}

bool PdfImageProvider::setDocument(const QString &filePath)
{
    Poppler::Document *oldDocument = doc;

    emit statusMessage("setting pdf doc: "+filePath, false);

    if (!QFileInfo::exists(filePath)) {
        emit statusMessage("PDF was not generated: " + filePath, true);
        return false;
    }

    doc = Poppler::Document::load(filePath);
    if (doc) {
        delete oldDocument;
        doc->setRenderHint(Poppler::Document::Antialiasing);
        doc->setRenderHint(Poppler::Document::TextAntialiasing);
        current_page = qBound(0, current_page, qMax(0, pageCount() - 1));

        render();
    } else {
        emit statusMessage("Could not load generated PDF.", true);
    }
    return doc != 0;
}

void PdfImageProvider::setDocumentId(int id)
{
    if (document_id != id)
    {
        document_id = id;

        // display blank until pdf arrives
        if (doc)
        {
            delete doc;
            doc = 0;
            current_page = 0;
            render();
        }
    }
}

void PdfImageProvider::showPage(int page)
{
    if (!doc) {
        current_page = 0;
        emit pageChanged(0, 0);
        return;
    }

    int pages = pageCount();
    int target = page < 0 ? current_page : page;
    target = qBound(0, target, qMax(0, pages - 1));
    if (target == current_page && pages > 0) {
        emit pageChanged(current_page + 1, pages);
        return;
    }

    current_page = target;
    render();
}

void PdfImageProvider::showNextPage()
{
    showPage(current_page + 1);
}

void PdfImageProvider::showPreviousPage()
{
    showPage(current_page - 1);
}

void PdfImageProvider::pdfReady(CompilationResult res)
{
    if (res.succeeded && QFileInfo::exists(res.outFile))
        setDocument(res.outFile);
    else
        emit statusMessage("No PDF produced. Check the TeX output tab.", true);

    emit statusMessage("Received Pdf ready.", false);
}

void PdfImageProvider::setResolution(qreal resolution)
{
    if (theresolution != resolution) {
        theresolution = resolution;
        render();
    }
}
