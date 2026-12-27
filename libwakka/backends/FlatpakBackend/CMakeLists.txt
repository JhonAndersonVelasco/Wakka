ecm_qt_declare_logging_category(libwakka-backend-flatpak-logging-category_SRCS
    HEADER libwakka_backend_flatpak_debug.h
    IDENTIFIER LIBWAKKA_BACKEND_FLATPAK_LOG
    CATEGORY_NAME org.javos.wakka.backend.flatpak
    DESCRIPTION "libwakka (backend - Flatpak)"
    EXPORT WAKKA
)

add_library(libwakka-backend-flatpak-logging-category STATIC
    ${libwakka-backend-flatpak-logging-category_SRCS}
)

set_property(TARGET libwakka-backend-flatpak-logging-category PROPERTY POSITION_INDEPENDENT_CODE ON)

target_link_libraries(libwakka-backend-flatpak-logging-category
    PRIVATE
        Qt::Core
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(flatpak-backend_SRCS
    FlatpakResource.cpp
    FlatpakBackend.cpp
    FlatpakFetchDataJob.cpp
    FlatpakSourcesBackend.cpp
    FlatpakJobTransaction.cpp
    FlatpakTransactionThread.cpp
    FlatpakRefreshAppstreamMetadataJob.cpp
    FlatpakPermission.cpp
    resources.qrc
)

kcoreaddons_add_plugin(flatpak-backend SOURCES ${flatpak-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
kde_target_enable_exceptions(flatpak-backend PRIVATE)
target_link_libraries(flatpak-backend
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::Concurrent
        KF6::CoreAddons
        KF6::ConfigCore
        KF6::KIOGui
        Wakka::Common
        AppStreamQt
        PkgConfig::Flatpak
        QCoro::Core
        libwakka-backend-flatpak-logging-category
)

if (NOT Flatpak_VERSION VERSION_LESS 1.1.2)
    target_compile_definitions(flatpak-backend PRIVATE -DFLATPAK_VERBOSE_PROGRESS -DFLATPAK_LIST_UNUSED_REFS)
endif()

install(FILES flatpak-backend-categories.xml DESTINATION ${KDE_INSTALL_DATADIR}/libwakka/categories)

if (Flatpak_VERSION VERSION_LESS 1.10.2)
    target_compile_definitions(flatpak-backend PRIVATE -DFLATPAK_EXTERNC_REQUIRED)
endif()

install(FILES org.javos.wakka.flatpak.appdata.xml DESTINATION ${KDE_INSTALL_METAINFODIR} )

ecm_install_icons(
    ICONS
        sc-apps-flatpak-wakka.svg
    DESTINATION ${KDE_INSTALL_ICONDIR}
    THEME hicolor
)
