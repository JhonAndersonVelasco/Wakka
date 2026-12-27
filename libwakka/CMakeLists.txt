add_definitions(-DTRANSLATION_DOMAIN=\"libwakka\")

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/config-paths.h.cmake ${CMAKE_CURRENT_BINARY_DIR}/config-paths.h)

add_subdirectory(backends)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

if (TARGET AppStreamQt)
    add_library(WakkaAppStreamIntegration STATIC
        appstream/AppStreamIntegration.cpp
    )
    kconfig_target_kcfg_file(WakkaAppStreamIntegration FILE ${CMAKE_CURRENT_SOURCE_DIR}/appstream/wakka-appstream-settings.kcfg CLASS_NAME AppstreamSettings INHERITS KCoreConfigSkeleton)
    target_link_libraries(WakkaAppStreamIntegration KF6::CoreAddons KF6::ConfigCore AppStreamQt)
    set_property(TARGET WakkaAppStreamIntegration PROPERTY POSITION_INDEPENDENT_CODE ON)
    install(FILES appstream/wakka-appstream-settings.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
endif()

set(wakkacommon_SRCS
    Category/Category.cpp
    Category/CategoryModel.cpp
    Category/CategoriesReader.cpp
    ReviewsBackend/AbstractReviewsBackend.cpp
    ReviewsBackend/Rating.cpp
    ReviewsBackend/Review.cpp
    ReviewsBackend/ReviewsModel.cpp
    Transaction/AddonList.cpp
    Transaction/Transaction.cpp
    Transaction/TransactionListener.cpp
    Transaction/TransactionModel.cpp
    UpdateModel/UpdateItem.cpp
    UpdateModel/UpdateModel.cpp
    resources/WakkaAction.cpp
    resources/ResourcesModel.cpp
    resources/ResourcesProxyModel.cpp
    resources/PackageState.cpp
    resources/ResourcesUpdatesModel.cpp
    resources/StandardBackendUpdater.cpp
    resources/SourcesModel.cpp
    resources/AbstractResourcesBackend.cpp
    resources/AbstractResource.cpp
    resources/AbstractBackendUpdater.cpp
    resources/AbstractSourcesBackend.cpp
    WakkaBackendsFactory.cpp
    ScreenshotsModel.cpp
    ApplicationAddonsModel.cpp
    CachedNetworkAccessManager.cpp
    LazyIconResolver.cpp

    utils.h
    utilscoro.cpp
    utilscoro.h
)

ecm_qt_declare_logging_category(wakkacommon_SRCS
    HEADER libwakka_debug.h
    IDENTIFIER LIBWAKKA_LOG
    CATEGORY_NAME org.javos.wakka.backend
    DESCRIPTION "libwakka"
    EXPORT WAKKA
)

add_library(WakkaCommon ${wakkacommon_SRCS})
if(TARGET AppStreamQt)
    target_sources(WakkaCommon PRIVATE
        appstream/OdrsReviewsBackend.cpp
        appstream/OdrsReviewsJob.cpp
        appstream/AppStreamConcurrentPool.cpp
        appstream/AppStreamIntegration.cpp
        appstream/AppStreamUtils.cpp
    )
    kconfig_target_kcfg_file(WakkaCommon FILE ${CMAKE_CURRENT_SOURCE_DIR}/appstream/wakka-appstream-settings.kcfg CLASS_NAME AppstreamSettings INHERITS KCoreConfigSkeleton)
    target_link_libraries(WakkaCommon PRIVATE
        Qt::Concurrent
        KF6::IconThemes
        AppStreamQt
    )
    kde_source_files_enable_exceptions(appstream/AppStreamUtils.cpp)
endif()

target_link_libraries(WakkaCommon
PUBLIC
    Qt::Core
    Qt::Qml
    Qt::Gui
    KF6::I18n
    QCoro::Core
PRIVATE
    KF6::CoreAddons
    KF6::ConfigCore
    KF6::KIOCore
)
add_library(Wakka::Common ALIAS WakkaCommon)

generate_export_header(WakkaCommon)

target_include_directories(WakkaCommon PRIVATE ${PHONON_INCLUDES} PUBLIC ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR})

install(TARGETS WakkaCommon DESTINATION ${KDE_INSTALL_LIBDIR}/wakka)
install(FILES resources/wakka.notifyrc DESTINATION ${KDE_INSTALL_KNOTIFYRCDIR})
