find_package(KF6 REQUIRED Notifications)

ecm_qt_declare_logging_category(libwakka-backend-packagekit-logging-category_SRCS
    HEADER libwakka_backend_packagekit_debug.h
    IDENTIFIER LIBWAKKA_BACKEND_PACKAGEKIT_LOG
    CATEGORY_NAME org.javos.wakka.backend.packagekit
    DESCRIPTION "libwakka (backend - PackageKit)"
    EXPORT WAKKA
)

add_library(libwakka-backend-packagekit-logging-category STATIC
    ${libwakka-backend-packagekit-logging-category_SRCS}
)

set_property(TARGET libwakka-backend-packagekit-logging-category PROPERTY POSITION_INDEPENDENT_CODE ON)

target_link_libraries(libwakka-backend-packagekit-logging-category
    PRIVATE
        Qt::Core
)

#packagekit-backend
set(packagekit-backend_SRCS
    PackageKitBackend.cpp
    PackageKitResource.cpp
    PackageKitDependencies.cpp
    AppPackageKitResource.cpp
    PKTransaction.cpp
    PackageKitUpdater.cpp
    PackageKitMessages.cpp
    PackageKitSourcesBackend.cpp
    LocalFilePKResource.cpp
    PKResolveTransaction.cpp
    pkui.qrc
)

kcoreaddons_add_plugin(packagekit-backend SOURCES ${packagekit-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
kde_target_enable_exceptions(packagekit-backend PRIVATE)
target_link_libraries(packagekit-backend
    PRIVATE
        Wakka::Common
        Qt::Core
        Qt::Concurrent
        PK::packagekitqt6
        KF6::ConfigGui
        KF6::KIOCore
        KF6::KIOGui
        KF6::Archive
        AppStreamQt
        QCoro::Core
        libwakka-backend-packagekit-logging-category
)

if (TARGET PkgConfig::Markdown)
    target_compile_definitions(packagekit-backend PRIVATE -DWITH_MARKDOWN)
    target_link_libraries(packagekit-backend PRIVATE PkgConfig::Markdown)
endif()

install(FILES packagekit-backend-categories.xml DESTINATION ${KDE_INSTALL_DATADIR}/libwakka/categories)

install(FILES org.javos.wakka.packagekit.appdata.xml DESTINATION ${KDE_INSTALL_METAINFODIR} )

option(PACKAGEKIT_AUTOREMOVE "Enable auto-removing unused dependencies when removing packages with PackageKit." "OFF")
if (PACKAGEKIT_AUTOREMOVE)
    add_definitions(-DPACKAGEKIT_AUTOREMOVE)
endif()
