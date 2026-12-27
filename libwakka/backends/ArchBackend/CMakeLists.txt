ecm_qt_declare_logging_category(libwakka-backend-arch-logging-category_SRCS
    HEADER libwakka_backend_arch_debug.h
    IDENTIFIER LIBWAKKA_BACKEND_ARCH_LOG
    CATEGORY_NAME org.javos.wakka.backend.arch
    DESCRIPTION "libwakka (backend - Arch ALPM/AUR)"
    EXPORT WAKKA
)

add_library(libwakka-backend-arch-logging-category STATIC
    ${libwakka-backend-arch-logging-category_SRCS}
)
set_property(TARGET libwakka-backend-arch-logging-category PROPERTY POSITION_INDEPENDENT_CODE ON)
target_link_libraries(libwakka-backend-arch-logging-category PRIVATE Qt::Core)

set(arch-backend_SRCS
    ArchBackend.cpp
    ArchResource.cpp
    ArchTransaction.cpp
    ArchUpdater.cpp
    ArchSourcesBackend.cpp
)

kcoreaddons_add_plugin(arch-backend SOURCES ${arch-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
target_link_libraries(arch-backend
    PRIVATE
        Wakka::Common
        Qt::Core
        Qt::Concurrent
        Qt::Network
        KF6::CoreAddons
        KF6::ConfigCore
        KF6::I18n
        KF6::KIOGui
        AppStreamQt
        alpm
        libwakka-backend-arch-logging-category
)

install(FILES arch-backend-categories.xml DESTINATION ${KDE_INSTALL_DATADIR}/libwakka/categories)
