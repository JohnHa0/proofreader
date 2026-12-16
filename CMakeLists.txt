cmake_minimum_required(VERSION 3.16)
project(proofreader VERSION 0.8.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
# 保守构建：禁止 -march=native / AVX2 / DotProd / I8MM（implement.md §P0.2）
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(PROOF_WITH_ONNX "Enable ONNX Runtime CPU backend (auto-detected when ON)" ON)
option(PROOF_WITH_HUNSPELL "Enable Hunspell English typo (default ON)" ON)
option(PROOF_BUILD_GUI "Build Qt Widgets GUI" ON)
option(PROOF_BUILD_TESTS "Build CTest unit tests" ON)
option(PROOF_BUNDLE_QT "Bundle Qt libraries (not supported yet)" OFF)
set(PROOF_MODEL_PACK_DIR "" CACHE STRING "Optional local ONNX model directories (semicolon separated) to install")
option(PROOF_BUNDLE_ONNX_RUNTIME "Include the linked Linux ONNX Runtime shared library and license" ON)
if(PROOF_BUNDLE_QT)
  message(FATAL_ERROR "PROOF_BUNDLE_QT=OFF only in v0.1; reusing system/conda Qt is required")
endif()

find_package(Qt5 5.15 REQUIRED COMPONENTS Core Xml)
if(PROOF_BUILD_GUI)
  find_package(Qt5 REQUIRED COMPONENTS Widgets Concurrent)
endif()
if(PROOF_BUILD_TESTS)
  find_package(Qt5 REQUIRED COMPONENTS Test)
endif()

set(PROOF_HAVE_ONNX FALSE)
if(PROOF_WITH_ONNX)
  find_path(ONNXRUNTIME_INCLUDE_DIR onnxruntime_cxx_api.h
    HINTS ${CMAKE_PREFIX_PATH} $ENV{CONDA_PREFIX} /usr/local /usr
    PATH_SUFFIXES include/onnxruntime onnxruntime include/onnxruntime/core/session)
  find_library(ONNXRUNTIME_LIBRARY NAMES onnxruntime
    HINTS ${CMAKE_PREFIX_PATH} $ENV{CONDA_PREFIX} /usr/local /usr
    PATH_SUFFIXES lib lib64)
  if(ONNXRUNTIME_INCLUDE_DIR AND ONNXRUNTIME_LIBRARY)
    set(PROOF_HAVE_ONNX TRUE)
    message(STATUS "Found ONNX Runtime CPU: ${ONNXRUNTIME_LIBRARY} (headers: ${ONNXRUNTIME_INCLUDE_DIR})")
  else()
    message(WARNING "ONNX Runtime not found; building without ONNX inference (safe fallback to rules). Pass -DPROOF_WITH_ONNX=OFF to silence.")
  endif()
endif()

find_package(PkgConfig QUIET)
set(PROOF_HAVE_HUNSPELL FALSE)
if(PROOF_WITH_HUNSPELL AND PkgConfig_FOUND)
  pkg_check_modules(HUNSPELL QUIET hunspell)
  if(HUNSPELL_FOUND)
    set(PROOF_HAVE_HUNSPELL TRUE)
    # pkg_check_modules 不保证设置 <name>_PREFIX；从_INCLUDEDIR 推导安装前缀
    if(NOT HUNSPELL_PREFIX AND HUNSPELL_INCLUDEDIR)
      get_filename_component(_hsp "${HUNSPELL_INCLUDEDIR}" DIRECTORY)  # .../include
      get_filename_component(HUNSPELL_PREFIX "${_hsp}" DIRECTORY)      # 安装前缀
    endif()
  else()
    message(WARNING "Hunspell not found; build with PROOF_WITH_HUNSPELL=OFF to silence. English typo 功能缺失将在 doctor/报告中标明。")
  endif()
endif()

# libzip：DOCX（ZIP）只读解析（P1.1）
find_package(PkgConfig QUIET)
pkg_check_modules(LIBZIP REQUIRED libzip)

string(TIMESTAMP BUILD_DATE "%Y-%m-%d")
configure_file(include/proofreader/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/proofreader/version.h @ONLY)

# 内置规则包嵌入（P2.1）：把 JSON 生成为 C++ 字符串常量，保证离线可用
# 注：不用 raw string —— 本机 g++-13 对带定界符的 raw string 有扫描缺陷（R"del(x)"del 误报
# unterminated），故改用普通字符串 + C 转义。顺序：先反斜杠、再引号、最后换行。
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/resources/rules/builtin_rules.json PROOF_BUILTIN_RULES_JSON)
string(REPLACE "\\" "\\\\" PROOF_BUILTIN_RULES_JSON "${PROOF_BUILTIN_RULES_JSON}")
string(REPLACE "\"" "\\\"" PROOF_BUILTIN_RULES_JSON "${PROOF_BUILTIN_RULES_JSON}")
string(REPLACE "\n" "\\n" PROOF_BUILTIN_RULES_JSON "${PROOF_BUILTIN_RULES_JSON}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/builtinRulesJson.inc
"namespace proofreader::rules {\nconst char kBuiltInRulesJson[] = \"${PROOF_BUILTIN_RULES_JSON}\";\n}\n")

# 内置专名词典嵌入（P2.3/T3）：同上，避免运行期依赖文件存在
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/terminology.json PROOF_BUILTIN_TERMS_JSON)
string(REPLACE "\\" "\\\\" PROOF_BUILTIN_TERMS_JSON "${PROOF_BUILTIN_TERMS_JSON}")
string(REPLACE "\"" "\\\"" PROOF_BUILTIN_TERMS_JSON "${PROOF_BUILTIN_TERMS_JSON}")
string(REPLACE "\n" "\\n" PROOF_BUILTIN_TERMS_JSON "${PROOF_BUILTIN_TERMS_JSON}")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/generated/builtinTerminologyJson.inc
"namespace proofreader::rules {\nconst char kBuiltInTerminologyJson[] = \"${PROOF_BUILTIN_TERMS_JSON}\";\n}\n")

file(READ ${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/expression_patterns.json PROOF_EXPRESSION_JSON)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/expression_patterns.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/rules/builtin_rules.json"
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/terminology.json")
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/src/rules/expressionJson.inc.in
               ${CMAKE_CURRENT_BINARY_DIR}/generated/expressionJson.inc @ONLY)

add_library(proofreader-core STATIC
  src/common/unicode.cpp
  src/common/config.cpp
  src/inference/nullCscBackend.cpp
  src/inference/modelManifest.cpp
  src/inference/wordpieceTokenizer.cpp
  src/inference/cscDecoder.cpp
  src/inference/modelConfig.cpp
  src/inference/onnxBackend.cpp
  src/inference/sentenceWindow.cpp
  src/inference/cacheKey.cpp
  src/document/documentSnapshot.cpp
  src/document/txtReader.cpp
  src/document/docxReader.cpp
  src/document/documentReader.cpp
  src/rules/ruleLoader.cpp
  src/rules/ruleEngine.cpp
  src/rules/detectors.cpp
  src/rules/r01DuplicatePunct.cpp
  src/rules/r02PairedSymbols.cpp
  src/rules/r03RepeatedWords.cpp
  src/rules/r04SpaceWidth.cpp
  src/rules/r05DateExpression.cpp
  src/rules/r06HeadingNumber.cpp
  src/rules/r07Attachment.cpp
  src/rules/r08Structure.cpp
  src/rules/r11NumericUnit.cpp
  src/rules/r12NameConsistency.cpp
  src/rules/r13ChineseTypo.cpp
  src/rules/r14OfficialCompactRules.cpp
  src/rules/r19Expression.cpp
  src/rules/r20NumericArithmetic.cpp
  src/rules/r21TraditionalRedline.cpp
  src/consistency/consistency.cpp
  src/rules/termDictionary.cpp
  src/rules/r09Terminology.cpp
  src/rules/hunspellEngine.cpp
  src/rules/r10EnglishTypo.cpp
  src/export/reportHtml.cpp
  src/export/exportCommon.cpp
  src/export/reportJson.cpp
  src/export/reportSarif.cpp
  src/export/docxCopyWriter.cpp
  src/service/reviewService.cpp
  src/service/reviewExportJob.cpp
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
if(PROOF_HAVE_ONNX)
  target_compile_definitions(proofreader-core PUBLIC PROOF_WITH_ONNX=1 PROOF_HAVE_ONNX=1)
  target_include_directories(proofreader-core PUBLIC ${ONNXRUNTIME_INCLUDE_DIR})
  target_link_libraries(proofreader-core PUBLIC ${ONNXRUNTIME_LIBRARY})
  get_filename_component(_ORT_LIBDIR "${ONNXRUNTIME_LIBRARY}" DIRECTORY)
  list(APPEND CMAKE_BUILD_RPATH "${_ORT_LIBDIR}")
endif()

add_executable(proofreader-cli src/cli/main.cpp)
target_link_libraries(proofreader-cli PRIVATE proofreader-core)
# 规则包随 CLI 分发（用户可用 --rules 覆盖）
add_custom_command(TARGET proofreader-cli POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_CURRENT_SOURCE_DIR}/resources/rules/builtin_rules.json
          $<TARGET_FILE_DIR:proofreader-cli>/builtin_rules.json)
# 专名词典随 CLI 分发（用户可用 --terminology 覆盖）
add_custom_command(TARGET proofreader-cli POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          ${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/terminology.json
          $<TARGET_FILE_DIR:proofreader-cli>/terminology.json)

if(PROOF_BUILD_GUI)
  add_executable(proofreader-gui
    src/gui/main.cpp
    src/gui/uiTheme.cpp
    src/gui/mainWindow.cpp
    src/gui/wordPreviewEdit.cpp
    src/gui/batchAcceptDialog.cpp
    src/gui/termDictDialog.cpp
    src/gui/ruleSettingsDialog.cpp
    src/gui/batchReviewDialog.cpp
    src/gui/helpManualDialog.cpp
    src/gui/modelConfigDialog.cpp)
  target_link_libraries(proofreader-gui PRIVATE proofreader-core Qt5::Widgets Qt5::Concurrent)
endif()

if(PROOF_BUILD_TESTS)
  enable_testing()
  add_executable(proofreader-model-eval tools/model_export/evaluate_model.cpp)
  target_link_libraries(proofreader-model-eval PRIVATE proofreader-core)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME model.tools COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/tests/quality/test_model_tools.py)
    add_test(NAME quality.contract COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/tests/quality/test_evaluator.py --cli $<TARGET_FILE:proofreader-cli>)
    add_test(NAME quality.seed COMMAND ${Python3_EXECUTABLE}
      ${CMAKE_CURRENT_SOURCE_DIR}/scripts/evaluate_quality.py
      --cli $<TARGET_FILE:proofreader-cli>
      --dataset ${CMAKE_CURRENT_SOURCE_DIR}/tests/quality/seed.json
      --output ${CMAKE_CURRENT_BINARY_DIR}/quality-seed.json)
  endif()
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

  # 规则引擎测试（P2）
  add_executable(proofreader-tests-rules tests/unit/test_rules.cpp)
  set(PROOF_RULES_TEST_DEFS
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    PROOF_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  if(PROOF_HAVE_HUNSPELL)
    # 测试用 Hunspell 词典目录（由 pkg-config 前缀推导；缺失时测试自动 QSKIP）
    set(_hsp_dict_dir "${HUNSPELL_PREFIX}/share/hunspell")
    if(NOT EXISTS "${_hsp_dict_dir}/en_US.aff" AND EXISTS "/usr/share/hunspell/en_US.aff")
      set(_hsp_dict_dir "/usr/share/hunspell")
    endif()
    set(PROOF_RULES_TEST_DEFS ${PROOF_RULES_TEST_DEFS}
      PROOF_TEST_HUNSPELL_DIR="${_hsp_dict_dir}")
  endif()
  target_compile_definitions(proofreader-tests-rules PRIVATE ${PROOF_RULES_TEST_DEFS})
  target_link_libraries(proofreader-tests-rules PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.rules COMMAND proofreader-tests-rules)

  # 一致性引擎测试（P2.4/T4）
  add_executable(proofreader-tests-consistency tests/unit/test_consistency.cpp)
  target_compile_definitions(proofreader-tests-consistency PRIVATE
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    PROOF_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(proofreader-tests-consistency PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.consistency COMMAND proofreader-tests-consistency)

  add_executable(proofreader-tests-cli tests/unit/test_cli.cpp)
  target_compile_definitions(proofreader-tests-cli PRIVATE
    PROOF_TEST_CLI="$<TARGET_FILE:proofreader-cli>"
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  target_link_libraries(proofreader-tests-cli PRIVATE Qt5::Core Qt5::Test)
  add_dependencies(proofreader-tests-cli proofreader-cli)
  add_test(NAME integration.cli COMMAND proofreader-tests-cli)

  # 服务层测试（P3/T5）：ReviewService 工作线程 + 用户词典
  add_executable(proofreader-tests-service tests/unit/test_service.cpp)
  set(PROOF_SERVICE_TEST_DEFS
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  if(PROOF_HAVE_HUNSPELL)
    set(_hsp_svc_dir "${HUNSPELL_PREFIX}/share/hunspell")
    if(NOT EXISTS "${_hsp_svc_dir}/en_US.aff" AND EXISTS "/usr/share/hunspell/en_US.aff")
      set(_hsp_svc_dir "/usr/share/hunspell")
    endif()
    set(PROOF_SERVICE_TEST_DEFS ${PROOF_SERVICE_TEST_DEFS}
      PROOF_TEST_HUNSPELL_DIR="${_hsp_svc_dir}")
  endif()
  target_compile_definitions(proofreader-tests-service PRIVATE ${PROOF_SERVICE_TEST_DEFS})
  target_link_libraries(proofreader-tests-service PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.service COMMAND proofreader-tests-service)

  # 导出层测试（P4/T6）：issue-schema-v1 报告 + 副本回写事务
  add_executable(proofreader-tests-export tests/unit/test_export.cpp)
  target_compile_definitions(proofreader-tests-export PRIVATE
    PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    PROOF_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(proofreader-tests-export PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.export COMMAND proofreader-tests-export)

  # 模型层测试（P4/T8 + v0.6 ONNX 推理测试）：Manifest 校验 + 分词/解码 + 实模推理与回退
  add_executable(proofreader-tests-model tests/unit/test_model.cpp)
  target_compile_definitions(proofreader-tests-model PRIVATE
    PROOF_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(proofreader-tests-model PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.model COMMAND proofreader-tests-model)

  if(PROOF_BUILD_GUI)
    add_executable(proofreader-tests-gui
      tests/unit/test_gui.cpp
      src/gui/uiTheme.cpp
      src/gui/mainWindow.cpp
      src/gui/wordPreviewEdit.cpp
      src/gui/batchAcceptDialog.cpp
      src/gui/termDictDialog.cpp
      src/gui/ruleSettingsDialog.cpp
      src/gui/batchReviewDialog.cpp
      src/gui/helpManualDialog.cpp
      src/gui/modelConfigDialog.cpp)
    target_compile_definitions(proofreader-tests-gui PRIVATE
      PROOF_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    target_link_libraries(proofreader-tests-gui PRIVATE proofreader-core Qt5::Widgets Qt5::Concurrent Qt5::Test)
    add_test(NAME integration.gui COMMAND proofreader-tests-gui)
    set_tests_properties(integration.gui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()

  # 推理纯函数测试（P5/T9）：句子分窗（重叠/码点映射）+ 增量缓存键
  # （ONNX 本体/线程调优/FP32·INT8 指标仍 BLOCKED，此处只测不依赖 ORT 的纯逻辑）
  add_executable(proofreader-tests-inference tests/unit/test_inference.cpp)
  target_link_libraries(proofreader-tests-inference PRIVATE proofreader-core Qt5::Test)
  add_test(NAME unit.inference COMMAND proofreader-tests-inference)
endif()

# =============================================================================
# P6 打包：install 规则 + CPack（.deb + .tar.gz 便携包）
# 复用系统 Qt（PROOF_BUNDLE_QT=OFF），不混装不同 ABI 的 Qt 插件。
# =============================================================================
include(GNUInstallDirs)

# 可执行文件
install(TARGETS proofreader-cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(PROOF_HAVE_ONNX AND PROOF_BUNDLE_ONNX_RUNTIME)
  file(GLOB _ORT_RUNTIME_FILES "${_ORT_LIBDIR}/libonnxruntime.so*")
  install(FILES ${_ORT_RUNTIME_FILES} DESTINATION "${CMAKE_INSTALL_LIBDIR}/proofreader")
  install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources/licenses/onnxruntime/"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/proofreader/licenses/onnxruntime")
  set_target_properties(proofreader-cli PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/proofreader")
  if(PROOF_BUILD_GUI)
    set_target_properties(proofreader-gui PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/proofreader")
  endif()
endif()
if(PROOF_MODEL_PACK_DIR)
  foreach(_MODEL_DIR IN LISTS PROOF_MODEL_PACK_DIR)
    if(NOT PROOF_HAVE_ONNX OR NOT EXISTS "${_MODEL_DIR}/manifest.json")
      message(FATAL_ERROR "PROOF_MODEL_PACK_DIR requires ONNX Runtime and complete local model packs")
    endif()
    get_filename_component(_MODEL_NAME "${_MODEL_DIR}" NAME)
    install(DIRECTORY "${_MODEL_DIR}/"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/proofreader/models/${_MODEL_NAME}"
          PATTERN "model.fp32.onnx" EXCLUDE)
  endforeach()
endif()
if(PROOF_BUILD_GUI)
  install(TARGETS proofreader-gui RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# 规则包 / 专名词典（用户可用 --rules / --terminology 覆盖）
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/rules/builtin_rules.json
        DESTINATION ${CMAKE_INSTALL_DATADIR}/proofreader/rules)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/resources/dictionaries/terminology.json
        DESTINATION ${CMAKE_INSTALL_DATADIR}/proofreader/dictionaries)

# 便携包启动脚本 + 运行库扫描工具（implement.md P6.3：tar.gz 含启动脚本与扫描工具）
install(PROGRAMS ${CMAKE_CURRENT_SOURCE_DIR}/scripts/proofreader-launch.sh
        DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS ${CMAKE_CURRENT_SOURCE_DIR}/scripts/scan_deps.sh
        DESTINATION ${CMAKE_INSTALL_BINDIR} RENAME proofreader-scan-deps.sh)

# 许可与打包文档（发布包须带第三方许可清单 + 离线使用手册）
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/LICENSES.md
        DESTINATION ${CMAKE_INSTALL_DATADIR}/proofreader)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/docs/PACKAGING.md
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/USER_GUIDE.md
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/KNOWN_LIMITATIONS.md
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/MODEL_INTEGRATION.md
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/UPGRADE_0.8.0.md
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/model-evaluation-0.8.0.json
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/model-performance-0.8.0.json
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/model-packs-0.8.0.json
              ${CMAKE_CURRENT_SOURCE_DIR}/docs/quality-0.8.0.json
        DESTINATION ${CMAKE_INSTALL_DATADIR}/proofreader)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/docs/images/model-config-0.8.0.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/proofreader/images)

# --- CPack -------------------------------------------------------------------
set(CPACK_PACKAGE_NAME "proofreader")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_VENDOR "proofreader")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "离线公文 DOCX/TXT 校审工具（规则与可选轻量模型）")
set(CPACK_PACKAGE_DESCRIPTION
    "轻量级离线公文校审：DOCX/TXT 读取、内置规则包、字符级定位、JSON/HTML 报告、副本写回。")
set(CPACK_PACKAGE_CONTACT "proofreader maintainers <proofreader@localhost>")

# 主机架构（deb 用 amd64/arm64；便携包用 x86_64/aarch64）
if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  set(_DEB_ARCH "arm64")
  set(_PORTABLE_ARCH "aarch64")
else()
  set(_DEB_ARCH "amd64")
  set(_PORTABLE_ARCH "x86_64")
endif()

# 便携包（.tar.gz）：proofreader_<ver>_<arch>_portable.tar.gz
set(CPACK_PACKAGE_FILE_NAME "proofreader_${PROJECT_VERSION}_${_PORTABLE_ARCH}_portable")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)

# .deb：proofreader_<ver>_<debarch>.deb，声明明确系统依赖（复用系统 Qt）
set(CPACK_DEBIAN_PACKAGE_NAME "proofreader")
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "${_DEB_ARCH}")
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "libc6,libqt5core5,libqt5xml5,libzip5,libhunspell-1.7-0")
if(PROOF_BUILD_GUI)
  list(APPEND CPACK_DEBIAN_PACKAGE_DEPENDS "libqt5widgets5" "libqt5concurrent5")
endif()

set(CPACK_GENERATOR "TGZ;DEB")
# DEB 基名: proofreader_<ver>_<debarch>  →  proofreader_0.1.0_amd64.deb
set(CPACK_DEBIAN_FILE_NAME "proofreader_${PROJECT_VERSION}_${_DEB_ARCH}")
set(CPACK_TGZ_FILE_NAME TGZ)
include(CPack)
