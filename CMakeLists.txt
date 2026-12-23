cmake_minimum_required(VERSION 3.16)
project(kalideck VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(KALIDECK_EMBED_ASSETS "Embed built web UI (kali-deck/dist) directly into the binary" ON)
option(KALIDECK_STATIC_LINK "Attempt static linking where supported" OFF)

find_package(Threads REQUIRED)
find_package(Python3 COMPONENTS Interpreter)

set(EMBED_DIR "${CMAKE_BINARY_DIR}/generated")
set(EMBED_HEADER "${EMBED_DIR}/embedded_assets.hpp")
file(MAKE_DIRECTORY "${EMBED_DIR}")

set(DIST_DIR "${CMAKE_SOURCE_DIR}/kali-deck/dist")
set(EMBED_SCRIPT "${CMAKE_SOURCE_DIR}/scripts/embed_assets.py")

if(KALIDECK_EMBED_ASSETS AND Python3_FOUND AND EXISTS "${DIST_DIR}/index.html")
  file(GLOB_RECURSE DIST_FILES "${DIST_DIR}/*")
  add_custom_command(
    OUTPUT "${EMBED_HEADER}"
    COMMAND "${Python3_EXECUTABLE}" "${EMBED_SCRIPT}" "${DIST_DIR}" "${EMBED_HEADER}"
    DEPENDS "${EMBED_SCRIPT}" ${DIST_FILES}
    COMMENT "Embedding compressed web UI assets into embedded_assets.hpp"
    VERBATIM
  )
else()
  file(WRITE "${EMBED_HEADER}"
    "#pragma once\n"
    "#include <cstddef>\n"
    "#include <string_view>\n"
    "namespace kalideck::assets {\n"
    "struct Asset { std::string_view path; std::string_view mime; std::string_view etag; const unsigned char* data; std::size_t size; bool gzipped; };\n"
    "inline const Asset* find(std::string_view) { return nullptr; }\n"
    "inline constexpr std::size_t count = 0;\n"
    "}\n"
  )
endif()

set(KALIDECK_SOURCES
  src/platform.cpp
  src/crypto.cpp
  src/json.cpp
  src/config.cpp
  src/http.cpp
  src/auth.cpp
  src/docker.cpp
  src/jobs.cpp
  src/pty.cpp
  src/system.cpp
  src/tools.cpp
  src/privacy.cpp
  src/llms.cpp
  src/server.cpp
  src/cli.cpp
  src/main.cpp
  "${EMBED_HEADER}"
)

add_executable(kalideck ${KALIDECK_SOURCES})
target_include_directories(kalideck PRIVATE src "${EMBED_DIR}")

if(MSVC)
  target_compile_options(kalideck PRIVATE /W4 /utf-8 /guard:cf /sdl)
  target_compile_definitions(kalideck PRIVATE _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
  target_link_libraries(kalideck PRIVATE ws2_32 bcrypt iphlpapi Threads::Threads)
else()
  target_compile_options(kalideck PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wformat=2 -Werror=return-type
    -fstack-protector-strong
  )
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_options(kalideck PRIVATE -D_FORTIFY_SOURCE=2)
  endif()
  if(UNIX AND NOT APPLE AND NOT ANDROID)
    target_compile_options(kalideck PRIVATE -fPIE)
    target_link_options(kalideck PRIVATE -pie -Wl,-z,relro,-z,now -Wl,-z,noexecstack)
    target_link_libraries(kalideck PRIVATE util Threads::Threads)
  elseif(ANDROID)
    # Termux / Android Bionic provides forkpty in libc and ignores -lutil.
    target_compile_options(kalideck PRIVATE -fPIE)
    target_link_options(kalideck PRIVATE -pie -Wl,-z,relro,-z,now)
    target_link_libraries(kalideck PRIVATE Threads::Threads)
  elseif(WIN32)
    target_compile_definitions(kalideck PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    target_link_libraries(kalideck PRIVATE ws2_32 bcrypt iphlpapi Threads::Threads)
  else()
    target_link_libraries(kalideck PRIVATE Threads::Threads)
  endif()
endif()

if(KALIDECK_STATIC_LINK AND UNIX AND NOT APPLE AND NOT ANDROID)
  target_link_options(kalideck PRIVATE -static-libgcc -static-libstdc++)
endif()

install(TARGETS kalideck RUNTIME DESTINATION bin)
