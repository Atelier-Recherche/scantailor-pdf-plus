#ifndef PDF_EXPORT_SETTINGS_H_
#define PDF_EXPORT_SETTINGS_H_

#include "NonCopyable.h"
#include "PdfAssembler.h"
#include "RefCountable.h"
#include <QMutex>
#include <QString>

namespace pdf_export
{

class Settings : public RefCountable
{
    DECLARE_NON_COPYABLE(Settings)
public:
    Settings();

    PdfExportOptions options() const;

    void setOptions(PdfExportOptions const& options);

    QString outputPath() const;

    void setOutputPath(QString const& path);

private:
    mutable QMutex m_mutex;
    PdfExportOptions m_options;
    QString m_outputPath;
};

} // namespace pdf_export

#endif
