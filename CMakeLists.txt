cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(NihongoInput VERSION 0.67.0)

file(GLOB SOURCES CONFIGURE_DEPENDS src/*.cpp)

# $modify のクラス名の重なりを調べる。別のファイルでも名前が同じだと片方に統合され、もう片方のフックが黙って消えるため
# （v0.57.0〜v0.66.0 で「練習で本来の曲」が動かなくなった原因）
set(MODIFY_NAMES "")
foreach(SRC ${SOURCES})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SRC})
    file(READ ${SRC} CONTENT)
    string(REGEX MATCHALL "class [$]modify[(][A-Za-z0-9_]+," FOUND "${CONTENT}")
    foreach(NAME ${FOUND})
        if (NAME IN_LIST MODIFY_NAMES)
            message(FATAL_ERROR "$modify のクラス名が重なっています: ${NAME} （${SRC}）")
        endif()
        list(APPEND MODIFY_NAMES "${NAME}")
    endforeach()
endforeach()

add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "環境変数 GEODE_SDK に Geode SDK の場所を設定してください")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

target_link_libraries(${PROJECT_NAME} imm32 winmm)
target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)

setup_geode_mod(${PROJECT_NAME})
