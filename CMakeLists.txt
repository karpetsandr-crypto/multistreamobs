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

# Client ID приложения Twitch (не секрет): с ним пользователям не нужно создавать своё
if(NOT TSS_TWITCH_CLIENT_ID)
  set(TSS_TWITCH_CLIENT_ID "")
endif()
# Версия и репозиторий приходят из сборки на GitHub и нужны для обновлений
if(NOT TSS_VERSION)
  set(TSS_VERSION "0.0.0")
endif()
option(TSS_FULL "Полная версия" OFF)
set(TSS_EDITION lite)
if(TSS_FULL)
  set(TSS_EDITION full)
endif()
if(NOT DEPS_DIR)
  message(FATAL_ERROR "Не задан DEPS_DIR")
endif()
configure_file(src/version.h.in "${CMAKE_BINARY_DIR}/generated/version.h" @ONLY)

add_library(twitch-second MODULE src/plugin.cpp src/update.cpp src/twitch.cpp src/lanip.cpp)
target_include_directories(twitch-second PRIVATE "${CMAKE_BINARY_DIR}/generated" "${DEPS_DIR}/include")
target_link_libraries(twitch-second PRIVATE "${DEPS_DIR}/lib/libcurl_imp.lib" shell32 iphlpapi crypt32)
target_include_directories(twitch-second PRIVATE
  stub "${OBS_SRC}/libobs" "${OBS_SRC}/frontend/api" "${OBS_BROWSER_SRC}/panel" "${SIMDE_SRC}")
target_link_libraries(twitch-second PRIVATE
  Qt6::Core Qt6::Gui Qt6::Widgets "${LIB_DIR}/obs.lib" "${LIB_DIR}/obs-frontend-api.lib")
target_compile_options(twitch-second PRIVATE /utf-8)
target_compile_definitions(twitch-second PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

# Полная версия: чек-лист, анонс, метки, отчёт
if(TSS_FULL)
  find_package(Qt6 REQUIRED COMPONENTS Network) # вход в Google: локальный адрес возврата
  target_sources(twitch-second PRIVATE src/full.cpp src/ytads.cpp)
  target_link_libraries(twitch-second PRIVATE Qt6::Network)
  target_compile_definitions(twitch-second PRIVATE TSS_FULL)
endif()
