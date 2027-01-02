cmake_minimum_required(VERSION 3.20)
project(TacticalFPS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------------------
# gamedata: catalogues (weapons, modes, maps, skins) and quality tiers.
# Platform independent: builds on Windows, Android and Linux.
# ---------------------------------------------------------------------------
add_library(gamedata STATIC
    src/content/Content.cpp
    src/content/Content.h
    src/render/Quality.cpp
    src/render/Quality.h
    src/game/Audio.cpp
    src/game/BotModel.cpp
    src/game/BotBrain.cpp
    src/game/Nav.cpp
    src/game/Ragdoll.cpp
    src/game/Game.cpp
    src/game/GameFx.cpp
    src/game/Guard.cpp
    src/game/GameRender.cpp
    src/game/Hud.cpp
    src/game/LevelGeometry.cpp
    src/game/Map.cpp
    src/game/MapDetail.cpp
    src/game/Gore.cpp
    src/game/Posters.cpp
    src/game/Vehicles.cpp
)
target_include_directories(gamedata PUBLIC src)
find_package(Threads REQUIRED)  # the lightmap is baked on all cores
target_link_libraries(gamedata PUBLIC Threads::Threads)

if(NOT ANDROID)
    add_executable(content_dump tools/content_dump.cpp)
    target_link_libraries(content_dump PRIVATE gamedata)

    enable_testing()
    add_test(NAME content_checks COMMAND content_dump)

    add_executable(game_test tools/game_test.cpp)
    target_link_libraries(game_test PRIVATE gamedata)
    add_test(NAME game_rules COMMAND game_test ${CMAKE_SOURCE_DIR}/assets/runtime)
endif()

if(MSVC)
    target_compile_options(gamedata PRIVATE /W4 /permissive- /utf-8)
    if(TARGET content_dump)
        target_compile_options(content_dump PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(game_test PRIVATE /W4 /permissive- /utf-8)
    endif()
else()
    target_compile_options(gamedata PRIVATE -Wall -Wextra)
    if(TARGET content_dump)
        target_compile_options(content_dump PRIVATE -Wall -Wextra)
        target_compile_options(game_test PRIVATE -Wall -Wextra)
    endif()
endif()

# ---------------------------------------------------------------------------
# tacticalfps: Android client (NativeActivity), OpenGL ES 3 backend.
# Built by Gradle through android/app/build.gradle (externalNativeBuild).
# ---------------------------------------------------------------------------
if(ANDROID)
    if(NOT DEFINED ANDROID_NDK AND DEFINED CMAKE_ANDROID_NDK)
        set(ANDROID_NDK ${CMAKE_ANDROID_NDK})
    endif()
    set(APP_GLUE_DIR ${ANDROID_NDK}/sources/android/native_app_glue)

    add_library(native_app_glue STATIC ${APP_GLUE_DIR}/android_native_app_glue.c)
    target_include_directories(native_app_glue PUBLIC ${APP_GLUE_DIR})

    add_library(tacticalfps SHARED
        src/platform/android/android_main.cpp
        src/render/RendererFactory.cpp
        src/render/gles/GLESRenderer.cpp
        src/render/gles/GLESRenderer.h
        src/render/IRenderer.h
        src/game/Math.h
        src/core/Log.h
    )
    target_include_directories(tacticalfps PRIVATE src)
    target_compile_options(tacticalfps PRIVATE -Wall -Wextra -O2)
    target_link_libraries(tacticalfps PRIVATE gamedata native_app_glue android log aaudio EGL GLESv3 ${CMAKE_DL_LIBS})
    # keep the NativeActivity entry point that the static glue library provides
    set_target_properties(tacticalfps PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate")
endif()

# ---------------------------------------------------------------------------
# game: Windows client, Direct3D 11 backend.
# ---------------------------------------------------------------------------
if(WIN32)
    add_executable(game WIN32
        src/main.cpp
        src/render/IRenderer.h
        src/render/RendererFactory.h
        src/render/RendererFactory.cpp
        src/render/d3d11/D3D11Renderer.h
        src/render/d3d11/D3D11Renderer.cpp
        src/input/Input.h
        src/game/Camera.h
        src/core/Log.h
        src/core/Config.h
    )
    target_include_directories(game PRIVATE src)
    target_compile_definitions(game PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(game PRIVATE gamedata d3d11 dxgi d3dcompiler user32 gdi32)

    if(MSVC)
        target_compile_options(game PRIVATE /W4 /permissive- /utf-8)
    endif()

    # config.json is copied next to the executable after every build
    add_custom_command(TARGET game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${CMAKE_SOURCE_DIR}/assets/config.json
                $<TARGET_FILE_DIR:game>/config.json)
endif()
