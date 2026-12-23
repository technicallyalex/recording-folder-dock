cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)

if(NOT ENABLE_QT OR NOT ENABLE_FRONTEND_API)
  message(FATAL_ERROR "Recording Folder Dock requires Qt and the OBS frontend API.")
endif()

include(compilerconfig)
include(defaults)
include(helpers)

add_library(${CMAKE_PROJECT_NAME} MODULE)

find_package(libobs REQUIRED)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::libobs)

if(ENABLE_FRONTEND_API)
  find_package(obs-frontend-api REQUIRED)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE OBS::obs-frontend-api)
endif()

if(ENABLE_QT)
  find_package(Qt6 REQUIRED COMPONENTS Widgets Core Network)
  target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets Qt6::Network)
  target_compile_options(
    ${CMAKE_PROJECT_NAME}
    PRIVATE $<$<C_COMPILER_ID:Clang,AppleClang>:-Wno-quoted-include-in-framework-header -Wno-comma>
  )
  set_target_properties(
    ${CMAKE_PROJECT_NAME}
    PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
  )
endif()

target_compile_features(${CMAKE_PROJECT_NAME} PRIVATE cxx_std_17)
target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/filesystem-probe.cpp src/settings-store.cpp src/game-detection.cpp src/folder-dock.hpp src/dock-icons.hpp)

target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/localization.cpp)

add_executable(rfd-filesystem-helper src/filesystem-helper.cpp src/filesystem-probe.cpp src/folder-health.cpp)
target_link_libraries(rfd-filesystem-helper PRIVATE Qt6::Core)
target_compile_features(rfd-filesystem-helper PRIVATE cxx_std_17)
if(WIN32)
  install(TARGETS rfd-filesystem-helper RUNTIME DESTINATION "${CMAKE_PROJECT_NAME}")
else()
  install(TARGETS rfd-filesystem-helper RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/obs-modules/plugins")
endif()

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

option(BUILD_TESTING "Build recording destination tests" OFF)
if(BUILD_TESTING)
  enable_testing()
  add_executable(game-detection-tests tests/game-detection-tests.cpp src/game-detection.cpp)
  target_include_directories(game-detection-tests PRIVATE src)
  target_link_libraries(game-detection-tests PRIVATE Qt6::Core)
  target_compile_features(game-detection-tests PRIVATE cxx_std_17)
  add_test(NAME game-detection-tests COMMAND game-detection-tests)
  set_tests_properties(game-detection-tests PROPERTIES TIMEOUT 10)
  if(WIN32)
    target_link_libraries(game-detection-tests PRIVATE user32)
  endif()
  add_executable(filename-template-tests tests/filename-template-tests.cpp src/filename-templates.cpp)
  target_include_directories(filename-template-tests PRIVATE src)
  target_link_libraries(filename-template-tests PRIVATE Qt6::Core OBS::libobs)
  add_test(NAME filename-template-tests COMMAND filename-template-tests)
  add_executable(settings-store-tests tests/settings-store-tests.cpp src/settings-store.cpp)
  target_include_directories(settings-store-tests PRIVATE src)
  target_link_libraries(settings-store-tests PRIVATE Qt6::Core)
  add_test(NAME settings-store-tests COMMAND settings-store-tests)
  add_executable(localization-tests tests/localization-tests.cpp src/localization.cpp)
  target_include_directories(localization-tests PRIVATE src)
  target_link_libraries(localization-tests PRIVATE OBS::libobs Qt6::Core)
  add_test(NAME localization-tests COMMAND localization-tests "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/en-US.ini")
  add_executable(filesystem-probe-tests tests/filesystem-probe-tests.cpp src/filesystem-probe.cpp src/folder-health.cpp)
  target_include_directories(filesystem-probe-tests PRIVATE src)
  target_link_libraries(filesystem-probe-tests PRIVATE Qt6::Core)
  add_dependencies(filesystem-probe-tests rfd-filesystem-helper)
  add_test(NAME filesystem-probe-tests COMMAND filesystem-probe-tests)
  set_tests_properties(settings-store-tests localization-tests filesystem-probe-tests PROPERTIES TIMEOUT 30)
  add_executable(folder-dock-tests tests/folder-dock-tests.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/filesystem-probe.cpp src/settings-store.cpp src/game-detection.cpp)
  target_include_directories(folder-dock-tests PRIVATE src $<TARGET_PROPERTY:OBS::obs-frontend-api,INTERFACE_INCLUDE_DIRECTORIES>)
  target_link_libraries(folder-dock-tests PRIVATE OBS::libobs Qt6::Widgets)
  add_test(NAME folder-dock-tests COMMAND folder-dock-tests -platform minimal)
  set_tests_properties(folder-dock-tests PROPERTIES TIMEOUT 30)
endif()

option(BUILD_SCREENSHOTS "Build the documentation screenshot tool" OFF)
if(BUILD_SCREENSHOTS)
  add_executable(folder-dock-screenshots scripts/capture-screenshots.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/filesystem-probe.cpp src/settings-store.cpp src/game-detection.cpp)
  target_include_directories(folder-dock-screenshots PRIVATE src $<TARGET_PROPERTY:OBS::obs-frontend-api,INTERFACE_INCLUDE_DIRECTORIES>)
  target_link_libraries(folder-dock-screenshots PRIVATE OBS::libobs Qt6::Widgets)
endif()

foreach(rfd_target ${CMAKE_PROJECT_NAME} folder-dock-tests folder-dock-screenshots)
  if(TARGET ${rfd_target})
    target_sources(${rfd_target} PRIVATE src/about-updates.cpp src/recording-filenames.cpp src/preset-inspector.cpp src/preset-inspector.hpp src/filename-workspace.cpp src/filename-workspace.hpp src/filename-templates.cpp src/replay-filenames.cpp src/updates.qrc)
    target_link_libraries(${rfd_target} PRIVATE Qt6::Network)
    target_compile_definitions(${rfd_target} PRIVATE RFD_VERSION="${RFD_RELEASE_VERSION}")
    set_target_properties(${rfd_target} PROPERTIES AUTORCC ON AUTOMOC ON)
  endif()
endforeach()

# Windows executable icons are decoded to QImage in the bounded helper process.
if(WIN32)
  foreach(rfd_probe_target ${CMAKE_PROJECT_NAME} rfd-filesystem-helper filesystem-probe-tests folder-dock-tests folder-dock-screenshots)
    if(TARGET ${rfd_probe_target})
      target_link_libraries(${rfd_probe_target} PRIVATE Qt6::Gui shell32 ole32 user32)
    endif()
  endforeach()
endif()
