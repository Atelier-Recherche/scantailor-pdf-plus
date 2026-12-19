#include "Settings.h"
#include <QMutexLocker>

namespace pdf_export
{

Settings::Settings()
    : m_options(PdfExportOptions::fromSettings())
{
}

PdfExportOptions
Settings::options() const
{
    QMutexLocker const locker(&m_mutex);
    return m_options;
}

void
Settings::setOptions(PdfExportOptions const& options)
{
    QMutexLocker const locker(&m_mutex);
    m_options = options;
    m_options.clamp();
}

QString
Settings::outputPath() const
{
    QMutexLocker const locker(&m_mutex);
    return m_outputPath;
}

void
Settings::setOutputPath(QString const& path)
{
    QMutexLocker const locker(&m_mutex);
    m_outputPath = path;
}

} // namespace pdf_export
