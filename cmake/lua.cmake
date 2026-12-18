# Lua 5.4 (MIT licence) runs the script plugins. It is compiled as C++, so a script error unwinds
# through the editor's functions like an exception instead of jumping over them. Only the safe
# libraries are built: no files, no programs, no loading of native modules.
FetchContent_Declare(
    lua
    URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
    URL_HASH SHA256=9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30)
FetchContent_MakeAvailable(lua)

set(LUA_SOURCE_NAMES
    lapi
    lauxlib
    lbaselib
    lcode
    lcorolib
    lctype
    ldebug
    ldo
    ldump
    lfunc
    lgc
    llex
    lmathlib
    lmem
    lobject
    lopcodes
    lparser
    lstate
    lstring
    lstrlib
    ltable
    ltablib
    ltm
    lundump
    lutf8lib
    lvm
    lzio)
set(LUA_SOURCES)
foreach(name ${LUA_SOURCE_NAMES})
    list(APPEND LUA_SOURCES ${lua_SOURCE_DIR}/src/${name}.c)
endforeach()
set_source_files_properties(${LUA_SOURCES} PROPERTIES LANGUAGE CXX)
add_library(lua_lib STATIC ${LUA_SOURCES})
target_include_directories(lua_lib PUBLIC ${lua_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(lua_lib PRIVATE /W0)
    target_compile_definitions(lua_lib PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(lua_lib PRIVATE -w)
endif()
