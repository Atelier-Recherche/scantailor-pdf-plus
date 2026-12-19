#ifndef PDFASSEMBLER_H_
#define PDFASSEMBLER_H_

#include <QImage>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QtGlobal>
#include <functional>

class ImageId;
class OutputFileNameGenerator;
class PageId;
class PageSequence;
class QDomDocument;
class QDomElement;

struct PdfPixelDensity
{
    double x = 0.0;
    double y = 0.0;

    bool isValid() const
    {
        return x > 1.0 && y > 1.0;
    }
};

struct PdfExportOptions
{
    enum ColorMode
    {
        ColorAuto = 0,
        ColorGrayscale = 1,
        ColorMono = 2
    };

    enum JpegChroma
    {
        Chroma420 = 0,
        Chroma444 = 1
    };

    int dpi = 300;
    /** Multiplies the declared physical page size (100 = size implied by DPI). */
    int scalePercent = 100;
    /** Target pixel DPI relative to the real Output density. 0 keeps native pixels. */
    int imageDpi = 0;
    int jpegQuality = 85;
    ColorMode colorMode = ColorAuto;
    JpegChroma jpegChroma = Chroma420;

    static PdfExportOptions defaults();
    static PdfExportOptions fromSettings();
    void saveToSettings() const;
    void clamp();

    QDomElement toXml(QDomDocument& doc, QString const& name) const;
    static PdfExportOptions fromXml(QDomElement const& el);
};

struct PdfSizeEstimate
{
    qint64 estimatedBytes = 0;
    qint64 tiffBytes = 0;
    int pagesEstimated = 0;
    int pagesTotal = 0;
    int pagesMissing = 0;
    bool exact = false;
};

class PdfAssembler
{
public:
    typedef std::function<bool(int current, int total)> ProgressFn;

    static QString defaultOutputPath(
        PageSequence const& pages,
        OutputFileNameGenerator const& out_generator);

    /**
     * \brief Physical page size in millimeters for the given pixel size.
     *
     * size_mm = pixels * 25.4 / dpi * (scalePercent / 100)
     */
    static QSizeF pageSizeMm(
        QSize const& pixel_size, int dpi, int scale_percent = 100);

    /**
     * \brief Pixel size of the first available output TIFF, or invalid QSize.
     */
    static QSize sampleOutputImageSize(
        PageSequence const& pages,
        OutputFileNameGenerator const& out_generator);

    /**
     * \brief Pixel density of a source image, in dots per inch.
     *
     * PDF pages use the renderer resolution. Raster files use embedded
     * resolution metadata. Output TIFF tags are intentionally ignored.
     */
    static PdfPixelDensity sourceImageDensity(ImageId const& image_id);

    static qint64 totalOutputTiffBytes(
        PageSequence const& pages,
        OutputFileNameGenerator const& out_generator);

    /**
     * \brief Apply color conversion, resampling and lossy preview of export settings.
     */
    typedef std::function<PdfPixelDensity(PageId const& page_id)> PageDensityFn;

    static QImage previewImage(
        QImage const& source,
        PdfExportOptions const& options,
        PdfPixelDensity const& density = PdfPixelDensity());

    static PdfSizeEstimate estimateSize(
        PageSequence const& pages,
        OutputFileNameGenerator const& out_generator,
        PdfExportOptions const& options,
        bool exact = false,
        ProgressFn progress = ProgressFn(),
        PageDensityFn density = PageDensityFn());

    static bool exportMultipage(
        PageSequence const& pages,
        OutputFileNameGenerator const& out_generator,
        QString const& output_pdf_path,
        PdfExportOptions const& options = PdfExportOptions::defaults(),
        QString* error_msg = 0,
        ProgressFn progress = ProgressFn(),
        PageDensityFn density = PageDensityFn());
};

#endif
