cmake_minimum_required(VERSION 3.21)
project(omaproof VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omaproof_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omaproof_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omaproof_core STATIC ${omaproof_sources})
target_include_directories(omaproof_core PUBLIC src)
target_link_libraries(omaproof_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
target_compile_options(omaproof_core PUBLIC -Wall -Wextra)

# Compiled once for every binary, so a QML change rebuilds in a moment. An
# object library, since a static one would drop the resources' initializer.
add_library(omaproof_resources OBJECT src/resources.qrc)
target_link_libraries(omaproof_resources PRIVATE Qt6::Core)

add_executable(omaproof src/main.cpp $<TARGET_OBJECTS:omaproof_resources>)
target_link_libraries(omaproof PRIVATE omaproof_core)
target_compile_definitions(omaproof PRIVATE OMAPROOF_VERSION="${PROJECT_VERSION}")

# The tests load the real Main.qml, so they carry the resources too. Each
# binary stands alone, so ctest can run them side by side.
enable_testing()
add_executable(fake_lean tests/fake_lean.cpp)
target_link_libraries(fake_lean PRIVATE Qt6::Core)
foreach(name omaproof_tests window_tests editing_tests lean_tests instance_tests)
  add_executable(${name} tests/${name}.cpp $<TARGET_OBJECTS:omaproof_resources>)
  target_link_libraries(${name} PRIVATE omaproof_core Qt6::Test)
  target_compile_definitions(${name} PRIVATE FAKE_LEAN="$<TARGET_FILE:fake_lean>" OMAPROOF="$<TARGET_FILE:omaproof>")
  add_dependencies(${name} fake_lean omaproof)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)
endforeach()

# Drives the installed Lean. No Arch package provides one, so it isn't among
# the tests: .github/workflows/lean.yml installs Lean and runs it.
add_executable(real_lean_check tests/real_lean_check.cpp $<TARGET_OBJECTS:omaproof_resources>)
target_link_libraries(real_lean_check PRIVATE omaproof_core Qt6::Test)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omaproof RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omaproof.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omaproof.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE LICENSES/abbreviations-Apache-2.0.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omaproof)
