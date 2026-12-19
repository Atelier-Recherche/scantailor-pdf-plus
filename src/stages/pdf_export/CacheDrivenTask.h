#ifndef PDF_EXPORT_CACHEDRIVENTASK_H_
#define PDF_EXPORT_CACHEDRIVENTASK_H_

#include "IntrusivePtr.h"
#include "NonCopyable.h"
#include "OutputFileNameGenerator.h"
#include "RefCountable.h"

class PageInfo;
class AbstractFilterDataCollector;

namespace pdf_export
{

class Settings;

class CacheDrivenTask : public RefCountable
{
    DECLARE_NON_COPYABLE(CacheDrivenTask)
public:
    CacheDrivenTask(
        IntrusivePtr<Settings> const& settings,
        OutputFileNameGenerator const& out_file_name_gen);

    virtual ~CacheDrivenTask();

    void process(PageInfo const& page_info, AbstractFilterDataCollector* collector);

private:
    IntrusivePtr<Settings> m_ptrSettings;
    OutputFileNameGenerator m_outFileNameGen;
};

} // namespace pdf_export

#endif
