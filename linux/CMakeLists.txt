cmake_minimum_required(VERSION 3.21)
project(m7camera VERSION 0.1.1 DESCRIPTION "Manual7 camera for Omarchy A" LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)

option(OMACAM_BUILD_APP "Build the app (needs Qt Quick and Linux V4L2)" ON)
option(OMACAM_BUILD_TESTS "Build the unit tests" ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)
qt_standard_project_setup(REQUIRES 6.5)
add_compile_definitions(QT_NO_KEYWORDS)

# What needs no camera and no window: which node is which camera, the modes,
# photo names and the frame-to-picture conversion.
add_library(omacam_core STATIC
    src/core/cameras.cpp src/core/cameras.h
    src/core/orientation.cpp src/core/orientation.h
    src/core/photos.cpp src/core/photos.h
    ../Core/M7Math.c ../Core/M7Math.h
    src/core/focussweep.cpp src/core/focussweep.h
)
target_include_directories(omacam_core PUBLIC src)
target_link_libraries(omacam_core PUBLIC Qt6::Core Qt6::Gui)

if(OMACAM_BUILD_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Quick DBus GuiPrivate)
    find_program(QSB_EXECUTABLE NAMES qsb HINTS /usr/lib/qt6/bin /usr/bin REQUIRED)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
    set(OMACAM_QSB_FILES)
    foreach(shader nv12.vert nv12.frag)
        set(src "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}")
        set(dst "${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader}.qsb")
        add_custom_command(
            OUTPUT "${dst}"
            COMMAND "${QSB_EXECUTABLE}" --glsl "100es,300es,120,150,330" --hlsl 50 --msl 12 -o "${dst}" "${src}"
            DEPENDS "${src}"
            COMMENT "Baking shader ${shader}"
        )
        list(APPEND OMACAM_QSB_FILES "${dst}")
    endforeach()
    qt_add_executable(m7camera
        src/main.cpp
        src/manual.cpp src/manual.h
        src/tapfocus.cpp src/tapfocus.h
        src/controller.cpp src/controller.h
        src/frameitem.cpp src/frameitem.h
        src/sleepguard.cpp src/sleepguard.h
        src/theme.cpp src/theme.h
        src/worker.cpp src/worker.h
    )
    qt_add_resources(m7camera "omacam_shaders"
        PREFIX "/omacam/shaders"
        BASE "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        FILES ${OMACAM_QSB_FILES}
    )
    qt_add_qml_module(m7camera
        URI Omacam
        VERSION 1.0
        # Not build/Omacam: on a case-insensitive disk that is the program.
        OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml/Omacam
        QML_FILES qml/Main.qml qml/M7Panel.qml qml/FocusSquare.qml qml/Gallery.qml
    )
    target_compile_definitions(m7camera PRIVATE OMACAM_VERSION="${PROJECT_VERSION}")
    target_link_libraries(m7camera PRIVATE omacam_core Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::DBus)

    install(TARGETS m7camera RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES data/dev.manual7.camera.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES data/dev.manual7.camera.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()

if(OMACAM_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    foreach(name cameras photos convert orientation focus)
        qt_add_executable(tst_${name} tests/tst_${name}.cpp)
        target_link_libraries(tst_${name} PRIVATE omacam_core Qt6::Test)
        add_test(NAME ${name} COMMAND tst_${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
endif()
