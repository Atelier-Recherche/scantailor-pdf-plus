#ifndef PDF_EXPORT_FILTER_H_
#define PDF_EXPORT_FILTER_H_

#include "AbstractFilter.h"
#include "IntrusivePtr.h"
#include "NonCopyable.h"
#include "PageView.h"
#include "PdfAssembler.h"
#include "SafeDeletingQObjectPtr.h"
#include <QCoreApplication>

class PageId;
class PageSelectionAccessor;
class ProjectPages;
class OutputFileNameGenerator;
class ThumbnailPixmapCache;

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

class OptionsWidget;
class Task;
class CacheDrivenTask;
class Settings;

class Filter : public AbstractFilter
{
    DECLARE_NON_COPYABLE(Filter)
    Q_DECLARE_TR_FUNCTIONS(pdf_export::Filter)
public:
    Filter(
        IntrusivePtr<ProjectPages> const& pages,
        PageSelectionAccessor const& page_selection_accessor);

    virtual ~Filter();

    virtual QString getName() const;

    virtual PageView getView() const;

    virtual void performRelinking(AbstractRelinker const& relinker);

    virtual void preUpdateUI(FilterUiInterface* ui, PageId const& page_id);

    virtual QDomElement saveSettings(
        ProjectWriter const& writer, QDomDocument& doc) const;

    virtual void loadSettings(
        ProjectReader const& reader, QDomElement const& filters_el);

    IntrusivePtr<Task> createTask(
        PageId const& page_id,
        IntrusivePtr<ThumbnailPixmapCache> const& thumbnail_cache,
        OutputFileNameGenerator const& out_file_name_gen,
        bool batch);

    IntrusivePtr<CacheDrivenTask> createCacheDrivenTask(
        OutputFileNameGenerator const& out_file_name_gen);

    void setExportContext(
        IntrusivePtr<ProjectPages> const& pages,
        OutputFileNameGenerator const& out_file_name_gen,
        output::Settings* output_settings,
        page_layout::Settings* layout_settings);

    PdfPixelDensity outputDensity(PageId const& page_id) const;

    void exportPdf();

    OptionsWidget* optionsWidget()
    {
        return m_ptrOptionsWidget.get();
    }

    Settings* getSettings()
    {
        return m_ptrSettings.get();
    }

private:
    IntrusivePtr<ProjectPages> m_ptrPages;
    IntrusivePtr<Settings> m_ptrSettings;
    IntrusivePtr<output::Settings> m_ptrOutputSettings;
    IntrusivePtr<page_layout::Settings> m_ptrLayoutSettings;
    SafeDeletingQObjectPtr<OptionsWidget> m_ptrOptionsWidget;
};

} // namespace pdf_export

#endif
