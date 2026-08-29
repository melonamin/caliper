cmake_minimum_required(VERSION 3.24)
project(caliper VERSION 0.4.0 LANGUAGES CXX)
include(GNUInstallDirs)
set(CMAKE_AUTOMOC ON)
# clang-tidy and clazy in `make check` both read this database.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Network is only for QLocalSocket, used to tell a live Hyprland socket from
# a dead one's leftover file. It ships in qt6-base, so it adds no package.
find_package(Qt6 6.8 REQUIRED COMPONENTS Concurrent Core Gui Network Test Widgets)
find_package(LayerShellQt REQUIRED)

set(CALIPER_CORE_SOURCES
  src/capture.cpp
  src/capture.hpp
  src/control.cpp
  src/control.hpp
  src/edges.cpp
  src/edges.hpp
  src/live.cpp
  src/live.hpp
  src/loupe.cpp
  src/loupe.hpp
  src/measure.cpp
  src/measure.hpp
  src/recognise.cpp
  src/recognise.hpp
  src/session.cpp
  src/session.hpp
  src/settings.cpp
  src/settings.hpp
  src/tools.cpp
  src/tools.hpp
  src/overlay.cpp
  src/overlay.hpp
  src/theme.cpp
  src/theme.hpp
)

# persistent.cpp owns the layer-shell windows, so only the app links it; the
# smoke suite gets the same logic through tools.cpp without needing LayerShellQt.
qt_add_executable(caliper
  src/main.cpp
  src/persistent.cpp
  src/persistent.hpp
  ${CALIPER_CORE_SOURCES}
)
target_include_directories(caliper PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(caliper PRIVATE cxx_std_23)
target_compile_options(caliper PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(caliper PRIVATE CALIPER_VERSION="${PROJECT_VERSION}")
target_link_libraries(caliper PRIVATE
  Qt6::Concurrent
  Qt6::Core
  Qt6::Gui
  Qt6::Network
  Qt6::Widgets
  LayerShellQt::Interface
)

qt_add_executable(caliper-smoke
  tests/smoke-main.cpp
  tests/synthetic.cpp
  tests/synthetic.hpp
  tests/capture-smoke.cpp
  tests/capture-smoke.hpp
  tests/control-smoke.cpp
  tests/control-smoke.hpp
  tests/edges-smoke.cpp
  tests/edges-smoke.hpp
  tests/live-smoke.cpp
  tests/live-smoke.hpp
  tests/loupe-smoke.cpp
  tests/loupe-smoke.hpp
  tests/measure-smoke.cpp
  tests/measure-smoke.hpp
  tests/recognise-smoke.cpp
  tests/recognise-smoke.hpp
  tests/session-smoke.cpp
  tests/session-smoke.hpp
  tests/settings-smoke.cpp
  tests/settings-smoke.hpp
  tests/tools-smoke.cpp
  tests/tools-smoke.hpp
  tests/overlay-smoke.cpp
  tests/overlay-smoke.hpp
  ${CALIPER_CORE_SOURCES}
)
target_include_directories(caliper-smoke PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/tests"
)
target_compile_features(caliper-smoke PRIVATE cxx_std_23)
target_compile_options(caliper-smoke PRIVATE -Wall -Wextra -Wpedantic)
target_compile_definitions(caliper-smoke PRIVATE CALIPER_VERSION="${PROJECT_VERSION}")
target_link_libraries(caliper-smoke PRIVATE
  Qt6::Concurrent
  Qt6::Core
  Qt6::Gui
  Qt6::Network
  Qt6::Test
  Qt6::Widgets
)

install(TARGETS caliper RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES caliper.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
