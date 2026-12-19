#include "PdfExportDialog.h"
#include <QFileDialog>
#include <QLocale>
#include <QMessageBox>

namespace
{

QString formatLengthMm(double mm)
{
    QLocale const locale;
    if (mm >= 100.0)
    {
        return locale.toString(mm, 'f', 0) + QString::fromUtf8(" mm");
    }
    return locale.toString(mm, 'f', 1) + QString::fromUtf8(" mm");
}

QString formatLengthIn(double inches)
{
    QLocale const locale;
    return locale.toString(inches, 'f', 2) + QString::fromLatin1(" in");
}

} // anonymous namespace

PdfExportDialog::PdfExportDialog(
    QString const& default_path,
    QSize const& sample_pixel_size,
    QWidget* parent)
:   QDialog(parent)
,   m_samplePixelSize(sample_pixel_size)
{
    ui.setupUi(this);

    PdfExportOptions const options(PdfExportOptions::fromSettings());
    ui.pathEdit->setText(default_path);
    ui.dpiSpin->setValue(options.dpi);
    ui.scaleSpin->setValue(options.scalePercent);
    ui.qualitySpin->setValue(options.jpegQuality);
    ui.colorCombo->setCurrentIndex(int(options.colorMode));

    connect(ui.browseButton, SIGNAL(clicked()), SLOT(browse()));
    connect(
        ui.colorCombo, SIGNAL(currentIndexChanged(int)),
        this, SLOT(updateQualityEnabled())
    );
    connect(ui.dpiSpin, SIGNAL(valueChanged(int)), SLOT(updateSizePreview()));
    connect(ui.scaleSpin, SIGNAL(valueChanged(int)), SLOT(updateSizePreview()));
    updateQualityEnabled();
    updateSizePreview();
}

QString
PdfExportDialog::outputPath() const
{
    return ui.pathEdit->text().trimmed();
}

PdfExportOptions
PdfExportDialog::options() const
{
    PdfExportOptions options;
    options.dpi = ui.dpiSpin->value();
    options.scalePercent = ui.scaleSpin->value();
    options.jpegQuality = ui.qualitySpin->value();
    options.colorMode = static_cast<PdfExportOptions::ColorMode>(
        ui.colorCombo->currentIndex()
    );
    return options;
}

void
PdfExportDialog::browse()
{
    QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export to PDF"),
        outputPath().isEmpty() ? QString() : outputPath(),
        tr("PDF files (*.pdf)")
    );
    if (!path.isEmpty())
    {
        if (!path.endsWith(QString::fromLatin1(".pdf"), Qt::CaseInsensitive))
        {
            path += QString::fromLatin1(".pdf");
        }
        ui.pathEdit->setText(path);
    }
}

void
PdfExportDialog::accept()
{
    if (outputPath().isEmpty())
    {
        QMessageBox::warning(
            this, tr("Export to PDF"),
            tr("Please choose an output file.")
        );
        return;
    }
    options().saveToSettings();
    QDialog::accept();
}

void
PdfExportDialog::updateQualityEnabled()
{
    bool const mono = (ui.colorCombo->currentIndex() == int(PdfExportOptions::ColorMono));
    ui.qualitySpin->setEnabled(!mono);
    ui.qualityLabel->setEnabled(!mono);
}

void
PdfExportDialog::updateSizePreview()
{
    if (!m_samplePixelSize.isValid() || m_samplePixelSize.isEmpty())
    {
        ui.sizePreviewLabel->setText(
            tr("Estimated page size: unknown (no output TIFF found yet).")
        );
        ui.sizeWarningLabel->clear();
        return;
    }

    QSizeF const size_mm = PdfAssembler::pageSizeMm(
        m_samplePixelSize,
        ui.dpiSpin->value(),
        ui.scaleSpin->value()
    );
    double const width_in = size_mm.width() / 25.4;
    double const height_in = size_mm.height() / 25.4;

    ui.sizePreviewLabel->setText(
        tr("Estimated page size: %1 × %2 (%3 × %4), from first page %5 × %6 px")
            .arg(formatLengthMm(size_mm.width()))
            .arg(formatLengthMm(size_mm.height()))
            .arg(formatLengthIn(width_in))
            .arg(formatLengthIn(height_in))
            .arg(m_samplePixelSize.width())
            .arg(m_samplePixelSize.height())
    );

    // Warn when larger than A3 (297 × 420 mm) on either side.
    if (size_mm.width() > 420.0 || size_mm.height() > 420.0)
    {
        ui.sizeWarningLabel->setText(
            tr("Warning: page is unusually large. OCR tools and printers may "
               "reinterpret each page differently. Prefer ~300 DPI (or raise DPI / "
               "lower scale) so pages stay near book size.")
        );
    }
    else if (ui.dpiSpin->value() <= 96 && ui.scaleSpin->value() >= 100)
    {
        ui.sizeWarningLabel->setText(
            tr("Low DPI makes physical pages much larger without shrinking the "
               "image data. Use 300 DPI unless you intentionally want poster-size pages.")
        );
    }
    else
    {
        ui.sizeWarningLabel->clear();
    }
}
