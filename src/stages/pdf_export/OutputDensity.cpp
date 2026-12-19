#include "OutputDensity.h"
#include "stages/output/Settings.h"
#include "stages/page_layout/Settings.h"
#include "stages/page_layout/Params.h"
#include "stages/page_layout/PageLayout.h"
#include <QRectF>
#include <QSizeF>
#include <memory>

namespace pdf_export
{

PdfPixelDensity
outputDensityForPage(
    PageId const& page_id,
    output::Settings const* output_settings,
    page_layout::Settings const* layout_settings)
{
    PdfPixelDensity density(PdfAssembler::sourceImageDensity(page_id.imageId()));
    if (!density.isValid())
    {
        return density;
    }

    double layout_scale_x = 1.0;
    double layout_scale_y = 1.0;
    if (layout_settings)
    {
        std::unique_ptr<page_layout::Params> const params(
            layout_settings->getPageParams(page_id)
        );
        QSizeF const aggregate(layout_settings->getAggregateHardSize());
        if (params.get()
            && params->contentSize().isValid()
            && !params->contentSize().isEmpty()
            && aggregate.isValid()
            && !aggregate.isEmpty())
        {
            page_layout::PageLayout const layout(
                QRectF(QPointF(0.0, 0.0), params->contentSize()),
                aggregate,
                params->matchSizeMode(),
                params->alignment(),
                params->framings(),
                params->hardMargins()
            );
            if (layout.scaleFactorX() > 0.0)
            {
                layout_scale_x = layout.scaleFactorX();
            }
            if (layout.scaleFactorY() > 0.0)
            {
                layout_scale_y = layout.scaleFactorY();
            }
        }
    }

    double output_scale = 1.0;
    if (output_settings && output_settings->scalingFactor() > 0.0)
    {
        output_scale = output_settings->scalingFactor();
    }

    density.x *= layout_scale_x * output_scale;
    density.y *= layout_scale_y * output_scale;
    return density;
}

} // namespace pdf_export
