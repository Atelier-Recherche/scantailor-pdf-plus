#ifndef PDF_EXPORT_OUTPUT_DENSITY_H_
#define PDF_EXPORT_OUTPUT_DENSITY_H_

#include "PageId.h"
#include "PdfAssembler.h"

namespace output
{
class Settings;
}

namespace page_layout
{
class Settings;
}

namespace pdf_export
{

PdfPixelDensity outputDensityForPage(
    PageId const& page_id,
    output::Settings const* output_settings,
    page_layout::Settings const* layout_settings);

} // namespace pdf_export

#endif
