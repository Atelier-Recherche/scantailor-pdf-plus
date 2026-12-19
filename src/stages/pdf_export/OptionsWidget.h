#ifndef PDF_EXPORT_OPTIONSWIDGET_H_
#define PDF_EXPORT_OPTIONSWIDGET_H_

#include "FilterOptionsWidget.h"
#include "IntrusivePtr.h"
#include "OutputFileNameGenerator.h"
#include "PageId.h"
#include "PdfAssembler.h"
#include "ui_PdfExportOptionsWidget.h"

class ProjectPages;
class QTimer;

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

class Settings;

class OptionsWidget : public FilterOptionsWidget, private Ui::PdfExportOptionsWidget
{
    Q_OBJECT
public:
    OptionsWidget(
        IntrusivePtr<Settings> const& settings,
        IntrusivePtr<ProjectPages> const& pages);

    virtual ~OptionsWidget();

    void setExportContext(
        IntrusivePtr<ProjectPages> const& pages,
        OutputFileNameGenerator const& out_file_name_gen,
        output::Settings* output_settings,
        page_layout::Settings* layout_settings);

    void preUpdateUI(PageId const& page_id);

    void postUpdateUI();

    void reloadFromSettings();

public slots:
    void exportPdf();

private slots:
    void browse();
    void optionsChanged();
    void updateEstimate();
    void updateQualityEnabled();

private:
    PdfExportOptions currentOptions() const;
    void applyOptionsToUi(PdfExportOptions const& options);
    void persistOptions();
    void refreshPageSizePreview();
    PdfPixelDensity densityForPage(PageId const& page_id) const;
    QString defaultPath() const;
    static QString formatBytes(qint64 bytes);

    IntrusivePtr<Settings> m_ptrSettings;
    IntrusivePtr<ProjectPages> m_ptrPages;
    IntrusivePtr<output::Settings> m_ptrOutputSettings;
    IntrusivePtr<page_layout::Settings> m_ptrLayoutSettings;
    OutputFileNameGenerator m_outFileNameGen;
    PageId m_pageId;
    QTimer* m_pEstimateTimer;
    bool m_ignoreChanges;
};

} // namespace pdf_export

#endif
