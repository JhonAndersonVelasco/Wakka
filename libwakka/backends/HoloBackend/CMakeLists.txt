set(holo-backend_SRCS
    HoloResource.h
    HoloResource.cpp
    HoloBackend.h
    HoloBackend.cpp
    HoloTransaction.h
    HoloTransaction.cpp
    dbushelpers.h
)

set(atomupd1_xml com.steampowered.Atomupd1.xml)
set_source_files_properties(${atomupd1_xml} PROPERTIES
    INCLUDE "dbushelpers.h"
    NA_NAMESPACE TRUE
)
qt_add_dbus_interface(holo-backend_SRCS ${atomupd1_xml} atomupd1)
qt_add_dbus_interface(holo-backend_SRCS org.freedesktop.DBus.Properties.xml dbusproperties_interface)

ecm_qt_declare_logging_category(holo-backend_SRCS
    HEADER libwakka_holo_debug.h
    IDENTIFIER LIBWAKKA_BACKEND_HOLO_LOG
    CATEGORY_NAME org.javos.wakka.backend.holo
    DESCRIPTION "libwakka (backend - Holo)"
    EXPORT WAKKA
)

kcoreaddons_add_plugin(holo-backend SOURCES ${holo-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")

add_library(libwakka-backend-holo-logging-category STATIC
    ${libwakka-backend-holo-logging-category_SRCS}
)

set_property(TARGET libwakka-backend-holo-logging-category PROPERTY POSITION_INDEPENDENT_CODE ON)

target_link_libraries(libwakka-backend-holo-logging-category
    PRIVATE
        Qt::Core
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

target_link_libraries(holo-backend
    Qt::Core
    Qt::Widgets
    Qt::DBus
    KF6::CoreAddons
    KF6::ConfigCore
    Wakka::Common
)
