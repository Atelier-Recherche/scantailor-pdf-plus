#include "Task.h"
#include "Filter.h"
#include "OptionsWidget.h"
#include "Settings.h"
#include "FilterUiInterface.h"
#include "TaskStatus.h"
#include "PdfAssembler.h"
#include "TiffReader.h"
#include "ImageId.h"
#include "BasicImageView.h"
#include "ImageViewBase.h"
#include "ThumbnailPixmapCache.h"
#include "imageproc/AffineImageTransform.h"
#include <QFile>
#include <QImage>
#include <QMarginsF>

using namespace imageproc;

namespace pdf_export
{

class Task::UiUpdater : public FilterResult
{
public:
    UiUpdater(
        IntrusivePtr<Filter> const& filter,
        std::shared_ptr<AcceleratableOperations> const& accel_ops,
        PageId const& page_id,
        QImage const& preview,
        bool batch);

    virtual void updateUI(FilterUiInterface* ui);

    virtual IntrusivePtr<AbstractFilter> filter()
    {
        return m_ptrFilter;
    }

private:
    IntrusivePtr<Filter> m_ptrFilter;
    std::shared_ptr<AcceleratableOperations> m_ptrAccelOps;
    PageId m_pageId;
    QImage m_preview;
    QImage m_downscaled;
    bool m_batchProcessing;
};

Task::Task(
    IntrusivePtr<Filter> const& filter,
    IntrusivePtr<Settings> const& settings,
    IntrusivePtr<ThumbnailPixmapCache> const& thumbnail_cache,
    PageId const& page_id,
    OutputFileNameGenerator const& out_file_name_gen,
    bool batch)
    : m_ptrFilter(filter)
    , m_ptrSettings(settings)
    , m_ptrThumbnailCache(thumbnail_cache)
    , m_pageId(page_id)
    , m_outFileNameGen(out_file_name_gen)
    , m_batchProcessing(batch)
{
}

Task::~Task()
{
}

FilterResultPtr
Task::process(
    TaskStatus const& status,
    std::shared_ptr<AcceleratableOperations> const& accel_ops)
{
    status.throwIfCancelled();

    QImage preview;
    QString const tif_path(m_outFileNameGen.filePathFor(m_pageId));
    QFile file(tif_path);
    if (file.open(QIODevice::ReadOnly))
    {
        QImage const tiff(TiffReader::readImage(file));
        if (!tiff.isNull())
        {
            preview = PdfAssembler::previewImage(
                tiff, m_ptrSettings->options(), m_ptrFilter->outputDensity(m_pageId)
            );
            if (preview.isNull())
            {
                preview = tiff;
            }
        }
    }

    if (!preview.isNull())
    {
        m_ptrThumbnailCache->ensureThumbnailExists(
            PageId(ImageId(tif_path)),
            preview,
            AffineImageTransform(preview.size())
        );
    }

    return FilterResultPtr(
        new UiUpdater(m_ptrFilter, accel_ops, m_pageId, preview, m_batchProcessing)
    );
}

Task::UiUpdater::UiUpdater(
    IntrusivePtr<Filter> const& filter,
    std::shared_ptr<AcceleratableOperations> const& accel_ops,
    PageId const& page_id,
    QImage const& preview,
    bool batch)
    : m_ptrFilter(filter)
    , m_ptrAccelOps(accel_ops)
    , m_pageId(page_id)
    , m_preview(preview)
    , m_batchProcessing(batch)
{
    if (!m_preview.isNull())
    {
        m_downscaled = ImageViewBase::createDownscaledImage(m_preview, accel_ops);
    }
}

void
Task::UiUpdater::updateUI(FilterUiInterface* ui)
{
    OptionsWidget* const opt_widget = m_ptrFilter->optionsWidget();
    if (opt_widget)
    {
        opt_widget->postUpdateUI();
        ui->setOptionsWidget(opt_widget, ui->KEEP_OWNERSHIP);
    }

    ui->invalidateThumbnail(m_pageId);

    if (m_batchProcessing)
    {
        return;
    }

    if (m_preview.isNull())
    {
        return;
    }

    ui->setImageWidget(
        new BasicImageView(m_ptrAccelOps, m_preview, m_downscaled, QMarginsF()),
        ui->TRANSFER_OWNERSHIP
    );
}

} // namespace pdf_export
