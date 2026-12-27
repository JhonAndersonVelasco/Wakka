if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(dummy-backend_SRCS
    DummyResource.cpp
    DummyBackend.cpp
    DummyReviewsBackend.cpp
    DummyTransaction.cpp
    DummySourcesBackend.cpp
    resources.qrc
)

kcoreaddons_add_plugin(dummy-backend SOURCES ${dummy-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
target_link_libraries(dummy-backend
    Qt::Core
    Qt::Widgets
    KF6::CoreAddons
    KF6::ConfigCore
    Wakka::Common
)

install(FILES dummy-backend-categories.xml DESTINATION ${KDE_INSTALL_DATADIR}/libwakka/categories)
