cmake_minimum_required(VERSION 3.28...3.30)

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/common/bootstrap.cmake" NO_POLICY_SCOPE)

project(${_name} VERSION ${_version})

option(ENABLE_FRONTEND_API "Use obs-frontend-api for UI functionality" ON)
option(ENABLE_QT "Use Qt functionality" ON)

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
target_sources(${CMAKE_PROJECT_NAME} PRIVATE src/plugin-main.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/game-detection.cpp src/folder-dock.hpp src/dock-icons.hpp)

set_target_properties_plugin(${CMAKE_PROJECT_NAME} PROPERTIES OUTPUT_NAME ${_name})

option(BUILD_TESTING "Build recording destination tests" OFF)
if(BUILD_TESTING)
  enable_testing()
  add_executable(folder-dock-tests tests/folder-dock-tests.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/game-detection.cpp)
  target_include_directories(folder-dock-tests PRIVATE src $<TARGET_PROPERTY:OBS::obs-frontend-api,INTERFACE_INCLUDE_DIRECTORIES>)
  target_link_libraries(folder-dock-tests PRIVATE OBS::libobs Qt6::Widgets)
  add_test(NAME folder-dock-tests COMMAND folder-dock-tests -platform minimal)
  set_tests_properties(folder-dock-tests PROPERTIES TIMEOUT 30)
endif()

option(BUILD_SCREENSHOTS "Build the documentation screenshot tool" OFF)
if(BUILD_SCREENSHOTS)
  add_executable(folder-dock-screenshots scripts/capture-screenshots.cpp src/folder-dock.cpp src/folder-locations.cpp src/folder-health.cpp src/game-detection.cpp)
  target_include_directories(folder-dock-screenshots PRIVATE src $<TARGET_PROPERTY:OBS::obs-frontend-api,INTERFACE_INCLUDE_DIRECTORIES>)
  target_link_libraries(folder-dock-screenshots PRIVATE OBS::libobs Qt6::Widgets)
endif()

foreach(rfd_target ${CMAKE_PROJECT_NAME} folder-dock-tests folder-dock-screenshots)
  if(TARGET ${rfd_target})
    target_sources(${rfd_target} PRIVATE src/about-updates.cpp src/recording-filenames.cpp src/preset-inspector.cpp src/preset-inspector.hpp src/updates.qrc)
    target_link_libraries(${rfd_target} PRIVATE Qt6::Network)
    target_compile_definitions(${rfd_target} PRIVATE RFD_VERSION="${PROJECT_VERSION}")
    set_target_properties(${rfd_target} PROPERTIES AUTORCC ON AUTOMOC ON)
  endif()
endforeach()
