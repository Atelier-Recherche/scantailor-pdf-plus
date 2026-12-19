#ifndef PDF_EXPORT_TASK_H_
#define PDF_EXPORT_TASK_H_

#include "FilterResult.h"
#include "IntrusivePtr.h"
#include "NonCopyable.h"
#include "OutputFileNameGenerator.h"
#include "PageId.h"
#include "RefCountable.h"
#include "acceleration/AcceleratableOperations.h"
#include <memory>

class TaskStatus;
class ThumbnailPixmapCache;

namespace pdf_export
{

class Filter;
class Settings;

class Task : public RefCountable
{
    DECLARE_NON_COPYABLE(Task)
public:
    Task(
        IntrusivePtr<Filter> const& filter,
        IntrusivePtr<Settings> const& settings,
        IntrusivePtr<ThumbnailPixmapCache> const& thumbnail_cache,
        PageId const& page_id,
        OutputFileNameGenerator const& out_file_name_gen,
        bool batch);

    virtual ~Task();

    FilterResultPtr process(
        TaskStatus const& status,
        std::shared_ptr<AcceleratableOperations> const& accel_ops);

private:
    class UiUpdater;

    IntrusivePtr<Filter> m_ptrFilter;
    IntrusivePtr<Settings> m_ptrSettings;
    IntrusivePtr<ThumbnailPixmapCache> m_ptrThumbnailCache;
    PageId m_pageId;
    OutputFileNameGenerator m_outFileNameGen;
    bool m_batchProcessing;
};

} // namespace pdf_export

#endif
