cmake_minimum_required(VERSION 3.15)
project(QTTabBarLite LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(QTTabBarLite SHARED
    qttabbar-lite/src/QTTabBarLite.cpp
    qttabbar-lite.def
)

target_compile_definitions(QTTabBarLite PRIVATE LITE UNICODE _UNICODE)
target_link_libraries(QTTabBarLite PRIVATE ole32 shell32 user32 gdi32 gdiplus advapi32 shlwapi comctl32)
target_compile_options(QTTabBarLite PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/W4>)
if(MSVC)
    target_compile_options(QTTabBarLite PRIVATE /EHsc /O1)
else()
    target_link_options(QTTabBarLite PRIVATE -static -static-libgcc -static-libstdc++)
    target_compile_options(QTTabBarLite PRIVATE -Os -s)
endif()
set_target_properties(QTTabBarLite PROPERTIES OUTPUT_NAME "QTTabBarLite" PREFIX "")