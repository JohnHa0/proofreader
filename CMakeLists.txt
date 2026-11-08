cmake_minimum_required(VERSION 3.16)
project(proofreader VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
# 保守构建：禁止 -march=native / AVX2 / DotProd / I8MM（implement.md §P0.2）
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(PROOF_WITH_ONNX "Enable ONNX Runtime backend (default OFF in P0)" OFF)
option(PROOF_WITH_HUNSPELL "Enable Hunspell English typo (default ON)" ON)
option(PROOF_BUILD_GUI "Build Qt Widgets GUI" ON)
option(PROOF_BUILD_TESTS "Build CTest unit tests" ON)
option(PROOF_BUNDLE_QT "Bundle Qt libraries (not supported yet)" OFF)
if(PROOF_BUNDLE_QT)
  message(FATAL_ERROR "PROOF_BUNDLE_QT=OFF only in v0.1; reusing system/conda Qt is required")
endif()

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Xml)
if(PROOF_BUILD_GUI)
  find_package(Qt5 REQUIRED COMPONENTS Widgets)
endif()
if(PROOF_BUILD_TESTS)
  find_package(Qt5 REQUIRED COMPONENTS Test)
endif()

find_package(PkgConfig QUIET)
set(PROOF_HAVE_HUNSPELL FALSE)
if(PROOF_WITH_HUNSPELL AND PkgConfig_FOUND)
  pkg_check_modules(HUNSPELL QUIET hunspell)
  if(HUNSPELL_FOUND)
    set(PROOF_HAVE_HUNSPELL TRUE)
  else()
    message(WARNING "Hunspell not found; build with PROOF_WITH_HUNSPELL=OFF to silence. English typo 功能缺失将在 doctor/报告中标明。")
  endif()
endif()

# libzip：DOCX（ZIP）只读解析（P1.1）
find_package(PkgConfig QUIET)
pkg_check_modules(LIBZIP REQUIRED libzip)

string(TIMESTAMP BUILD_DATE "%Y-%m-%d")
configure_file(include/proofreader/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/proofreader/version.h @ONLY)

add_library(proofreader-core STATIC
  src/common/unicode.cpp
  src/common/config.cpp
  src/inference/nullCscBackend.cpp
  src/document/documentSnapshot.cpp
  src/document/txtReader.cpp
  src/document/docxReader.cpp
  src/document/documentReader.cpp
)
target_include_directories(proofreader-core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_SOURCE_DIR}/src
  ${CMAKE_CURRENT_BINARY_DIR}/generated/proofreader
)
# 注意：生成的 version.h 位于 generated/proofreader/version.h，源码 #include "version.h"
target_include_directories(proofreader-core PUBLIC ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(proofreader-core PUBLIC Qt5::Core Qt5::Xml)
target_include_directories(proofreader-core PUBLIC ${LIBZIP_INCLUDE_DIRS})
if(LIBZIP_zip_LIBRARY)
  # 直接链接 pkg-config 解析出的完整路径，避免 -L 缺失问题（同 Hunspell）
  target_link_libraries(proofreader-core PUBLIC ${LIBZIP_zip_LIBRARY})
else()
  target_link_directories(proofreader-core PUBLIC ${LIBZIP_LIBRARY_DIRS})
  target_link_libraries(proofreader-core PUBLIC ${LIBZIP_LIBRARIES})
endif()
if(PROOF_HAVE_HUNSPELL)
  target_compile_definitions(proofreader-core PUBLIC PROOF_HAVE_HUNSPELL=1)
  target_include_directories(proofreader-core PUBLIC ${HUNSPELL_INCLUDE_DIRS})
  if(HUNSPELL_hunspell-1.7_LIBRARY)
    # 直接链接 pkg-config 解析出的完整路径，避免 -L 缺失问题
    target_link_libraries(proofreader-core PUBLIC ${HUNSPELL_hunspell-1.7_LIBRARY})
  else()
    target_link_directories(proofreader-core PUBLIC ${HUNSPELL_LIBRARY_DIRS})
    target_link_libraries(proofreader-core PUBLIC ${HUNSPELL_LIBRARIES})
  endif()
endif()

add_executable(proofreader-cli src/cli/main.cpp)
target_link_libraries(proofreader-cli PRIVATE proofreader-core)

if(PROOF_BUILD_GUI)
  add_executable(proofreader-gui src/gui/main.cpp)
  target_link_libraries(proofreader-gui PRIVATE proofreader-core Qt5::Widgets)
endif()

if(PROOF_BUILD_TESTS)
  enable_testing()
  add_executable(proofreader-tests tests/unit/test_basic.cpp)
  target_link_libraries(proofreader-tests PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.basic COMMAND proofreader-tests)

  # 文档读取测试（QtTest 每可执行文件仅允许一个 QTEST_MAIN）
  add_executable(proofreader-tests-document tests/unit/test_document.cpp)
  target_compile_definitions(proofreader-tests-document PRIVATE
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    PROOF_TEST_SECURITY="${CMAKE_CURRENT_SOURCE_DIR}/tests/security")
  target_link_libraries(proofreader-tests-document PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.document COMMAND proofreader-tests-document)
endif()
