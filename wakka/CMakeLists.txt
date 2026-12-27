add_subdirectory(icons)
if(BUILD_TESTING)
    add_subdirectory(autotests)
endif()

include_directories(${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/..)

ecm_qt_declare_logging_category(plasma_wakka_SRCS HEADER wakka_debug.h IDENTIFIER WAKKA_LOG CATEGORY_NAME org.javos.wakka DESCRIPTION "Wakka" EXPORT WAKKA)
kconfig_add_kcfg_files(plasma_wakka_SRCS wakkasettings.kcfgc GENERATE_MOC)

if (TARGET KF6::UserFeedbackCore)
    kconfig_add_kcfg_files(plasma_wakka_SRCS plasmauserfeedback.kcfgc GENERATE_MOC)
endif()

# Avoid problems with sign conversion by warning about them. Selectively in this file because we know there's been
# problems in the past. Ideally we'd move towards applying this everywhere.
# ES.100: Don’t mix signed and unsigned arithmetic
# https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#res-mix
# https://bugs.kde.org/show_bug.cgi?id=513676
set_source_files_properties(WakkaObject.cpp PROPERTIES COMPILE_OPTIONS "-Wsign-conversion")

add_executable(wakka ${plasma_wakka_SRCS}
    main.cpp
    WakkaObject.cpp
    WakkaDeclarativePlugin.cpp

    AbstractAppsModel.cpp
    OdrsAppsModel.cpp
    FeaturedModel.cpp
    LimitedRowCountProxyModel.cpp
    UnityLauncher.cpp
    ReadFile.cpp
    PowerManagementInterface.cpp
    JavMaintenanceManager.cpp
    JavPreferences.cpp

    WakkaObject.h
    WakkaDeclarativePlugin.h

    FeaturedModel.h
    UnityLauncher.h
    ReadFile.h
    JavMaintenanceManager.h
    JavPreferences.h


    resources.qrc
)
add_executable(Wakka::App ALIAS wakka)
set_target_properties(wakka PROPERTIES INSTALL_RPATH ${CMAKE_INSTALL_FULL_LIBDIR}/wakka)

target_link_libraries(wakka PUBLIC
                                     KF6::Crash
                                     KF6::DBusAddons
                                     KF6::I18n
                                     KF6::ConfigGui
                                     KF6::KIOCore
                                     KF6::KIOGui
                                     KF6::WindowSystem
                                     KF6::Notifications
                                     KF6::JobWidgets
                                     KF6::StatusNotifierItem
                                     KF6::I18nQml
                                     KirigamiApp
                                     Qt::Widgets
                                     Qt::Quick
                                     Qt::QuickControls2
                                     Qt::Concurrent
                                     Wakka::Common
)

if (TARGET Qt::WebView)
    target_link_libraries(wakka PUBLIC Qt::WebView)
    target_compile_definitions(wakka PUBLIC -DWITH_QTWEBVIEW=1)
else()
    target_compile_definitions(wakka PUBLIC -DWITH_QTWEBVIEW=0)
endif()

if (TARGET KF6::UserFeedbackCore)
    target_link_libraries(wakka PRIVATE KF6::UserFeedbackCore)
    target_compile_definitions(wakka PRIVATE WITH_FEEDBACK=1)
endif()

install(TARGETS wakka ${KDE_INSTALL_TARGETS_DEFAULT_ARGS})

# if (BUILD_DummyBackend)
#     target_compile_definitions(wakka PRIVATE $<$<CONFIG:Debug>:QT_QML_DEBUG=1>)
# endif()

# Standard desktop file accepts local files as input (.pkg.tar.zst, .deb, .AppImage, .flatpak).
set(DesktopNoDisplay "false")
set(DesktopMimeType "application/x-zstd-compressed-tar;application/x-compressed-tar;application/x-xz-compressed-tar;application/vnd.debian.binary-package;application/x-deb;application/vnd.appimage;application/x-iso9660-appimage;application/vnd.flatpak;application/vnd.flatpak.repo;application/vnd.flatpak.ref;")
set(DesktopExec "wakka %F")
# Make sure the main entry doesn't have alias
set(DesktopAliasFor "")
configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.desktop)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.desktop DESTINATION ${KDE_INSTALL_APPDIR} )

# All hidden helper entries below launch Wakka, map them to the main entry
set(DesktopAliasFor "X-KDE-AliasFor=org.javos.wakka")

# Support appstream:// URI
set(DesktopNoDisplay "true")
set(DesktopMimeType "x-scheme-handler/appstream;")
set(DesktopExec "wakka %U")
configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.urlhandler.desktop)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.urlhandler.desktop DESTINATION ${KDE_INSTALL_APPDIR} )

if(Flatpak_FOUND)
    # support Flatpak flatpak+https URI
    set(DesktopNoDisplay "true")
    set(DesktopMimeType "x-scheme-handler/flatpak+https;")
    set(DesktopExec "wakka %U")
    configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.flatpak.desktop)
    install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.flatpak.desktop DESTINATION ${KDE_INSTALL_APPDIR} )
endif()

# support snap:/ URI
set(DesktopNoDisplay "true")
set(DesktopMimeType "x-scheme-handler/snap;")
set(DesktopExec "wakka %U")
configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.snap.desktop)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.snap.desktop DESTINATION ${KDE_INSTALL_APPDIR} )

if(EXISTS "/etc/debian_version")
    set(DesktopNoDisplay "true")
    set(DesktopMimeType "x-scheme-handler/apt")
    set(DesktopExec "wakka %U")
    configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.apt.urlhandler.desktop)
    install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.apt.urlhandler.desktop DESTINATION ${KDE_INSTALL_APPDIR} )
endif()

# Support local AppStream files
set(DesktopNoDisplay "true")
set(DesktopMimeType "application/x-freedesktop-appstream-component")
set(DesktopExec "wakka --backends appstream-preview %U")
configure_file(org.javos.wakka.desktop.cmake ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.appstreampreview.desktop)
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/org.javos.wakka.appstreampreview.desktop DESTINATION ${KDE_INSTALL_APPDIR} )

install(FILES plasmawakkaui.rc DESTINATION ${KDE_INSTALL_KXMLGUIDIR}/wakka RENAME wakkaui.rc)
install(FILES org.javos.wakka.appdata.xml DESTINATION ${KDE_INSTALL_METAINFODIR} )
install(FILES wakkasettings.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})
install(FILES org.javos.wakka.tray.desktop DESTINATION ${KDE_INSTALL_AUTOSTARTDIR})
