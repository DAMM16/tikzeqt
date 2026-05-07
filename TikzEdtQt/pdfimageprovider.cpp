#include "pdfimageprovider.h"
#include <QImage>
#include <QFileInfo>


PdfImageProvider PdfImageProvider::Instance;

PdfImageProvider::PdfImageProvider(QObject *parent) :
    QObject(parent)
{
    doc = 0;
    theresolution=240;
    document_id = 0;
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

void PdfImageProvider::render()
{
    if (doc)
    {
        Poppler::Page *page = doc->page(0);
        if (!page) {
            emit statusMessage("PDF has no pages.", true);
            return;
        }

        QImage image = page->renderToImage(theresolution, theresolution);
        delete page;

        emit pixmapReady(QPixmap::fromImage(image));
        emit statusMessage("rendered pdf", false);
    }
    else
    {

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
            render();
        }
    }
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
