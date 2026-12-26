cmake_minimum_required(VERSION 3.16)
project(TextProStudio LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(TextProStudio WIN32
    main.cpp
    TextEngine.h
    TextEngine.cpp
    MainWindow.h
    MainWindow.cpp
    res/app.rc
)

set_property(SOURCE res/app.rc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/res/chinese_dict.bin"
)

target_compile_definitions(TextProStudio PRIVATE UNICODE _UNICODE)

target_link_libraries(TextProStudio PRIVATE
    gdiplus
    comctl32
    comdlg32
    shell32
    ole32
    dwmapi
    uxtheme
)

if (MSVC)
    target_compile_options(TextProStudio PRIVATE /utf-8 /O2 /MT)
    set_target_properties(TextProStudio PROPERTIES
        LINK_FLAGS "/MANIFEST:EMBED /MANIFESTINPUT:\"${CMAKE_CURRENT_SOURCE_DIR}/res/app.manifest\""
    )
elseif (MINGW)
    target_compile_options(TextProStudio PRIVATE -O2 -finput-charset=UTF-8 -fexec-charset=UTF-8)
    target_link_options(TextProStudio PRIVATE -static -static-libgcc -static-libstdc++)
endif()
