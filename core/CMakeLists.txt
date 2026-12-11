cmake_minimum_required(VERSION 3.20)
project(darkest_hour CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_options(/utf-8 /W3 /EHsc)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

set(CORE_SOURCES
  src/core.cpp
  src/world.cpp
  src/mind.cpp
  src/war.cpp
  src/war_logistics.cpp
  src/war_campaign.cpp
  src/war_1941.cpp
  src/war_1942.cpp
  src/war_1943.cpp
  src/war_1944.cpp
  src/war_1945.cpp
  src/narrative.cpp
  src/sim.cpp
  src/proposals.cpp
  src/submissions.cpp
    src/intel.cpp
  src/net.cpp
)

add_library(dhcore STATIC ${CORE_SOURCES})
target_include_directories(dhcore PUBLIC src)
if(WIN32)
  target_link_libraries(dhcore PUBLIC ws2_32)
endif()
find_package(Threads REQUIRED)
target_link_libraries(dhcore PUBLIC Threads::Threads)

add_executable(darkest_hour src/main.cpp)
target_link_libraries(darkest_hour PRIVATE dhcore)

add_executable(core_tests tests/tests.cpp)
target_link_libraries(core_tests PRIVATE dhcore)

# 独立游戏窗口（Win32 + WebView2）。需要 WebView2 SDK：https://www.nuget.org/packages/Microsoft.Web.WebView2
# 解压 nupkg 到任意目录，配置时传 -DWEBVIEW2_DIR=<目录>（或设同名环境变量）。
if(WIN32)
  set(WEBVIEW2_DIR "$ENV{WEBVIEW2_DIR}" CACHE PATH "WebView2 SDK 目录（含 build/native）")
  if(EXISTS "${WEBVIEW2_DIR}/build/native/include/WebView2.h")
    add_executable(dh_game WIN32 src/shell_win.cpp res/dh.rc)   # res/dh.rc：窗口图标
    target_include_directories(dh_game PRIVATE "${WEBVIEW2_DIR}/build/native/include")
    target_link_libraries(dh_game PRIVATE dhcore shlwapi)
    # 入口是 wWinMain：MinGW 需要 -municode 才会调用它
    target_compile_options(dh_game PRIVATE -municode)
    target_link_options(dh_game PRIVATE -municode -static)
    add_custom_command(TARGET dh_game POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_DIR}/build/native/x64/WebView2Loader.dll" "$<TARGET_FILE_DIR:dh_game>/WebView2Loader.dll"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:dh_game>" "${CMAKE_SOURCE_DIR}/../至暗时刻.exe"
      COMMAND ${CMAKE_COMMAND} -E copy_if_different "${WEBVIEW2_DIR}/build/native/x64/WebView2Loader.dll" "${CMAKE_SOURCE_DIR}/../WebView2Loader.dll")
  else()
    message(STATUS "未找到 WebView2 SDK，跳过 dh_game（独立窗口）目标")
  endif()
endif()

enable_testing()
add_test(NAME core_tests COMMAND core_tests ${CMAKE_CURRENT_SOURCE_DIR}/..)

# MinGW：静态链接运行时，exe 可独立运行
if(NOT MSVC)
  target_link_options(darkest_hour PRIVATE -static)
  target_link_options(core_tests PRIVATE -static)
endif()
