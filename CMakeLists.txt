cmake_minimum_required(VERSION 3.21)
project(Paraelio VERSION 1.6.4 LANGUAGES CXX)

set(MUSE_BACKEND_DIR "" CACHE PATH "muse-backend checkout with a built dist/muse-backend")

find_package(Qt6 6.7 REQUIRED COMPONENTS Quick QuickControls2 Network)
qt_standard_project_setup(REQUIRES 6.7)
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.8)
    qt_policy(SET QTP0004 NEW)
endif()

find_package(LibArchive REQUIRED)
add_library(paraelio_logging STATIC src/Logging.cpp src/Logging.h)
target_compile_features(paraelio_logging PUBLIC cxx_std_17)
target_link_libraries(paraelio_logging PUBLIC Qt6::Core)

add_library(paraelio_update_files STATIC src/UpdateInstall.cpp src/UpdatePackage.cpp src/UpdateRepository.h)
target_compile_features(paraelio_update_files PUBLIC cxx_std_17)
target_link_libraries(paraelio_update_files PUBLIC Qt6::Core PRIVATE LibArchive::LibArchive)

qt_add_executable(paraelio-updater src/UpdateHelper.cpp)
target_link_libraries(paraelio-updater PRIVATE paraelio_update_files paraelio_logging)

qt_add_executable(paraelio
    src/main.cpp
    src/SocketClient.cpp
    src/SocketClient.h
    src/Artwork.cpp
    src/Artwork.h
)
target_compile_features(paraelio PRIVATE cxx_std_17)
target_include_directories(paraelio PRIVATE src)
target_link_libraries(paraelio PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network paraelio_update_files paraelio_logging)
target_compile_definitions(paraelio PRIVATE PARAELIO_VERSION="${PROJECT_VERSION}")

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(paraelio
    URI Paraelio
    SOURCES
        src/PlayerController.cpp src/PlayerController.h
        src/LyricsController.cpp src/LyricsController.h
        src/DownloadsController.cpp src/DownloadsController.h
        src/AccountController.cpp src/AccountController.h
        src/BrowserCatalog.cpp src/BrowserCatalog.h
        src/PlaylistController.cpp src/PlaylistController.h
        src/PreferencesController.cpp src/PreferencesController.h
        src/Appearance.cpp src/Appearance.h
        src/UpdateController.cpp src/UpdateController.h
    QML_FILES
        qml/Main.qml
        qml/MainHeader.qml
        qml/Theme.qml
        qml/Stage.qml
        qml/LyricsPanel.qml
        qml/DownloadsDialog.qml
        qml/DownloadRow.qml
        qml/BrowserPanel.qml
        qml/QueuePanel.qml
        qml/ActionButton.qml
        qml/AccountDialog.qml
        qml/PreferencesDialog.qml
        qml/UpdateDialog.qml
        qml/PlaylistDialog.qml
        qml/PlaylistPicker.qml
        qml/TrackRow.qml
        qml/Glyph.qml
    RESOURCES assets/placeholder.png
)

include(GNUInstallDirs)
install(TARGETS paraelio RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES LICENSE ARTWORK.md DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/paraelio)

if(NOT MUSE_BACKEND_DIR STREQUAL "")
    set(backend_executable "${MUSE_BACKEND_DIR}/dist/muse-backend")
    set(backend_license "${MUSE_BACKEND_DIR}/LICENSE")
    execute_process(COMMAND test -f "${backend_executable}" -a -x "${backend_executable}"
        RESULT_VARIABLE backend_executable_check)
    if(NOT backend_executable_check STREQUAL "0")
        message(FATAL_ERROR "MUSE_BACKEND_DIR must contain an executable at ${backend_executable}")
    endif()
    if(NOT EXISTS "${backend_license}" OR IS_DIRECTORY "${backend_license}")
        message(FATAL_ERROR "MUSE_BACKEND_DIR must contain the backend license at ${backend_license}")
    endif()

    set(backend_runtime_dir paraelio-runtime)
    set(backend_build_dir "$<TARGET_FILE_DIR:paraelio>/${backend_runtime_dir}")
    target_compile_definitions(paraelio PRIVATE PARAELIO_BACKEND_PATH="${backend_runtime_dir}/muse-backend")
    add_custom_target(paraelio_runtime
        COMMAND ${CMAKE_COMMAND} -E make_directory "${backend_build_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${backend_executable}" "${backend_license}" "${backend_build_dir}"
        VERBATIM
    )
    add_dependencies(paraelio paraelio_runtime)

    install(PROGRAMS "${backend_build_dir}/muse-backend" DESTINATION "${CMAKE_INSTALL_BINDIR}/${backend_runtime_dir}")
    install(FILES "${backend_build_dir}/LICENSE" DESTINATION "${CMAKE_INSTALL_BINDIR}/${backend_runtime_dir}")
    if(CMAKE_INSTALL_BINDIR STREQUAL "bin")
        install(TARGETS paraelio-updater RUNTIME DESTINATION bin)
        install(PROGRAMS scripts/install-desktop.sh DESTINATION . RENAME install.sh)
        install(FILES assets/paraelio.desktop assets/paraelio.png DESTINATION share/paraelio)
    endif()
endif()

option(BUILD_TESTING "Build the Paraelio tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    find_package(Qt6 6.7 REQUIRED COMPONENTS Test)
    qt_add_executable(discovery_test
        tests/DiscoveryTest.cpp
        src/AccountController.cpp
        src/BrowserCatalog.cpp
        src/PlaylistController.cpp
        src/PreferencesController.cpp
        src/PlayerController.cpp
        src/LyricsController.cpp
        src/DownloadsController.cpp
        src/SocketClient.cpp
        src/Artwork.cpp
    )
    target_compile_features(discovery_test PRIVATE cxx_std_17)
    target_include_directories(discovery_test PRIVATE src)
    target_link_libraries(discovery_test PRIVATE Qt6::Quick Qt6::Network Qt6::Test paraelio_logging)
    add_test(NAME discovery COMMAND discovery_test)
    set_tests_properties(discovery PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_STATE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-state")

    qt_add_executable(runtime_recovery_test
        tests/RuntimeRecoveryTest.cpp
        src/AccountController.cpp
        src/BrowserCatalog.cpp
        src/PlaylistController.cpp
        src/PreferencesController.cpp
        src/PlayerController.cpp
        src/LyricsController.cpp
        src/DownloadsController.cpp
        src/SocketClient.cpp
        src/Artwork.cpp
    )
    target_compile_features(runtime_recovery_test PRIVATE cxx_std_17)
    target_include_directories(runtime_recovery_test PRIVATE src)
    target_link_libraries(runtime_recovery_test PRIVATE Qt6::Quick Qt6::Network Qt6::Test paraelio_logging)
    add_test(NAME runtime_recovery COMMAND runtime_recovery_test)
    set_tests_properties(runtime_recovery PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_STATE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-state")

    qt_add_executable(account_test
        tests/AccountTest.cpp
    )
    qt_add_qml_module(account_test
        URI AccountTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/AccountTestUi"
        SOURCES
            src/AccountController.cpp src/AccountController.h
            src/BrowserCatalog.cpp src/BrowserCatalog.h
        QML_FILES qml/AccountDialog.qml qml/ActionButton.qml qml/Glyph.qml qml/Theme.qml tests/AccountDialogWindow.qml
    )
    target_compile_features(account_test PRIVATE cxx_std_17)
    target_include_directories(account_test PRIVATE src)
    target_link_libraries(account_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME account COMMAND account_test)
    set_tests_properties(account PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(main_header_test tests/MainHeaderTest.cpp)
    qt_add_qml_module(main_header_test
        URI MainHeaderTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/MainHeaderTestUi"
        QML_FILES qml/MainHeader.qml qml/ActionButton.qml qml/Glyph.qml qml/Theme.qml tests/MainHeaderWindow.qml
    )
    target_compile_features(main_header_test PRIVATE cxx_std_17)
    target_link_libraries(main_header_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME main_header COMMAND main_header_test)
    set_tests_properties(main_header PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(browser_catalog_test
        tests/BrowserCatalogTest.cpp
        src/BrowserCatalog.cpp
    )
    target_compile_features(browser_catalog_test PRIVATE cxx_std_17)
    target_include_directories(browser_catalog_test PRIVATE src)
    target_link_libraries(browser_catalog_test PRIVATE Qt6::Core Qt6::Test)
    add_test(NAME browser_catalog COMMAND browser_catalog_test)

    qt_add_executable(playlist_test tests/PlaylistTest.cpp)
    qt_add_qml_module(playlist_test
        URI PlaylistTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/PlaylistTestUi"
        SOURCES src/PlaylistController.cpp src/PlaylistController.h
        QML_FILES qml/PlaylistDialog.qml qml/ActionButton.qml qml/Glyph.qml qml/Theme.qml tests/PlaylistDialogWindow.qml
    )
    target_compile_features(playlist_test PRIVATE cxx_std_17)
    target_include_directories(playlist_test PRIVATE src)
    target_link_libraries(playlist_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME playlist COMMAND playlist_test)
    set_tests_properties(playlist PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(preferences_test tests/PreferencesTest.cpp)
    qt_add_qml_module(preferences_test
        URI PreferencesTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/PreferencesTestUi"
        SOURCES src/PreferencesController.cpp src/PreferencesController.h src/Appearance.cpp src/Appearance.h
        QML_FILES qml/PreferencesDialog.qml qml/ActionButton.qml qml/Glyph.qml qml/Theme.qml tests/PreferencesDialogWindow.qml
    )
    target_compile_features(preferences_test PRIVATE cxx_std_17)
    target_include_directories(preferences_test PRIVATE src)
    target_link_libraries(preferences_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME preferences COMMAND preferences_test)
    set_tests_properties(preferences PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(lyrics_test tests/LyricsTest.cpp)
    qt_add_qml_module(lyrics_test
        URI LyricsTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/LyricsTestUi"
        SOURCES src/LyricsController.cpp src/LyricsController.h
        QML_FILES qml/LyricsPanel.qml qml/Theme.qml qml/ActionButton.qml qml/Glyph.qml tests/LyricsPanelWindow.qml
    )
    target_compile_features(lyrics_test PRIVATE cxx_std_17)
    target_include_directories(lyrics_test PRIVATE src)
    target_link_libraries(lyrics_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME lyrics COMMAND lyrics_test)
    set_tests_properties(lyrics PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(downloads_test tests/DownloadsTest.cpp)
    qt_add_qml_module(downloads_test
        URI DownloadsTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/DownloadsTestUi"
        SOURCES src/DownloadsController.cpp src/DownloadsController.h
        QML_FILES qml/DownloadsDialog.qml qml/DownloadRow.qml qml/Theme.qml qml/ActionButton.qml
            qml/Glyph.qml tests/DownloadsWindow.qml
    )
    target_compile_features(downloads_test PRIVATE cxx_std_17)
    target_include_directories(downloads_test PRIVATE src)
    target_link_libraries(downloads_test PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Test)
    add_test(NAME downloads COMMAND downloads_test)
    set_tests_properties(downloads PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

    qt_add_executable(update_test tests/UpdateControllerTest.cpp)
    qt_add_qml_module(update_test
        URI UpdateTestUi
        OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/UpdateTestUi"
        SOURCES src/UpdateController.cpp src/UpdateController.h
        QML_FILES qml/UpdateDialog.qml qml/ActionButton.qml qml/Glyph.qml qml/Theme.qml tests/UpdateDialogWindow.qml
    )
    target_include_directories(update_test PRIVATE src)
    target_link_libraries(update_test PRIVATE paraelio_update_files Qt6::Network Qt6::Quick Qt6::QuickControls2 Qt6::Test paraelio_logging)
    add_test(NAME updaters COMMAND update_test)
    set_tests_properties(updaters PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;XDG_STATE_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-state")

    qt_add_executable(logging_test tests/LoggingTest.cpp)
    target_compile_features(logging_test PRIVATE cxx_std_17)
    target_include_directories(logging_test PRIVATE src)
    target_link_libraries(logging_test PRIVATE Qt6::Core Qt6::Test paraelio_logging)
    add_test(NAME logging COMMAND logging_test)

    qt_add_executable(appearance_test tests/AppearanceTest.cpp src/Appearance.cpp src/Appearance.h)
    target_compile_features(appearance_test PRIVATE cxx_std_17)
    target_include_directories(appearance_test PRIVATE src)
    target_link_libraries(appearance_test PRIVATE Qt6::Gui Qt6::Qml Qt6::Test)
    add_test(NAME appearance COMMAND appearance_test)
endif()
