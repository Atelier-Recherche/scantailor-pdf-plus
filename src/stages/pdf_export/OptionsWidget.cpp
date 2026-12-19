#include "OptionsWidget.h"
#include "Settings.h"
#include "OutputDensity.h"
#include "ProjectPages.h"
#include "PageSequence.h"
#include "ImageMetadata.h"
#include "ImageMetadataLoader.h"
#include "stages/output/Settings.h"
#include "stages/page_layout/Settings.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QMessageBox>
#include <QProgressDialog>
#include <QTimer>
#include <vector>

namespace pdf_export
{

OptionsWidget::OptionsWidget(
    IntrusivePtr<Settings> const& settings,
    IntrusivePtr<ProjectPages> const& pages)
    : m_ptrSettings(settings)
    , m_ptrPages(pages)
    , m_pEstimateTimer(new QTimer(this))
    , m_ignoreChanges(false)
{
    setupUi(this);

    m_pEstimateTimer->setSingleShot(true);
    m_pEstimateTimer->setInterval(400);

    applyOptionsToUi(m_ptrSettings->options());
    if (!m_ptrSettings->outputPath().isEmpty())
    {
        pathEdit->setText(m_ptrSettings->outputPath());
    }

    connect(browseButton, SIGNAL(clicked()), SLOT(browse()));
    connect(exportButton, SIGNAL(clicked()), SLOT(exportPdf()));
    connect(estimateButton, SIGNAL(clicked()), SLOT(updateEstimate()));
    connect(pathEdit, SIGNAL(editingFinished()), SLOT(optionsChanged()));
    connect(imageDpiSpin, SIGNAL(valueChanged(int)), SLOT(optionsChanged()));
    connect(dpiSpin, SIGNAL(valueChanged(int)), SLOT(optionsChanged()));
    connect(scaleSpin, SIGNAL(valueChanged(int)), SLOT(optionsChanged()));
    connect(qualitySpin, SIGNAL(valueChanged(int)), SLOT(optionsChanged()));
    connect(colorCombo, SIGNAL(currentIndexChanged(int)), SLOT(optionsChanged()));
    connect(chromaCombo, SIGNAL(currentIndexChanged(int)), SLOT(optionsChanged()));
    connect(m_pEstimateTimer, SIGNAL(timeout()), SLOT(updateEstimate()));

    updateQualityEnabled();
}

OptionsWidget::~OptionsWidget()
{
}

void
OptionsWidget::setExportContext(
    IntrusivePtr<ProjectPages> const& pages,
    OutputFileNameGenerator const& out_file_name_gen,
    output::Settings* output_settings,
    page_layout::Settings* layout_settings)
{
    m_ptrPages = pages;
    m_outFileNameGen = out_file_name_gen;
    m_ptrOutputSettings.reset(output_settings);
    m_ptrLayoutSettings.reset(layout_settings);
    if (pathEdit->text().trimmed().isEmpty())
    {
        pathEdit->setText(defaultPath());
        persistOptions();
    }
}

void
OptionsWidget::preUpdateUI(PageId const& page_id)
{
    m_pageId = page_id;
    if (pathEdit->text().trimmed().isEmpty())
    {
        pathEdit->setText(defaultPath());
    }
    refreshPageSizePreview();
    m_pEstimateTimer->start();
}

void
OptionsWidget::postUpdateUI()
{
    refreshPageSizePreview();
}

void
OptionsWidget::reloadFromSettings()
{
    applyOptionsToUi(m_ptrSettings->options());
    if (!m_ptrSettings->outputPath().isEmpty())
    {
        pathEdit->setText(m_ptrSettings->outputPath());
    }
    updateQualityEnabled();
    refreshPageSizePreview();
}

PdfExportOptions
OptionsWidget::currentOptions() const
{
    PdfExportOptions options;
    options.imageDpi = imageDpiSpin->value();
    options.dpi = dpiSpin->value();
    options.scalePercent = scaleSpin->value();
    options.jpegQuality = qualitySpin->value();
    options.colorMode = static_cast<PdfExportOptions::ColorMode>(colorCombo->currentIndex());
    options.jpegChroma = static_cast<PdfExportOptions::JpegChroma>(chromaCombo->currentIndex());
    options.clamp();
    return options;
}

void
OptionsWidget::applyOptionsToUi(PdfExportOptions const& options)
{
    m_ignoreChanges = true;
    imageDpiSpin->setValue(options.imageDpi);
    dpiSpin->setValue(options.dpi);
    scaleSpin->setValue(options.scalePercent);
    qualitySpin->setValue(options.jpegQuality);
    colorCombo->setCurrentIndex(int(options.colorMode));
    chromaCombo->setCurrentIndex(int(options.jpegChroma));
    m_ignoreChanges = false;
}

void
OptionsWidget::persistOptions()
{
    PdfExportOptions const options(currentOptions());
    m_ptrSettings->setOptions(options);
    m_ptrSettings->setOutputPath(pathEdit->text().trimmed());
    options.saveToSettings();
}

QString
OptionsWidget::defaultPath() const
{
    if (!m_ptrPages || m_outFileNameGen.outDir().isEmpty())
    {
        return QString();
    }
    return PdfAssembler::defaultOutputPath(
        m_ptrPages->toPageSequence(PAGE_VIEW), m_outFileNameGen
    );
}

void
OptionsWidget::browse()
{
    QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export PDF"),
        pathEdit->text().trimmed().isEmpty() ? defaultPath() : pathEdit->text().trimmed(),
        tr("PDF files (*.pdf)")
    );
    if (!path.isEmpty())
    {
        if (!path.endsWith(QString::fromLatin1(".pdf"), Qt::CaseInsensitive))
        {
            path += QString::fromLatin1(".pdf");
        }
        pathEdit->setText(path);
        persistOptions();
    }
}

void
OptionsWidget::optionsChanged()
{
    if (m_ignoreChanges)
    {
        return;
    }
    persistOptions();
    updateQualityEnabled();
    refreshPageSizePreview();
    emit reloadRequested();
    m_pEstimateTimer->start();
}

void
OptionsWidget::updateQualityEnabled()
{
    bool const mono = (colorCombo->currentIndex() == int(PdfExportOptions::ColorMono));
    qualitySpin->setEnabled(!mono);
    qualityLabel->setEnabled(!mono);
    chromaCombo->setEnabled(!mono);
    chromaLabel->setEnabled(!mono);
}

QString
OptionsWidget::formatBytes(qint64 bytes)
{
    QLocale const locale;
    if (bytes < 1024)
    {
        return locale.toString(bytes) + QString::fromLatin1(" B");
    }
    double const kb = bytes / 1024.0;
    if (kb < 1024.0)
    {
        return locale.toString(kb, 'f', 1) + QString::fromLatin1(" KB");
    }
    return locale.toString(kb / 1024.0, 'f', 2) + QString::fromLatin1(" MB");
}

void
OptionsWidget::refreshPageSizePreview()
{
    if (!m_ptrPages || m_outFileNameGen.outDir().isEmpty())
    {
        pageSizeLabel->setText(tr("Page size: unknown"));
        outputDpiLabel->setText(tr("Output DPI: unknown"));
        return;
    }

    QSize const sample = PdfAssembler::sampleOutputImageSize(
        m_ptrPages->toPageSequence(PAGE_VIEW), m_outFileNameGen
    );
    if (!sample.isValid() || sample.isEmpty())
    {
        pageSizeLabel->setText(tr("Page size: unknown (run Output first)"));
        outputDpiLabel->setText(tr("Output DPI: unknown"));
        return;
    }

    QSizeF const size_mm = PdfAssembler::pageSizeMm(
        sample, dpiSpin->value(), scaleSpin->value()
    );
    pageSizeLabel->setText(
        tr("Page size: %1 × %2 mm")
            .arg(QLocale().toString(size_mm.width(), 'f', 1))
            .arg(QLocale().toString(size_mm.height(), 'f', 1))
    );

    PageId page_id(m_pageId);
    if (page_id.isNull())
    {
        PageSequence const pages(m_ptrPages->toPageSequence(PAGE_VIEW));
        if (pages.numPages() > 0)
        {
            page_id = pages.pageAt(0).id();
        }
    }

    PdfPixelDensity const density(densityForPage(page_id));
    if (!density.isValid())
    {
        outputDpiLabel->setText(tr("Output DPI: unknown"));
    }
    else if (qAbs(density.x - density.y) < 0.5)
    {
        outputDpiLabel->setText(
            tr("Output DPI: %1").arg(QLocale().toString(qRound(density.x)))
        );
    }
    else
    {
        outputDpiLabel->setText(
            tr("Output DPI: %1 × %2")
                .arg(QLocale().toString(qRound(density.x)))
                .arg(QLocale().toString(qRound(density.y)))
        );
    }
}

PdfPixelDensity
OptionsWidget::densityForPage(PageId const& page_id) const
{
    if (page_id.isNull())
    {
        return PdfPixelDensity();
    }
    return outputDensityForPage(
        page_id, m_ptrOutputSettings.get(), m_ptrLayoutSettings.get()
    );
}

void
OptionsWidget::updateEstimate()
{
    if (!m_ptrPages || m_outFileNameGen.outDir().isEmpty())
    {
        weightLabel->setText(tr("Estimated PDF size: —"));
        tiffWeightLabel->setText(tr("Output TIFF total: —"));
        return;
    }

    PageSequence const pages(m_ptrPages->toPageSequence(PAGE_VIEW));
    persistOptions();

    bool const exact = pages.numPages() <= 12;
    PdfSizeEstimate const estimate = PdfAssembler::estimateSize(
        pages, m_outFileNameGen, currentOptions(), exact,
        PdfAssembler::ProgressFn(),
        [this](PageId const& page_id)
        {
            return densityForPage(page_id);
        }
    );

    tiffWeightLabel->setText(
        tr("Output TIFF total: %1").arg(formatBytes(estimate.tiffBytes))
    );

    if (estimate.pagesEstimated <= 0)
    {
        weightLabel->setText(tr("Estimated PDF size: unknown (no Output TIFF yet)"));
        return;
    }

    QString text = estimate.exact
        ? tr("Estimated PDF size: %1")
        : tr("Estimated PDF size: ~%1");
    text = text.arg(formatBytes(estimate.estimatedBytes));
    if (estimate.pagesMissing > 0)
    {
        text += tr(" (%1 pages missing)").arg(estimate.pagesMissing);
    }
    weightLabel->setText(text);
}

void
OptionsWidget::exportPdf()
{
    if (!m_ptrPages || m_outFileNameGen.outDir().isEmpty())
    {
        return;
    }

    persistOptions();
    QString path = pathEdit->text().trimmed();
    if (path.isEmpty())
    {
        path = defaultPath();
        pathEdit->setText(path);
    }
    if (path.isEmpty())
    {
        QMessageBox::warning(this, tr("Export PDF"), tr("Please choose an output file."));
        return;
    }

    PageSequence const pages(m_ptrPages->toPageSequence(PAGE_VIEW));
    QProgressDialog progress(tr("Exporting PDF…"), tr("Cancel"), 0, int(pages.numPages()), this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);

    QString error_msg;
    bool const ok = PdfAssembler::exportMultipage(
        pages,
        m_outFileNameGen,
        path,
        currentOptions(),
        &error_msg,
        [&progress](int current, int total)
        {
            progress.setMaximum(total);
            progress.setValue(current);
            return !progress.wasCanceled();
        },
        [this](PageId const& page_id)
        {
            return densityForPage(page_id);
        }
    );
    progress.setValue(int(pages.numPages()));

    if (ok)
    {
        qint64 const size = QFileInfo(path).size();
        weightLabel->setText(tr("PDF size: %1").arg(formatBytes(size)));
        QMessageBox::information(
            this, tr("Export PDF"),
            tr("PDF exported successfully:\n%1\nSize: %2")
                .arg(path, formatBytes(size))
        );
    }
    else if (!error_msg.contains(QString::fromLatin1("cancelled"), Qt::CaseInsensitive))
    {
        QMessageBox::warning(
            this, tr("Export PDF"),
            error_msg.isEmpty() ? tr("PDF export failed.") : error_msg
        );
    }
}

} // namespace pdf_export
