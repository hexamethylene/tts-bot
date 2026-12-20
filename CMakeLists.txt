cmake_minimum_required(VERSION 3.16)
project(tts_bot CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── vcpkg toolchain ──────────────────────────────────────────────────────────
# Pass -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
# or set VCPKG_ROOT env var and let the preset pick it up.

find_package(TgBot REQUIRED)      # vcpkg: tgbot-cpp
find_package(CURL REQUIRED)       # vcpkg: curl
find_package(nlohmann_json REQUIRED)  # vcpkg: nlohmann-json
find_package(OpenSSL REQUIRED)    # vcpkg: openssl (pulled by tgbot-cpp)
find_package(Threads REQUIRED)

add_executable(tts_bot main.cpp)

target_link_libraries(tts_bot PRIVATE
    TgBot::TgBot
    CURL::libcurl
    nlohmann_json::nlohmann_json
    OpenSSL::SSL
    OpenSSL::Crypto
    Threads::Threads
)

# Copy voices.json next to the binary on every build
add_custom_command(TARGET tts_bot POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/voices.json"
        "$<TARGET_FILE_DIR:tts_bot>/voices.json"
    COMMENT "Copying voices.json"
)
