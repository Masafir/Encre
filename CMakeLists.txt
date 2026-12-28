cmake_minimum_required(VERSION 3.24)
project(Encre VERSION 1.2.0 LANGUAGES CXX RC)
if(NOT WIN32 OR NOT MSVC)
  message(FATAL_ERROR "Windows et MSVC sont requis")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
configure_file(src/resources/encre.rc.in generated/encre.rc @ONLY)

set(CORE
  src/core/flate.cpp
  src/core/pdf.cpp
  src/core/json.cpp
  src/core/model.cpp
  src/core/text.cpp
  src/core/export.cpp
  src/core/pdfview.cpp
  src/core/settings.cpp
)
set(DEFS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
set(OPTS $<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/EHsc;/utf-8;/bigobj>
  $<$<AND:$<COMPILE_LANGUAGE:CXX>,$<CONFIG:Release>>:/O2;/GL>)
set(LIBS d2d1 dwrite windowscodecs ole32 shell32 shlwapi user32 gdi32 dwmapi advapi32 comdlg32 shcore windowsapp)

add_library(encre_core STATIC ${CORE})
target_compile_features(encre_core PUBLIC cxx_std_20)
target_include_directories(encre_core PUBLIC src)
target_compile_definitions(encre_core PUBLIC ${DEFS})
target_compile_options(encre_core PRIVATE ${OPTS})
target_link_libraries(encre_core PUBLIC ${LIBS})

add_executable(Encre WIN32
  src/main.cpp
  src/ui/theme.cpp
  src/ui/canvas.cpp
  src/ui/chrome.cpp
  src/ui/editing.cpp
  src/ui/signature.cpp
  src/ui/actions.cpp
  src/ui/window.cpp
  src/ui/update.cpp
  "${CMAKE_CURRENT_BINARY_DIR}/generated/encre.rc"
  app.manifest
)
target_compile_options(Encre PRIVATE ${OPTS})
target_compile_definitions(Encre PRIVATE ENCRE_VERSION=L"${PROJECT_VERSION}")
target_link_libraries(Encre PRIVATE encre_core delayimp)
target_link_options(Encre PRIVATE $<$<CONFIG:Release>:/LTCG> /MANIFEST:EMBED
  /MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/app.manifest /DELAYLOAD:winhttp.dll /DELAYLOAD:bcrypt.dll)

# Tests (console) : structure de PDF réels et export de bout en bout.
add_executable(pdf_probe tests/pdf_probe.cpp)
target_link_libraries(pdf_probe PRIVATE encre_core)
add_executable(export_test tests/export_test.cpp)
target_link_libraries(export_test PRIVATE encre_core)
