PROJECT("PDF Export Filter")

INCLUDE_DIRECTORIES(BEFORE "${CMAKE_CURRENT_BINARY_DIR}")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src/stages/output")
INCLUDE_DIRECTORIES("${CMAKE_SOURCE_DIR}/src/stages/page_layout")

SET(
    sources
    Filter.cpp Filter.h
    OptionsWidget.cpp OptionsWidget.h
    Task.cpp Task.h
    CacheDrivenTask.cpp CacheDrivenTask.h
    Settings.cpp Settings.h
    OutputDensity.cpp OutputDensity.h
)
SOURCE_GROUP("Sources" FILES ${sources})

FILE(GLOB ui_files "ui/*.ui")
SOURCE_GROUP("UI Files" FILES ${ui_files})

IF(QT_DEFAULT_MAJOR_VERSION EQUAL 5)
    QT5_WRAP_UI(ui_sources ${ui_files})
ELSE()
    QT6_WRAP_UI(ui_sources ${ui_files})
ENDIF()

ADD_LIBRARY(pdf_export STATIC ${sources} ${ui_sources})
IF(QT_DEFAULT_MAJOR_VERSION EQUAL 5)
    TARGET_LINK_LIBRARIES(pdf_export Qt5::Widgets Qt5::Xml output page_layout)
ELSE()
    TARGET_LINK_LIBRARIES(pdf_export Qt6::Widgets Qt6::Xml output page_layout)
ENDIF()
ADD_DEPENDENCIES(pdf_export toplevel_ui_sources)

TRANSLATION_SOURCES(scantailor-experimental ${sources} ${ui_files})
