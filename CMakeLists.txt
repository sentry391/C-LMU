cmake_minimum_required(VERSION 3.20)
project(LMUBroadcast VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_definitions(-DUNICODE -D_UNICODE)

# SDK path for Le Mans Ultimate SharedMemoryInterface
# Configure via: cmake -DLMU_SDK_PATH="C:/path/to/SharedMemoryInterface" ..
set(LMU_SDK_PATH "" CACHE PATH "Path to LMU SharedMemoryInterface SDK (Support/SharedMemoryInterface folder)")
option(LMU_REQUIRE_SDK "Fail configuration rather than build without official SDK" OFF)
option(LMU_COMPAT_SHM "Build with the built-in LMU-compatible reader when no official SDK is supplied" ON)
if(LMU_REQUIRE_SDK AND NOT LMU_SDK_PATH)
    message(FATAL_ERROR "Shared Memory build requires -DLMU_SDK_PATH=<SDK directory>")
endif()
if(LMU_SDK_PATH)
    foreach(header SharedMemoryInterface.hpp InternalsPlugin.hpp PluginObjects.hpp)
        if(NOT EXISTS "${LMU_SDK_PATH}/${header}")
            message(FATAL_ERROR "LMU SDK header missing: ${LMU_SDK_PATH}/${header}")
        endif()
    endforeach()
endif()
set(LMU_HAS_SHM OFF)
if(LMU_SDK_PATH OR LMU_COMPAT_SHM)
    set(LMU_HAS_SHM ON)
endif()
if(LMU_COMPAT_SHM AND NOT LMU_SDK_PATH)
    add_compile_definitions(CLMU_SHARED_MEMORY_COMPAT)
    message(STATUS "Using built-in LMU Shared Memory compatibility backend")
endif()

# ---- Dependencies: prefer vcpkg, fallback to vendored ----
# nlohmann_json
find_package(nlohmann_json QUIET)
if(NOT nlohmann_json_FOUND)
    set(NLOHMANN_JSON_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor")
    message(STATUS "nlohmann_json: using vendored copy")
else()
    message(STATUS "nlohmann_json: found via vcpkg")
endif()

# imgui
find_package(imgui QUIET)
if(NOT imgui_FOUND)
    set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui")
    set(IMGUI_SOURCES
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
        ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
    )
    message(STATUS "imgui: using vendored copy")
else()
    message(STATUS "imgui: found via vcpkg")
    # vcpkg includes the selected backend sources in imgui::imgui.
endif()

# doctest (for tests)
find_package(doctest QUIET)
if(NOT doctest_FOUND)
    set(DOCTEST_HEADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor")
    message(STATUS "doctest: using vendored copy")
else()
    message(STATUS "doctest: found via vcpkg")
endif()

set(PROJECT_SOURCES
    main.cpp
    core/Application.cpp
    core/ConfigManager.cpp
    core/GameDataReader.cpp
    core/UDPReader.cpp
    core/ReaderFactory.cpp
    core/CameraSystem.cpp
    core/RESTReader.cpp
    core/HybridReader.cpp
    core/WebSocketReader.cpp
    broadcast/DriverListManager.cpp
    broadcast/IncidentTracker.cpp
    broadcast/DriverAutopilot.cpp
    broadcast/CameraAutopilot.cpp
    broadcast/AnchoredCar.cpp
    broadcast/FavoritesManager.cpp
    broadcast/ReplayManager.cpp
    broadcast/IncidentDetector.cpp
    broadcast/IncidentClassifier.cpp
    broadcast/IncidentScoreEngine.cpp
    broadcast/MultiCarDetector.cpp
    broadcast/ImpactDetector.cpp
    broadcast/ContactDetector.cpp
    broadcast/SurfaceDetector.cpp
    broadcast/OffTrackDetector.cpp
    broadcast/SpinDetector.cpp
    broadcast/WheelLockDetector.cpp
    broadcast/DamageDetector.cpp
    broadcast/StoppedDetector.cpp
    broadcast/MechanicalDetector.cpp
    broadcast/SuddenStopDetector.cpp
    broadcast/StoppedCarDetector.cpp
    broadcast/ActionCluster.cpp
    broadcast/OvertakePredictor.cpp
    broadcast/BattleTracker.cpp
    broadcast/ClassFocusTracker.cpp
    broadcast/PressureHistory.cpp
    ui/MainOverlay.cpp
    ui/CameraControlPanel.cpp
    ui/ManifestWindow.cpp
    resource.rc
)

if(LMU_HAS_SHM)
    list(APPEND PROJECT_SOURCES core/SHMReader.cpp)
    message(STATUS "Including SHMReader")
    add_compile_definitions(HAVE_LMU_SDK)
else()
    message(WARNING "LMU_SDK_PATH not set - SHMReader excluded from build")
endif()

add_executable(${PROJECT_NAME} WIN32 ${PROJECT_SOURCES} ${IMGUI_SOURCES})

# Include directories
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# nlohmann_json
if(nlohmann_json_FOUND)
    target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)
else()
    target_include_directories(${PROJECT_NAME} PRIVATE ${NLOHMANN_JSON_INCLUDE_DIR})
endif()

# imgui
if(imgui_FOUND)
    target_link_libraries(${PROJECT_NAME} PRIVATE imgui::imgui)
else()
    target_include_directories(${PROJECT_NAME} PRIVATE
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
    )
endif()

if(LMU_SDK_PATH)
    target_include_directories(${PROJECT_NAME} PRIVATE "${LMU_SDK_PATH}")
    message(STATUS "LMU SDK found at: ${LMU_SDK_PATH}")
elseif(NOT LMU_HAS_SHM)
    message(WARNING "Shared Memory explicitly disabled")
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
    d3d11.lib
    dxgi.lib
    winmm.lib
    winhttp.lib
)

# Copy fonts next to executable for runtime access
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/fonts"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/fonts"
)

# Copy manifest next to executable so it can be updated without recompiling
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/manifest.md"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/manifest.md"
)

# Copy the incident-detection refactor report next to the executable
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/INCIDENT_DETECTION_REPORT.md"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/INCIDENT_DETECTION_REPORT.md"
)

# Copy the shared-memory reader hardening report next to the executable
# (only when present, so builds without the report keep working)
if(EXISTS "${CMAKE_SOURCE_DIR}/SHM_READER_HARDENING_REPORT.md")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_SOURCE_DIR}/SHM_READER_HARDENING_REPORT.md"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>/SHM_READER_HARDENING_REPORT.md"
    )
endif()

# ---- Tests ----
set(DOCTEST_HEADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/vendor")
set(TEST_SOURCES
    tests/TestMain.cpp
    tests/TestConfigManager.cpp
    tests/TestReplayManager.cpp
    tests/TestRESTStandings.cpp
    broadcast/ReplayManager.cpp
    core/CameraSystem.cpp
    tests/TestIncidentDetector.cpp
    tests/TestIncidentDetectorV2.cpp
    tests/TestIncidentClassifier.cpp
    tests/TestAccidentModel.cpp
    tests/TestGreenFlag.cpp
    tests/TestOvertakePredictor.cpp
    core/RESTReader.cpp
    core/ConfigManager.cpp
    core/GameDataReader.cpp
    broadcast/IncidentDetector.cpp
    broadcast/IncidentClassifier.cpp
    broadcast/IncidentTracker.cpp
    broadcast/IncidentScoreEngine.cpp
    broadcast/MultiCarDetector.cpp
    broadcast/ImpactDetector.cpp
    broadcast/ContactDetector.cpp
    broadcast/SurfaceDetector.cpp
    broadcast/OffTrackDetector.cpp
    broadcast/SpinDetector.cpp
    broadcast/WheelLockDetector.cpp
    broadcast/DamageDetector.cpp
    broadcast/StoppedDetector.cpp
    broadcast/MechanicalDetector.cpp
    broadcast/SuddenStopDetector.cpp
    broadcast/StoppedCarDetector.cpp
    broadcast/ActionCluster.cpp
    broadcast/OvertakePredictor.cpp
    broadcast/PressureHistory.cpp
    broadcast/BattleTracker.cpp
    broadcast/ClassFocusTracker.cpp
)

if(LMU_HAS_SHM)
    list(APPEND TEST_SOURCES
        tests/TestSHMReader.cpp
        tests/TestHybridReader.cpp
        tests/TestGreenFlagET.cpp
        core/SHMReader.cpp
        core/HybridReader.cpp
    )
    message(STATUS "Including SHM/HybridReader tests")
else()
    message(WARNING "LMU_SDK_PATH not set - skipping SHM/HybridReader tests")
endif()

add_executable(${PROJECT_NAME}_tests ${TEST_SOURCES})
target_compile_definitions(${PROJECT_NAME}_tests PRIVATE NOMINMAX)

target_include_directories(${PROJECT_NAME}_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

# nlohmann_json for tests
if(nlohmann_json_FOUND)
    target_link_libraries(${PROJECT_NAME}_tests PRIVATE nlohmann_json::nlohmann_json)
else()
    target_include_directories(${PROJECT_NAME}_tests PRIVATE ${NLOHMANN_JSON_INCLUDE_DIR})
endif()

# doctest
if(doctest_FOUND)
    target_link_libraries(${PROJECT_NAME}_tests PRIVATE doctest::doctest)
else()
    target_include_directories(${PROJECT_NAME}_tests PRIVATE ${DOCTEST_HEADER_DIR})
endif()

if(LMU_SDK_PATH)
    target_include_directories(${PROJECT_NAME}_tests PRIVATE "${LMU_SDK_PATH}")
endif()

# RESTReader uses WinHTTP.
target_link_libraries(${PROJECT_NAME}_tests PRIVATE winhttp)

# ---- Tools ----
# LMUStatus is optional; skip it when its source file is not present in this checkout.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/LMUStatus/main.cpp")
    add_subdirectory(tools/LMUStatus)
else()
    message(WARNING "Skipping LMUStatus: tools/LMUStatus/main.cpp is missing")
endif()

