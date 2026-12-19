#include "PdfAssembler.h"
#include "OutputFileNameGenerator.h"
#include "PageId.h"
#include "PageSequence.h"
#include "ImageId.h"
#include "ImageLoader.h"
#include "ImageMetadata.h"
#include "ImageMetadataLoader.h"
#include "PdfReader.h"
#include "TiffReader.h"
#include "config.h"
#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QDomDocument>
#include <QDomElement>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageWriter>
#include <QMutex>
#include <QMutexLocker>
#include <QSettings>
#include <QSizeF>
#include <QtGlobal>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <tiff.h>
#include <tiffio.h>
#include <zlib.h>

#ifdef ST_HAVE_JPEG
#include <cstdio>
#include <jpeglib.h>
#include <setjmp.h>
#endif

PdfExportOptions
PdfExportOptions::defaults()
{
    return PdfExportOptions();
}

void
PdfExportOptions::clamp()
{
    dpi = qBound(72, dpi, 1200);
    scalePercent = qBound(10, scalePercent, 400);
    if (imageDpi < 0)
    {
        imageDpi = 0;
    }
    if (imageDpi > 1200)
    {
        imageDpi = 1200;
    }
    jpegQuality = qBound(1, jpegQuality, 100);
    if (colorMode < ColorAuto || colorMode > ColorMono)
    {
        colorMode = ColorAuto;
    }
    if (jpegChroma != Chroma420 && jpegChroma != Chroma444)
    {
        jpegChroma = Chroma420;
    }
}

PdfExportOptions
PdfExportOptions::fromSettings()
{
    QSettings settings;
    PdfExportOptions options;
    options.dpi = settings.value(QString::fromLatin1("pdf_export/dpi"), 300).toInt();
    options.scalePercent = settings.value(
        QString::fromLatin1("pdf_export/scale_percent"), 100
    ).toInt();
    options.imageDpi = settings.value(
        QString::fromLatin1("pdf_export/image_dpi"), 0
    ).toInt();
    options.jpegQuality = settings.value(QString::fromLatin1("pdf_export/quality"), 85).toInt();
    options.colorMode = static_cast<ColorMode>(
        settings.value(QString::fromLatin1("pdf_export/color_mode"), int(ColorAuto)).toInt()
    );
    options.jpegChroma = static_cast<JpegChroma>(
        settings.value(QString::fromLatin1("pdf_export/jpeg_chroma"), int(Chroma420)).toInt()
    );
    options.clamp();
    return options;
}

void
PdfExportOptions::saveToSettings() const
{
    PdfExportOptions options(*this);
    options.clamp();
    QSettings settings;
    settings.setValue(QString::fromLatin1("pdf_export/dpi"), options.dpi);
    settings.setValue(QString::fromLatin1("pdf_export/scale_percent"), options.scalePercent);
    settings.setValue(QString::fromLatin1("pdf_export/image_dpi"), options.imageDpi);
    settings.setValue(QString::fromLatin1("pdf_export/quality"), options.jpegQuality);
    settings.setValue(QString::fromLatin1("pdf_export/color_mode"), int(options.colorMode));
    settings.setValue(QString::fromLatin1("pdf_export/jpeg_chroma"), int(options.jpegChroma));
}

QDomElement
PdfExportOptions::toXml(QDomDocument& doc, QString const& name) const
{
    PdfExportOptions options(*this);
    options.clamp();
    QDomElement el(doc.createElement(name));
    el.setAttribute(QString::fromLatin1("dpi"), options.dpi);
    el.setAttribute(QString::fromLatin1("scalePercent"), options.scalePercent);
    el.setAttribute(QString::fromLatin1("imageDpi"), options.imageDpi);
    el.setAttribute(QString::fromLatin1("jpegQuality"), options.jpegQuality);
    el.setAttribute(QString::fromLatin1("colorMode"), int(options.colorMode));
    el.setAttribute(QString::fromLatin1("jpegChroma"), int(options.jpegChroma));
    return el;
}

PdfExportOptions
PdfExportOptions::fromXml(QDomElement const& el)
{
    PdfExportOptions options(fromSettings());
    if (el.isNull())
    {
        return options;
    }
    if (el.hasAttribute(QString::fromLatin1("dpi")))
    {
        options.dpi = el.attribute(QString::fromLatin1("dpi")).toInt();
    }
    if (el.hasAttribute(QString::fromLatin1("scalePercent")))
    {
        options.scalePercent = el.attribute(QString::fromLatin1("scalePercent")).toInt();
    }
    if (el.hasAttribute(QString::fromLatin1("imageDpi")))
    {
        options.imageDpi = el.attribute(QString::fromLatin1("imageDpi")).toInt();
    }
    if (el.hasAttribute(QString::fromLatin1("jpegQuality")))
    {
        options.jpegQuality = el.attribute(QString::fromLatin1("jpegQuality")).toInt();
    }
    if (el.hasAttribute(QString::fromLatin1("colorMode")))
    {
        options.colorMode = static_cast<ColorMode>(
            el.attribute(QString::fromLatin1("colorMode")).toInt()
        );
    }
    if (el.hasAttribute(QString::fromLatin1("jpegChroma")))
    {
        options.jpegChroma = static_cast<JpegChroma>(
            el.attribute(QString::fromLatin1("jpegChroma")).toInt()
        );
    }
    options.clamp();
    return options;
}

namespace
{

enum StreamKind
{
    StreamJpegGray,
    StreamJpegRgb,
    StreamCcitt,
    StreamFlateMono
};

struct EncodedPage
{
    QSize pixelSize;
    QSize originalPixelSize;
    StreamKind kind = StreamJpegRgb;
    QByteArray stream;
    QImage preview;
};

bool
isMonoFormat(QImage const& image)
{
    return image.format() == QImage::Format_Mono
        || image.format() == QImage::Format_MonoLSB;
}

bool
isGrayImage(QImage const& image)
{
    if (image.format() == QImage::Format_Grayscale8)
    {
        return true;
    }
    if (image.format() == QImage::Format_Indexed8 && image.isGrayscale())
    {
        return true;
    }
    return false;
}

QImage
normalizeMono(QImage image)
{
    if (image.format() != QImage::Format_Mono)
    {
        image = image.convertToFormat(
            QImage::Format_Mono, Qt::MonoOnly | Qt::ThresholdDither
        );
    }
    if (image.colorCount() < 2)
    {
        image.setColorCount(2);
    }

    // ScanTailor and the PDF writer use index 0 = white, index 1 = black.
    // Qt's default mono palette is the opposite, and blank Output pages keep it.
    if (qGray(image.color(0)) < qGray(image.color(1)))
    {
        uchar* bits = image.bits();
        int const nbytes = image.bytesPerLine() * image.height();
        for (int i = 0; i < nbytes; ++i)
        {
            bits[i] = uchar(~bits[i]);
        }
    }

    image.setColor(0, 0xffffffff);
    image.setColor(1, 0xff000000);
    return image;
}

double
dpiFromDotsPerMeter(int dpm)
{
    if (dpm <= 0)
    {
        return 0.0;
    }
    return dpm * 0.0254;
}

PdfPixelDensity
densityFromDpi(double dpi_x, double dpi_y)
{
    PdfPixelDensity density;
    if (dpi_x > 1.0 && dpi_y > 1.0)
    {
        density.x = dpi_x;
        density.y = dpi_y;
    }
    else if (dpi_x > 1.0)
    {
        density.x = dpi_x;
        density.y = dpi_x;
    }
    else if (dpi_y > 1.0)
    {
        density.x = dpi_y;
        density.y = dpi_y;
    }
    return density;
}

PdfPixelDensity
readTiffDensity(QString const& file_path, int page)
{
#ifdef Q_OS_WIN
    TIFF* tif = TIFFOpenW(
        reinterpret_cast<wchar_t const*>(file_path.utf16()), "r"
    );
#else
    TIFF* tif = TIFFOpen(QFile::encodeName(file_path).constData(), "r");
#endif
    if (!tif)
    {
        return PdfPixelDensity();
    }
    if (page > 0 && !TIFFSetDirectory(tif, uint16_t(page)))
    {
        TIFFClose(tif);
        return PdfPixelDensity();
    }

    float xres = 0.0f;
    float yres = 0.0f;
    uint16_t unit = RESUNIT_INCH;
    TIFFGetFieldDefaulted(tif, TIFFTAG_RESOLUTIONUNIT, &unit);
    bool const have_x = TIFFGetField(tif, TIFFTAG_XRESOLUTION, &xres) != 0;
    bool const have_y = TIFFGetField(tif, TIFFTAG_YRESOLUTION, &yres) != 0;
    TIFFClose(tif);

    if (!have_x && !have_y)
    {
        return PdfPixelDensity();
    }

    double dpi_x = have_x ? double(xres) : 0.0;
    double dpi_y = have_y ? double(yres) : 0.0;
    if (unit == RESUNIT_CENTIMETER)
    {
        dpi_x *= 2.54;
        dpi_y *= 2.54;
    }
    else if (unit == RESUNIT_NONE)
    {
        // Some writers store pixel density without a unit. Keep the raw
        // values only when they look like a real scan resolution.
        if (dpi_x < 20.0 && dpi_y < 20.0)
        {
            return PdfPixelDensity();
        }
    }
    return densityFromDpi(dpi_x, dpi_y);
}

PdfPixelDensity
readSourceDensityUncached(ImageId const& image_id)
{
    QString const path(image_id.filePath());
    int const page = image_id.zeroBasedPage();

#ifdef ENABLE_PDF_INPUT
    if (PdfReader::canRead(path))
    {
        QSizeF const points(PdfReader::pagePointSize(path, page));
        if (points.isEmpty())
        {
            return PdfPixelDensity();
        }
        double const pixels_per_point = PdfReader::renderPixelsPerPoint();
        double const dpi = 72.0 * pixels_per_point;
        return densityFromDpi(dpi, dpi);
    }
#endif

    QFile file(path);
    if (file.open(QIODevice::ReadOnly) && TiffReader::canRead(file))
    {
        return readTiffDensity(path, page);
    }

    QImage const image(ImageLoader::load(image_id));
    if (image.isNull())
    {
        return PdfPixelDensity();
    }
    return densityFromDpi(
        dpiFromDotsPerMeter(image.dotsPerMeterX()),
        dpiFromDotsPerMeter(image.dotsPerMeterY())
    );
}

QSize
resampledSize(
    QSize const& original,
    PdfExportOptions const& options,
    PdfPixelDensity const& density)
{
    if (!original.isValid() || original.isEmpty() || options.imageDpi <= 0 || !density.isValid())
    {
        return original;
    }

    int const width = qMax(1, qRound(original.width() * options.imageDpi / density.x));
    int const height = qMax(1, qRound(original.height() * options.imageDpi / density.y));
    if (width >= original.width() && height >= original.height())
    {
        return original;
    }
    return QSize(qMin(width, original.width()), qMin(height, original.height()));
}

QImage
prepareRaster(
    QImage image,
    PdfExportOptions const& options,
    PdfPixelDensity const& density)
{
    switch (options.colorMode)
    {
    case PdfExportOptions::ColorGrayscale:
        if (image.format() != QImage::Format_Grayscale8)
        {
            image = image.convertToFormat(QImage::Format_Grayscale8);
        }
        break;
    case PdfExportOptions::ColorMono:
        image = normalizeMono(image);
        break;
    case PdfExportOptions::ColorAuto:
    default:
        break;
    }

    if (isMonoFormat(image))
    {
        image = normalizeMono(image);
    }
    else if (isGrayImage(image) || options.colorMode == PdfExportOptions::ColorGrayscale)
    {
        if (image.format() != QImage::Format_Grayscale8)
        {
            image = image.convertToFormat(QImage::Format_Grayscale8);
        }
    }
    else if (image.format() != QImage::Format_RGB32
             && image.format() != QImage::Format_ARGB32
             && image.format() != QImage::Format_RGB888)
    {
        image = image.convertToFormat(QImage::Format_RGB32);
    }

    QSize const target = resampledSize(image.size(), options, density);
    if (target != image.size())
    {
        Qt::TransformationMode const mode = isMonoFormat(image)
            ? Qt::FastTransformation
            : Qt::SmoothTransformation;
        image = image.scaled(target, Qt::IgnoreAspectRatio, mode);
        if (options.colorMode == PdfExportOptions::ColorMono || isMonoFormat(image))
        {
            image = normalizeMono(image);
        }
        else if (options.colorMode == PdfExportOptions::ColorGrayscale
                 || image.format() == QImage::Format_Grayscale8)
        {
            image = image.convertToFormat(QImage::Format_Grayscale8);
        }
    }
    return image;
}

QByteArray
encodeJpegQt(QImage const& image, int quality)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, "jpeg");
    writer.setQuality(quality);
    if (!writer.write(image))
    {
        return QByteArray();
    }
    return bytes;
}

#ifdef ST_HAVE_JPEG
struct JpegErrorMgr
{
    jpeg_error_mgr pub;
    jmp_buf jump;
};

void
jpegErrorExit(j_common_ptr cinfo)
{
    JpegErrorMgr* err = reinterpret_cast<JpegErrorMgr*>(cinfo->err);
    longjmp(err->jump, 1);
}

QByteArray
encodeJpegLib(QImage image, int quality, bool chroma444)
{
    bool const gray = (image.format() == QImage::Format_Grayscale8);
    if (!gray && image.format() != QImage::Format_RGB888)
    {
        image = image.convertToFormat(QImage::Format_RGB888);
    }

    jpeg_compress_struct cinfo;
    JpegErrorMgr jerr;
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = jpegErrorExit;

    unsigned char* out_buf = 0;
    unsigned long out_size = 0;
    if (setjmp(jerr.jump))
    {
        jpeg_destroy_compress(&cinfo);
        if (out_buf)
        {
            free(out_buf);
        }
        return QByteArray();
    }

    jpeg_create_compress(&cinfo);
    jpeg_mem_dest(&cinfo, &out_buf, &out_size);

    cinfo.image_width = image.width();
    cinfo.image_height = image.height();
    cinfo.input_components = gray ? 1 : 3;
    cinfo.in_color_space = gray ? JCS_GRAYSCALE : JCS_RGB;
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);
    cinfo.optimize_coding = TRUE;

    if (!gray)
    {
        int const samp = chroma444 ? 1 : 2;
        cinfo.comp_info[0].h_samp_factor = samp;
        cinfo.comp_info[0].v_samp_factor = samp;
        cinfo.comp_info[1].h_samp_factor = 1;
        cinfo.comp_info[1].v_samp_factor = 1;
        cinfo.comp_info[2].h_samp_factor = 1;
        cinfo.comp_info[2].v_samp_factor = 1;
    }

    jpeg_start_compress(&cinfo, TRUE);
    while (cinfo.next_scanline < cinfo.image_height)
    {
        JSAMPROW row = const_cast<JSAMPROW>(image.constScanLine(int(cinfo.next_scanline)));
        jpeg_write_scanlines(&cinfo, &row, 1);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    QByteArray bytes(reinterpret_cast<char const*>(out_buf), int(out_size));
    free(out_buf);
    return bytes;
}
#endif

QByteArray
encodeJpeg(QImage const& image, PdfExportOptions const& options)
{
#ifdef ST_HAVE_JPEG
    QByteArray const lib_bytes = encodeJpegLib(
        image, options.jpegQuality, options.jpegChroma == PdfExportOptions::Chroma444
    );
    if (!lib_bytes.isEmpty())
    {
        return lib_bytes;
    }
#endif
    Q_UNUSED(options.jpegChroma);
    return encodeJpegQt(image, options.jpegQuality);
}

QByteArray
flateCompress(QByteArray const& raw)
{
    uLongf dest_len = compressBound(uLong(raw.size()));
    QByteArray dest;
    dest.resize(int(dest_len));
    int const rc = compress2(
        reinterpret_cast<Bytef*>(dest.data()),
        &dest_len,
        reinterpret_cast<Bytef const*>(raw.constData()),
        uLong(raw.size()),
        Z_BEST_COMPRESSION
    );
    if (rc != Z_OK)
    {
        return QByteArray();
    }
    dest.resize(int(dest_len));
    return dest;
}

QByteArray
packMonoRows(QImage const& image)
{
    QImage const mono = normalizeMono(image);
    int const width = mono.width();
    int const height = mono.height();
    int const stride = (width + 7) / 8;
    QByteArray raw;
    raw.resize(stride * height);
    raw.fill(0);

    for (int y = 0; y < height; ++y)
    {
        uchar* dst = reinterpret_cast<uchar*>(raw.data() + y * stride);
        for (int x = 0; x < width; ++x)
        {
            // PDF DeviceGray 1-bit: 0 = black, 1 = white.
            if (mono.pixelIndex(x, y) == 0)
            {
                dst[x >> 3] |= uchar(0x80 >> (x & 7));
            }
        }
    }
    return raw;
}

tsize_t
tiffRead(thandle_t handle, tdata_t buf, tsize_t size)
{
    QIODevice* dev = static_cast<QIODevice*>(handle);
    return tsize_t(dev->read(static_cast<char*>(buf), size));
}

tsize_t
tiffWrite(thandle_t handle, tdata_t buf, tsize_t size)
{
    QIODevice* dev = static_cast<QIODevice*>(handle);
    return tsize_t(dev->write(static_cast<char const*>(buf), size));
}

toff_t
tiffSeek(thandle_t handle, toff_t off, int whence)
{
    QIODevice* dev = static_cast<QIODevice*>(handle);
    qint64 pos = off;
    if (whence == SEEK_CUR)
    {
        pos = dev->pos() + off;
    }
    else if (whence == SEEK_END)
    {
        pos = dev->size() + off;
    }
    if (!dev->seek(pos))
    {
        return toff_t(-1);
    }
    return toff_t(dev->pos());
}

int
tiffClose(thandle_t)
{
    return 0;
}

toff_t
tiffSize(thandle_t handle)
{
    QIODevice* dev = static_cast<QIODevice*>(handle);
    return toff_t(dev->size());
}

QByteArray
encodeCcittG4(QImage const& image)
{
    QImage const mono = normalizeMono(image);
    QByteArray tiff_bytes;
    QBuffer buffer(&tiff_bytes);
    if (!buffer.open(QIODevice::ReadWrite))
    {
        return QByteArray();
    }

    TIFF* tif = TIFFClientOpen(
        "pdf-ccitt", "wBm", &buffer,
        tiffRead, tiffWrite, tiffSeek, tiffClose, tiffSize, 0, 0
    );
    if (!tif)
    {
        return QByteArray();
    }

    TIFFSetField(tif, TIFFTAG_IMAGEWIDTH, uint32_t(mono.width()));
    TIFFSetField(tif, TIFFTAG_IMAGELENGTH, uint32_t(mono.height()));
    TIFFSetField(tif, TIFFTAG_SAMPLESPERPIXEL, uint16_t(1));
    TIFFSetField(tif, TIFFTAG_BITSPERSAMPLE, uint16_t(1));
    TIFFSetField(tif, TIFFTAG_COMPRESSION, COMPRESSION_CCITTFAX4);
    TIFFSetField(tif, TIFFTAG_PHOTOMETRIC, PHOTOMETRIC_MINISWHITE);
    TIFFSetField(tif, TIFFTAG_PLANARCONFIG, PLANARCONFIG_CONTIG);
    TIFFSetField(tif, TIFFTAG_FILLORDER, FILLORDER_MSB2LSB);
    TIFFSetField(tif, TIFFTAG_ROWSPERSTRIP, uint32_t(mono.height()));

    bool ok = true;
    for (int y = 0; y < mono.height(); ++y)
    {
        QByteArray row(reinterpret_cast<char const*>(mono.constScanLine(y)), (mono.width() + 7) / 8);
        if (TIFFWriteScanline(tif, row.data(), y, 0) < 0)
        {
            ok = false;
            break;
        }
    }
    TIFFClose(tif);
    if (!ok)
    {
        return QByteArray();
    }

    buffer.seek(0);
    TIFF* read_tif = TIFFClientOpen(
        "pdf-ccitt-r", "rBm", &buffer,
        tiffRead, tiffWrite, tiffSeek, tiffClose, tiffSize, 0, 0
    );
    if (!read_tif)
    {
        return QByteArray();
    }

    uint32_t strip_count = TIFFNumberOfStrips(read_tif);
    QByteArray ccitt;
    for (uint32_t i = 0; i < strip_count; ++i)
    {
        tmsize_t const raw_size = TIFFRawStripSize(read_tif, i);
        if (raw_size <= 0)
        {
            TIFFClose(read_tif);
            return QByteArray();
        }
        int const offset = ccitt.size();
        ccitt.resize(offset + int(raw_size));
        tmsize_t const read = TIFFReadRawStrip(read_tif, i, ccitt.data() + offset, raw_size);
        if (read < 0)
        {
            TIFFClose(read_tif);
            return QByteArray();
        }
        ccitt.resize(offset + int(read));
    }
    TIFFClose(read_tif);
    return ccitt;
}

bool
encodePageImage(
    QImage const& source,
    PdfExportOptions const& options,
    PdfPixelDensity const& density,
    EncodedPage& out)
{
    out = EncodedPage();
    if (source.isNull())
    {
        return false;
    }

    out.originalPixelSize = source.size();
    QImage raster = prepareRaster(source, options, density);
    out.pixelSize = raster.size();

    if (isMonoFormat(raster))
    {
        QByteArray ccitt = encodeCcittG4(raster);
        if (!ccitt.isEmpty())
        {
            out.kind = StreamCcitt;
            out.stream = ccitt;
        }
        else
        {
            QByteArray const packed = packMonoRows(raster);
            QByteArray const flate = flateCompress(packed);
            if (flate.isEmpty())
            {
                return false;
            }
            out.kind = StreamFlateMono;
            out.stream = flate;
        }
        out.preview = raster.convertToFormat(QImage::Format_RGB32);
        return true;
    }

    QByteArray jpeg = encodeJpeg(raster, options);
    if (jpeg.isEmpty())
    {
        return false;
    }
    out.kind = (raster.format() == QImage::Format_Grayscale8) ? StreamJpegGray : StreamJpegRgb;
    out.stream = jpeg;

    QImage preview;
    if (!preview.loadFromData(jpeg, "JPEG"))
    {
        preview = raster;
    }
    out.preview = preview;
    return true;
}

QImage
loadOutputTiff(QString const& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
    {
        return QImage();
    }
    return TiffReader::readImage(file);
}

QByteArray
pdfEscape(QString const& text)
{
    QByteArray latin = text.toLatin1();
    QByteArray out;
    out.reserve(latin.size());
    for (int i = 0; i < latin.size(); ++i)
    {
        char const c = latin.at(i);
        if (c == '(' || c == ')' || c == '\\')
        {
            out.append('\\');
        }
        out.append(c);
    }
    return out;
}

class PdfWriter
{
public:
    explicit PdfWriter(QIODevice& device)
        : m_device(device)
        , m_offsets(1, 0)
    {
    }

    bool begin(QString const& title)
    {
        if (!m_device.write("%PDF-1.4\n%\xE2\xE3\xCF\xD3\n"))
        {
            return false;
        }
        m_catalogId = allocObject();
        m_pagesId = allocObject();
        m_infoId = allocObject();
        m_title = title;
        return true;
    }

    bool addPage(EncodedPage const& page, QSizeF const& size_mm)
    {
        int const image_id = allocObject();
        int const content_id = allocObject();
        int const page_id = allocObject();

        double const width_pt = size_mm.width() * 72.0 / 25.4;
        double const height_pt = size_mm.height() * 72.0 / 25.4;

        QByteArray image_dict;
        image_dict += "<< /Type /XObject /Subtype /Image";
        image_dict += " /Width " + QByteArray::number(page.pixelSize.width());
        image_dict += " /Height " + QByteArray::number(page.pixelSize.height());
        switch (page.kind)
        {
        case StreamJpegGray:
            image_dict += " /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /DCTDecode";
            break;
        case StreamJpegRgb:
            image_dict += " /ColorSpace /DeviceRGB /BitsPerComponent 8 /Filter /DCTDecode";
            break;
        case StreamCcitt:
            image_dict += " /ColorSpace /DeviceGray /BitsPerComponent 1 /Filter /CCITTFaxDecode";
            image_dict += " /DecodeParms << /K -1 /Columns ";
            image_dict += QByteArray::number(page.pixelSize.width());
            image_dict += " /Rows ";
            image_dict += QByteArray::number(page.pixelSize.height());
            image_dict += " /BlackIs1 false >>";
            break;
        case StreamFlateMono:
            image_dict += " /ColorSpace /DeviceGray /BitsPerComponent 1 /Filter /FlateDecode";
            break;
        }
        if (!writeStreamObject(image_id, image_dict, page.stream))
        {
            return false;
        }

        QByteArray content;
        content += "q\n";
        content += QByteArray::number(width_pt, 'f', 3) + " 0 0 ";
        content += QByteArray::number(height_pt, 'f', 3) + " 0 0 cm\n";
        content += "/Im0 Do\nQ\n";
        if (!writeStreamObject(content_id, QByteArray("<<"), content))
        {
            return false;
        }

        QByteArray page_obj;
        page_obj += QByteArray::number(page_id) + " 0 obj\n";
        page_obj += "<< /Type /Page /Parent " + QByteArray::number(m_pagesId) + " 0 R";
        page_obj += " /MediaBox [0 0 ";
        page_obj += QByteArray::number(width_pt, 'f', 3) + " ";
        page_obj += QByteArray::number(height_pt, 'f', 3) + "]";
        page_obj += " /Resources << /XObject << /Im0 " + QByteArray::number(image_id) + " 0 R >> >>";
        page_obj += " /Contents " + QByteArray::number(content_id) + " 0 R >>\nendobj\n";
        if (!writeObject(page_id, page_obj))
        {
            return false;
        }

        m_pageIds.push_back(page_id);
        return true;
    }

    bool finish()
    {
        QByteArray kids = "[";
        for (size_t i = 0; i < m_pageIds.size(); ++i)
        {
            if (i)
            {
                kids += " ";
            }
            kids += QByteArray::number(m_pageIds[i]) + " 0 R";
        }
        kids += "]";

        QByteArray pages;
        pages += QByteArray::number(m_pagesId) + " 0 obj\n";
        pages += "<< /Type /Pages /Kids " + kids + " /Count ";
        pages += QByteArray::number(int(m_pageIds.size())) + " >>\nendobj\n";
        if (!writeObject(m_pagesId, pages))
        {
            return false;
        }

        QByteArray catalog;
        catalog += QByteArray::number(m_catalogId) + " 0 obj\n";
        catalog += "<< /Type /Catalog /Pages " + QByteArray::number(m_pagesId) + " 0 R >>\nendobj\n";
        if (!writeObject(m_catalogId, catalog))
        {
            return false;
        }

        QByteArray info;
        info += QByteArray::number(m_infoId) + " 0 obj\n";
        info += "<< /Title (" + pdfEscape(m_title) + ") /Creator (ScanTailor PDF+) >>\nendobj\n";
        if (!writeObject(m_infoId, info))
        {
            return false;
        }

        qint64 const xref_pos = m_device.pos();
        QByteArray xref;
        xref += "xref\n0 " + QByteArray::number(int(m_offsets.size())) + "\n";
        xref += "0000000000 65535 f \n";
        for (size_t i = 1; i < m_offsets.size(); ++i)
        {
            xref += QByteArray::number(m_offsets[i]).rightJustified(10, '0');
            xref += " 00000 n \n";
        }
        xref += "trailer\n<< /Size " + QByteArray::number(int(m_offsets.size()));
        xref += " /Root " + QByteArray::number(m_catalogId) + " 0 R";
        xref += " /Info " + QByteArray::number(m_infoId) + " 0 R >>\n";
        xref += "startxref\n" + QByteArray::number(xref_pos) + "\n%%EOF\n";
        return m_device.write(xref) == xref.size();
    }

private:
    int allocObject()
    {
        m_offsets.push_back(0);
        return int(m_offsets.size() - 1);
    }

    bool writeObject(int id, QByteArray const& bytes)
    {
        m_offsets[id] = m_device.pos();
        return m_device.write(bytes) == bytes.size();
    }

    bool writeStreamObject(int id, QByteArray dict_start, QByteArray const& stream)
    {
        QByteArray obj;
        obj += QByteArray::number(id) + " 0 obj\n";
        obj += dict_start;
        obj += " /Length " + QByteArray::number(stream.size()) + " >>\nstream\n";
        obj += stream;
        obj += "\nendstream\nendobj\n";
        return writeObject(id, obj);
    }

    QIODevice& m_device;
    std::vector<qint64> m_offsets;
    std::vector<int> m_pageIds;
    int m_catalogId = 0;
    int m_pagesId = 0;
    int m_infoId = 0;
    QString m_title;
};

qint64
estimateOverhead(int pages)
{
    return 512 + qint64(pages) * 420;
}

} // anonymous namespace

QString
PdfAssembler::defaultOutputPath(
    PageSequence const& pages,
    OutputFileNameGenerator const& out_generator)
{
    QString pdf_path(
        QDir(out_generator.outDir()).absoluteFilePath(QString::fromLatin1("output.pdf"))
    );
    if (pages.numPages() > 0)
    {
        QFileInfo const source_file(pages.pageAt(0).imageId().filePath());
        if (source_file.suffix().compare(QString::fromLatin1("pdf"), Qt::CaseInsensitive) == 0)
        {
            pdf_path = QDir(source_file.absolutePath()).absoluteFilePath(
                source_file.completeBaseName() + QString::fromLatin1("-done.pdf")
            );
        }
    }
    return pdf_path;
}

QSizeF
PdfAssembler::pageSizeMm(
    QSize const& pixel_size, int dpi, int scale_percent)
{
    if (!pixel_size.isValid() || dpi < 1)
    {
        return QSizeF();
    }
    double const scale = qMax(1, scale_percent) / 100.0;
    return QSizeF(
        pixel_size.width() * 25.4 / double(dpi) * scale,
        pixel_size.height() * 25.4 / double(dpi) * scale
    );
}

QSize
PdfAssembler::sampleOutputImageSize(
    PageSequence const& pages,
    OutputFileNameGenerator const& out_generator)
{
    for (size_t i = 0; i < pages.numPages(); ++i)
    {
        QString const tif_path(out_generator.filePathFor(pages.pageAt(i).id()));
        std::vector<ImageMetadata> metadata;
        ImageMetadataLoader::Status const status = ImageMetadataLoader::load(
            tif_path,
            [&metadata](ImageMetadata const& m)
            {
                metadata.push_back(m);
            }
        );
        if (status == ImageMetadataLoader::LOADED && !metadata.empty())
        {
            QSize const size(metadata.front().size());
            if (size.isValid() && !size.isEmpty())
            {
                return size;
            }
        }
    }
    return QSize();
}

qint64
PdfAssembler::totalOutputTiffBytes(
    PageSequence const& pages,
    OutputFileNameGenerator const& out_generator)
{
    qint64 total = 0;
    for (size_t i = 0; i < pages.numPages(); ++i)
    {
        QFileInfo const info(out_generator.filePathFor(pages.pageAt(i).id()));
        if (info.exists())
        {
            total += info.size();
        }
    }
    return total;
}

PdfPixelDensity
PdfAssembler::sourceImageDensity(ImageId const& image_id)
{
    static QMutex mutex;
    static QHash<QString, PdfPixelDensity> cache;

    QString const key = image_id.filePath()
        + QLatin1Char('#')
        + QString::number(image_id.page());

    {
        QMutexLocker const locker(&mutex);
        QHash<QString, PdfPixelDensity>::const_iterator const it(cache.constFind(key));
        if (it != cache.constEnd())
        {
            return it.value();
        }
    }

    PdfPixelDensity const density(readSourceDensityUncached(image_id));

    QMutexLocker const locker(&mutex);
    cache.insert(key, density);
    return density;
}

QImage
PdfAssembler::previewImage(
    QImage const& source,
    PdfExportOptions const& options,
    PdfPixelDensity const& density)
{
    PdfExportOptions clamped(options);
    clamped.clamp();
    EncodedPage encoded;
    if (!encodePageImage(source, clamped, density, encoded))
    {
        return QImage();
    }
    return encoded.preview;
}

PdfSizeEstimate
PdfAssembler::estimateSize(
    PageSequence const& pages,
    OutputFileNameGenerator const& out_generator,
    PdfExportOptions const& options,
    bool exact,
    ProgressFn progress,
    PageDensityFn density)
{
    PdfSizeEstimate estimate;
    estimate.pagesTotal = int(pages.numPages());
    estimate.tiffBytes = totalOutputTiffBytes(pages, out_generator);

    PdfExportOptions clamped(options);
    clamped.clamp();

    std::vector<int> indices;
    if (exact || pages.numPages() <= 8)
    {
        for (size_t i = 0; i < pages.numPages(); ++i)
        {
            indices.push_back(int(i));
        }
        estimate.exact = true;
    }
    else
    {
        int const last = int(pages.numPages()) - 1;
        int const candidates[] = { 0, last / 4, last / 2, (last * 3) / 4, last };
        for (int c : candidates)
        {
            if (indices.empty() || indices.back() != c)
            {
                indices.push_back(c);
            }
        }
        estimate.exact = false;
    }

    qint64 sampled_stream = 0;
    qint64 sampled_pixels = 0;
    qint64 total_pixels = 0;
    int missing = 0;

    for (size_t i = 0; i < pages.numPages(); ++i)
    {
        QString const tif_path(out_generator.filePathFor(pages.pageAt(i).id()));
        std::vector<ImageMetadata> metadata;
        ImageMetadataLoader::Status const status = ImageMetadataLoader::load(
            tif_path,
            [&metadata](ImageMetadata const& m)
            {
                metadata.push_back(m);
            }
        );
        if (status == ImageMetadataLoader::LOADED && !metadata.empty())
        {
            QSize const size(metadata.front().size());
            total_pixels += qint64(size.width()) * qint64(size.height());
        }
        else
        {
            ++missing;
        }
    }
    estimate.pagesMissing = missing;

    int processed = 0;
    for (int idx : indices)
    {
        if (progress && !progress(processed, int(indices.size())))
        {
            break;
        }
        PageId const page_id(pages.pageAt(size_t(idx)).id());
        QImage const image(loadOutputTiff(out_generator.filePathFor(page_id)));
        PdfPixelDensity const page_density(density ? density(page_id) : PdfPixelDensity());
        EncodedPage encoded;
        if (!image.isNull() && encodePageImage(image, clamped, page_density, encoded))
        {
            sampled_stream += encoded.stream.size();
            sampled_pixels += qint64(image.width()) * qint64(image.height());
            ++estimate.pagesEstimated;
        }
        ++processed;
    }
    if (progress)
    {
        progress(processed, int(indices.size()));
    }

    int const present = qMax(0, estimate.pagesTotal - missing);
    if (estimate.pagesEstimated <= 0 || sampled_pixels <= 0)
    {
        estimate.estimatedBytes = 0;
        return estimate;
    }

    if (estimate.exact)
    {
        estimate.estimatedBytes = sampled_stream + estimateOverhead(present);
    }
    else
    {
        double const scale = double(qMax(qint64(1), total_pixels)) / double(sampled_pixels);
        estimate.estimatedBytes = qint64(std::llround(double(sampled_stream) * scale))
            + estimateOverhead(present);
    }
    return estimate;
}

bool
PdfAssembler::exportMultipage(
    PageSequence const& pages,
    OutputFileNameGenerator const& out_generator,
    QString const& output_pdf_path,
    PdfExportOptions const& options,
    QString* error_msg,
    ProgressFn progress,
    PageDensityFn density)
{
    if (pages.numPages() == 0)
    {
        if (error_msg)
        {
            *error_msg = QString::fromLatin1("No pages to export.");
        }
        return false;
    }
    if (output_pdf_path.isEmpty())
    {
        if (error_msg)
        {
            *error_msg = QString::fromLatin1("Output path is empty.");
        }
        return false;
    }

    PdfExportOptions clamped(options);
    clamped.clamp();

    QFile file(output_pdf_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        if (error_msg)
        {
            *error_msg = QString::fromLatin1("Failed to open PDF for writing.");
        }
        return false;
    }

    PdfWriter writer(file);
    if (!writer.begin(QFileInfo(output_pdf_path).completeBaseName()))
    {
        if (error_msg)
        {
            *error_msg = QString::fromLatin1("Failed to start PDF writer.");
        }
        return false;
    }

    int wrote = 0;
    int const total = int(pages.numPages());
    for (int i = 0; i < total; ++i)
    {
        if (progress && !progress(i, total))
        {
            file.close();
            QFile::remove(output_pdf_path);
            if (error_msg)
            {
                *error_msg = QString::fromLatin1("PDF export cancelled.");
            }
            return false;
        }

        PageId const page_id(pages.pageAt(size_t(i)).id());
        QImage const tif_image(loadOutputTiff(out_generator.filePathFor(page_id)));
        if (tif_image.isNull())
        {
            continue;
        }

        PdfPixelDensity const page_density(density ? density(page_id) : PdfPixelDensity());
        EncodedPage encoded;
        if (!encodePageImage(tif_image, clamped, page_density, encoded))
        {
            continue;
        }

        QSizeF const size_mm = pageSizeMm(
            encoded.originalPixelSize, clamped.dpi, clamped.scalePercent
        );
        if (!writer.addPage(encoded, size_mm))
        {
            if (error_msg)
            {
                *error_msg = QString::fromLatin1("Failed to write a PDF page.");
            }
            return false;
        }
        ++wrote;
    }

    if (progress)
    {
        progress(total, total);
    }

    if (wrote == 0)
    {
        file.close();
        QFile::remove(output_pdf_path);
        if (error_msg)
        {
            *error_msg = QString::fromLatin1(
                "No output TIFF pages found. Run the Output stage first."
            );
        }
        return false;
    }

    if (!writer.finish())
    {
        if (error_msg)
        {
            *error_msg = QString::fromLatin1("Failed to finalize the PDF file.");
        }
        return false;
    }
    return true;
}
