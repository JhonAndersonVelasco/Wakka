set(localpackage-backend_SRCS
    LocalPackageBackend.cpp
    LocalPackageResource.cpp
    LocalPackageTransaction.cpp
)

kcoreaddons_add_plugin(localpackage-backend SOURCES ${localpackage-backend_SRCS} INSTALL_NAMESPACE "wakka-backends")
target_link_libraries(localpackage-backend
    PRIVATE
        Wakka::Common
        Qt::Core
        KF6::CoreAddons
        KF6::I18n
        KF6::KIOGui
)
