cmake_minimum_required(VERSION 3.22)
project(twitch-second LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Пути передаёт сборка на GitHub (.github/workflows/build.yml)
foreach(var OBS_SRC OBS_BROWSER_SRC SIMDE_SRC LIB_DIR)
  if(NOT ${var})
    message(FATAL_ERROR "Не задан ${var}")
  endif()
endforeach()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)

add_library(twitch-second MODULE src/plugin.cpp)
target_include_directories(twitch-second PRIVATE
  stub "${OBS_SRC}/libobs" "${OBS_SRC}/frontend/api" "${OBS_BROWSER_SRC}/panel" "${SIMDE_SRC}")
target_link_libraries(twitch-second PRIVATE
  Qt6::Core Qt6::Gui Qt6::Widgets "${LIB_DIR}/obs.lib" "${LIB_DIR}/obs-frontend-api.lib")
target_compile_options(twitch-second PRIVATE /utf-8)
target_compile_definitions(twitch-second PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

# Полная версия: чек-лист, анонс, метки, отчёт
option(TSS_FULL "Полная версия" OFF)
if(TSS_FULL)
  if(NOT DEPS_DIR)
    message(FATAL_ERROR "Не задан DEPS_DIR")
  endif()
  target_sources(twitch-second PRIVATE src/full.cpp)
  target_compile_definitions(twitch-second PRIVATE TSS_FULL)
  target_include_directories(twitch-second PRIVATE "${DEPS_DIR}/include")
  target_link_libraries(twitch-second PRIVATE "${DEPS_DIR}/lib/libcurl_imp.lib")
endif()
