cmake_minimum_required(VERSION 3.15)
project(QTTabBarLite LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(QTTabBarLite SHARED
    src/QTTabBarLite.cpp
    qttabbar-lite.def
)

target_compile_definitions(QTTabBarLite PRIVATE LITE UNICODE _UNICODE)
target_link_libraries(QTTabBarLite PRIVATE
    ole32 shell32 user32 gdi32 gdiplus advapi32 shlwapi comctl32)
if(MSVC)
    target_compile_options(QTTabBarLite PRIVATE /W4 /EHsc)
endif()
set_target_properties(QTTabBarLite PROPERTIES OUTPUT_NAME "QTTabBarLite" PREFIX "")