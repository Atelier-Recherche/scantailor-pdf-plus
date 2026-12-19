#include "Filter.h"
#include "FilterUiInterface.h"
#include "OptionsWidget.h"
#include "Task.h"
#include "CacheDrivenTask.h"
#include "Settings.h"
#include "OutputDensity.h"
#include "ProjectPages.h"
#include "ProjectReader.h"
#include "ProjectWriter.h"
#include "OutputFileNameGenerator.h"
#include "CommandLine.h"
#include "stages/output/Settings.h"
#include "stages/page_layout/Settings.h"
#include <QDomDocument>
#include <QDomElement>
#include <QString>

namespace pdf_export
{

Filter::Filter(
    IntrusivePtr<ProjectPages> const& pages,
    PageSelectionAccessor const& page_selection_accessor)
    : m_ptrPages(pages)
    , m_ptrSettings(new Settings)
{
    Q_UNUSED(page_selection_accessor);
    if (CommandLine::get().isGui())
    {
        m_ptrOptionsWidget.reset(new OptionsWidget(m_ptrSettings, m_ptrPages));
    }
}

Filter::~Filter()
{
}

QString
Filter::getName() const
{
    return QCoreApplication::translate("pdf_export::Filter", "Export PDF");
}

PageView
Filter::getView() const
{
    return PAGE_VIEW;
}

void
Filter::performRelinking(AbstractRelinker const& relinker)
{
    Q_UNUSED(relinker);
}

void
Filter::preUpdateUI(FilterUiInterface* ui, PageId const& page_id)
{
    if (m_ptrOptionsWidget.get() != 0)
    {
        m_ptrOptionsWidget->preUpdateUI(page_id);
        ui->setOptionsWidget(m_ptrOptionsWidget.get(), ui->KEEP_OWNERSHIP);
    }
}

QDomElement
Filter::saveSettings(ProjectWriter const& writer, QDomDocument& doc) const
{
    Q_UNUSED(writer);
    QDomElement el(m_ptrSettings->options().toXml(doc, QString::fromLatin1("pdf-export")));
    QString const path(m_ptrSettings->outputPath());
    if (!path.isEmpty())
    {
        el.setAttribute(QString::fromLatin1("outputPath"), path);
    }
    return el;
}

void
Filter::loadSettings(ProjectReader const& reader, QDomElement const& filters_el)
{
    Q_UNUSED(reader);
    QDomElement const el(filters_el.namedItem("pdf-export").toElement());
    PdfExportOptions options(PdfExportOptions::fromXml(el));
    m_ptrSettings->setOptions(options);
    if (!el.isNull() && el.hasAttribute(QString::fromLatin1("outputPath")))
    {
        m_ptrSettings->setOutputPath(el.attribute(QString::fromLatin1("outputPath")));
    }
    if (m_ptrOptionsWidget.get() != 0)
    {
        m_ptrOptionsWidget->reloadFromSettings();
    }
}

IntrusivePtr<Task>
Filter::createTask(
    PageId const& page_id,
    IntrusivePtr<ThumbnailPixmapCache> const& thumbnail_cache,
    OutputFileNameGenerator const& out_file_name_gen,
    bool batch)
{
    return IntrusivePtr<Task>(
        new Task(
            IntrusivePtr<Filter>(this), m_ptrSettings, thumbnail_cache,
            page_id, out_file_name_gen, batch
        )
    );
}

IntrusivePtr<CacheDrivenTask>
Filter::createCacheDrivenTask(OutputFileNameGenerator const& out_file_name_gen)
{
    return IntrusivePtr<CacheDrivenTask>(
        new CacheDrivenTask(m_ptrSettings, out_file_name_gen)
    );
}

void
Filter::exportPdf()
{
    if (m_ptrOptionsWidget.get() != 0)
    {
        m_ptrOptionsWidget->exportPdf();
    }
}

void
Filter::setExportContext(
    IntrusivePtr<ProjectPages> const& pages,
    OutputFileNameGenerator const& out_file_name_gen,
    output::Settings* output_settings,
    page_layout::Settings* layout_settings)
{
    m_ptrPages = pages;
    m_ptrOutputSettings.reset(output_settings);
    m_ptrLayoutSettings.reset(layout_settings);
    if (m_ptrOptionsWidget.get() != 0)
    {
        m_ptrOptionsWidget->setExportContext(
            pages, out_file_name_gen, output_settings, layout_settings
        );
    }
}

PdfPixelDensity
Filter::outputDensity(PageId const& page_id) const
{
    return outputDensityForPage(
        page_id, m_ptrOutputSettings.get(), m_ptrLayoutSettings.get()
    );
}

} // namespace pdf_export
