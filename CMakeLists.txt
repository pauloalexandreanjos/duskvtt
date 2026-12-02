cmake_minimum_required(VERSION 3.21)

# vcpkg installs manifest dependencies during the first project() call.
option(BUILD_TESTING "Build tests" ON)
if(BUILD_TESTING)
    list(APPEND VCPKG_MANIFEST_FEATURES tests)
endif()

project(DuskVTT LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CTest)

add_subdirectory(
    external/duskui
    ${CMAKE_BINARY_DIR}/_deps/duskui
)

# DuskUI enables these outlines for Debug builds by default. This example
# renders its UI without them, including when the application is built in Debug.
get_target_property(_duskui_definitions duskui_ui COMPILE_DEFINITIONS)
if(_duskui_definitions)
    list(REMOVE_ITEM _duskui_definitions "$<$<CONFIG:Debug>:SHOW_DEBUG_OUTLINES>")
    set_target_properties(duskui_ui PROPERTIES COMPILE_DEFINITIONS "${_duskui_definitions}")
endif()

find_package(unofficial-enet CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(SDL3 CONFIG REQUIRED)
find_package(FFMPEG REQUIRED)
find_program(PDFINFO_EXECUTABLE NAMES pdfinfo REQUIRED)
find_program(PDFTOPPM_EXECUTABLE NAMES pdftoppm REQUIRED)
find_program(GLSLC_EXECUTABLE NAMES glslc REQUIRED)
set(VTT_LIGHT_SHADER_DIR "${CMAKE_CURRENT_BINARY_DIR}/shaders")
foreach(stage vert frag)
    add_custom_command(
        OUTPUT "${VTT_LIGHT_SHADER_DIR}/light-mask.${stage}.spv"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${VTT_LIGHT_SHADER_DIR}"
        COMMAND "${GLSLC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/light-mask.${stage}"
            -o "${VTT_LIGHT_SHADER_DIR}/light-mask.${stage}.spv"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/light-mask.${stage}"
        VERBATIM)
endforeach()
add_custom_target(vtt_light_shaders DEPENDS
    "${VTT_LIGHT_SHADER_DIR}/light-mask.vert.spv"
    "${VTT_LIGHT_SHADER_DIR}/light-mask.frag.spv")

add_library(vtt_pdf STATIC src/pdf_document.cpp)
target_include_directories(vtt_pdf PUBLIC src)
target_link_libraries(vtt_pdf PUBLIC SDL3::SDL3)
target_compile_definitions(vtt_pdf PRIVATE
    PDFINFO_EXECUTABLE="${PDFINFO_EXECUTABLE}"
    PDFTOPPM_EXECUTABLE="${PDFTOPPM_EXECUTABLE}")

add_executable(event_demo src/event_demo.cpp)
target_include_directories(event_demo PRIVATE src)
target_link_libraries(event_demo PRIVATE unofficial::enet::enet Threads::Threads)

add_library(vtt_core STATIC src/vtt_session.cpp src/chat_commands.cpp src/campaign.cpp
    src/campaign_manifest.cpp src/campaign_assets.cpp src/asset_sync.cpp src/scenes.cpp
    src/chat_history.cpp src/app_settings.cpp src/campaign_library.cpp src/character_sheets.cpp
    src/items.cpp src/item_session.cpp src/tokens.cpp src/entity_session.cpp src/music.cpp src/music_audio.cpp src/music_session.cpp src/roll_request.cpp src/measurements.cpp src/lighting.cpp)
target_include_directories(vtt_core PUBLIC src)
target_include_directories(vtt_core PRIVATE ${FFMPEG_INCLUDE_DIRS})
target_link_directories(vtt_core PRIVATE ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(vtt_core PUBLIC unofficial::enet::enet Threads::Threads
    PRIVATE SDL3::SDL3 ${FFMPEG_LIBRARIES})

add_executable(duskvtt src/main.cpp src/app_ui.cpp src/scene_editor.cpp src/pdf_library.cpp src/character_sheet_builder.cpp src/character_sheet_view.cpp src/item_tabletop.cpp src/token_tabletop.cpp src/entity_ui.cpp src/music_player.cpp src/roll_requests.cpp src/board_measurements.cpp src/board_lighting.cpp src/lighting_renderer.cpp)
add_dependencies(duskvtt vtt_light_shaders)
target_link_libraries(duskvtt PRIVATE DuskUI::UI DuskGPU::DuskGPU vtt_core vtt_pdf)

target_compile_definitions(duskvtt PRIVATE
    APP_BACKGROUND_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/background.jpg"
    APP_WELCOME_VIDEO_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/welcome.mp4"
    APP_UI_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/vtt.json"
    APP_SOURCE_PATH="${CMAKE_CURRENT_SOURCE_DIR}"
    APP_SHADER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/external/duskui/external/duskgpu/shaders"
    APP_LIGHT_SHADER_PATH="${VTT_LIGHT_SHADER_DIR}"
)

if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_executable(duskvtt_tests
        test/app_ui_tests.cpp
        test/pdf_document_tests.cpp
        test/pdf_library_tests.cpp
        test/first_launch_tests.cpp
        test/app_settings_tests.cpp
        test/campaign_tests.cpp
        test/campaign_file_dialog_tests.cpp
        test/campaign_asset_tests.cpp
        test/chat_command_tests.cpp
        test/chat_history_tests.cpp
        test/roll_animation_tests.cpp
        test/roll_request_tests.cpp
        test/character_sheet_tests.cpp
        test/scene_tests.cpp
        test/token_tests.cpp
        test/item_tests.cpp
        test/entity_tests.cpp
        test/measurement_tests.cpp
        test/lighting_tests.cpp
        test/music_tests.cpp
        test/queues_tests.cpp
        test/event_processing_tests.cpp
        test/networking_tests.cpp
        test/vtt_tests.cpp
        src/app_ui.cpp
        src/pdf_library.cpp
        src/character_sheet_builder.cpp
        src/character_sheet_view.cpp
        src/item_tabletop.cpp src/token_tabletop.cpp
        src/entity_ui.cpp
        src/music_player.cpp
        src/roll_requests.cpp
        src/board_measurements.cpp
        src/board_lighting.cpp
        src/lighting_renderer.cpp
        src/scene_editor.cpp
    )
    target_include_directories(duskvtt_tests PRIVATE src)
    target_compile_definitions(duskvtt_tests PRIVATE PDF_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
        APP_LIGHT_SHADER_PATH="${VTT_LIGHT_SHADER_DIR}")
    add_dependencies(duskvtt_tests vtt_light_shaders)
    target_link_libraries(duskvtt_tests PRIVATE
        GTest::gtest_main
        DuskUI::UI
        vtt_core
        vtt_pdf
        Threads::Threads
    )

    include(GoogleTest)
    gtest_discover_tests(duskvtt_tests)
endif()
