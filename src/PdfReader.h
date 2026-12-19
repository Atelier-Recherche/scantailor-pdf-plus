#ifndef PDFREADER_H_
#define PDFREADER_H_

#include <QImage>
#include <QString>

class QSizeF;

class PdfReader
{
public:
    static bool canRead(QString const& file_path);
    static int pageCount(QString const& file_path);
    static QImage readImage(QString const& file_path, int page_num);

    /** Pixels rendered per PDF point. 2.0 means 144 DPI. */
    static double renderPixelsPerPoint();

    static QSizeF pagePointSize(QString const& file_path, int page_num);
};

#endif
