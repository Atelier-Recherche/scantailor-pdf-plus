#include "CacheDrivenTask.h"
#include "Settings.h"
#include "PageInfo.h"
#include "PageId.h"
#include "ImageId.h"
#include "IncompleteThumbnail.h"
#include "ThumbnailBase.h"
#include "filter_dc/ThumbnailCollector.h"
#include "imageproc/AffineImageTransform.h"
#include <QFileInfo>
#include <QSize>
#include <memory>

using namespace imageproc;

namespace pdf_export
{

CacheDrivenTask::CacheDrivenTask(
    IntrusivePtr<Settings> const& settings,
    OutputFileNameGenerator const& out_file_name_gen)
    : m_ptrSettings(settings)
    , m_outFileNameGen(out_file_name_gen)
{
    Q_UNUSED(m_ptrSettings);
}

CacheDrivenTask::~CacheDrivenTask()
{
}

void
CacheDrivenTask::process(
    PageInfo const& page_info,
    AbstractFilterDataCollector* collector)
{
    ThumbnailCollector* thumb_col = dynamic_cast<ThumbnailCollector*>(collector);
    if (!thumb_col)
    {
        return;
    }

    QString const out_file_path(m_outFileNameGen.filePathFor(page_info.id()));
    QFileInfo const out_file_info(out_file_path);
    if (!out_file_info.exists())
    {
        thumb_col->processThumbnail(
            std::unique_ptr<QGraphicsItem>(
                new IncompleteThumbnail(
                    thumb_col->thumbnailCache(),
                    thumb_col->maxLogicalThumbSize(),
                    page_info.id(),
                    AffineImageTransform(QSize(1, 1))
                )
            )
        );
        return;
    }

    thumb_col->processThumbnail(
        std::unique_ptr<QGraphicsItem>(
            new ThumbnailBase(
                thumb_col->thumbnailCache(),
                thumb_col->maxLogicalThumbSize(),
                PageId(ImageId(out_file_path)),
                AffineImageTransform(QSize(1, 1))
            )
        )
    );
}

} // namespace pdf_export
