ecm_qt_declare_logging_category(libwakka-backend-rpm-ostree-logging-category_SRCS
    HEADER libwakka_rpm-ostree_debug.h
    IDENTIFIER RPMOSTREE_LOG
    CATEGORY_NAME org.javos.wakka.backend.rpm-ostree
    DESCRIPTION "libwakka (backend - rpm-ostree)"
    EXPORT WAKKA
)

add_library(libwakka-backend-rpm-ostree-logging-category STATIC
    ${libwakka-backend-rpm-ostree-logging-category_SRCS}
)

set_property(TARGET libwakka-backend-rpm-ostree-logging-category PROPERTY POSITION_INDEPENDENT_CODE ON)

target_link_libraries(libwakka-backend-rpm-ostree-logging-category
    PRIVATE
        Qt::Core
)

set(rpm-ostree-backend_SRCS
    OstreeFormat.cpp
    RpmOstreeResource.cpp
    RpmOstreeBackend.cpp
    RpmOstreeTransaction.cpp
)

if(RpmOstree_FOUND)
    find_file(RpmOstreeDBusInterface org.projectatomic.rpmostree1.xml /usr/share/dbus-1/interfaces/)
else()
    set(RpmOstreeDBusInterface org.projectatomic.rpmostree1.xml)
endif()
qt_add_dbus_interface(rpm-ostree-backend_SRCS ${RpmOstreeDBusInterface} RpmOstreeDBusInterface)

kcoreaddons_add_plugin(rpm-ostree-backend SOURCES ${rpm-ostree-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
target_link_libraries(rpm-ostree-backend
    PRIVATE
        Wakka::Common
        Qt::DBus
        KF6::ConfigCore
        KF6::CoreAddons
        KF6::I18n
        PkgConfig::Ostree
        AppStreamQt
        libwakka-backend-rpm-ostree-logging-category
)

install(FILES rpm-ostree-backend-categories.xml DESTINATION ${KDE_INSTALL_DATADIR}/libwakka/categories)
