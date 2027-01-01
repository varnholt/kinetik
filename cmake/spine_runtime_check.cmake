# The official Spine runtime, spine-cpp, to check that games pose Kinetik's Spine exports as Kinetik
# shows them (tests/spine_runtime_check.cpp). The Spine Runtimes are under the Spine Runtimes
# License: they are only fetched for this check and never built into Kinetik or shipped with it.
#
# One check program per Spine version Kinetik writes (4.1, 4.2 and 4.3), each with the runtime of
# that version, pinned to a commit. Only the sources of spine-cpp are fetched, not the whole
# repository; they moved up one folder in 4.3.

set(SPINE_RUNTIMES_URL https://github.com/EsotericSoftware/spine-runtimes.git)
set(SPINE_RUNTIME_4_1_COMMIT 77a5db0ec6d16331f5efbaa7662bba9355bd3424) # 4.1.56
set(SPINE_RUNTIME_4_2_COMMIT 0cc0803ea7003a51a1939b87262c8bedb4986494) # 4.2.121
set(SPINE_RUNTIME_4_3_COMMIT a58210a5f2e4230ddf3a4286b3161d23ba773af0) # branch 4.3, 2027-01-01

find_package(Git REQUIRED)

# Fetches spine-cpp at `commit` into `folder`, unless it is there already.
function(fetch_spine_cpp commit folder)
    if(EXISTS ${folder}/spine-cpp/spine-cpp/src/spine/Skeleton.cpp
       OR EXISTS ${folder}/spine-cpp/src/spine/Skeleton.cpp)
        return()
    endif()
    file(REMOVE_RECURSE ${folder})
    file(MAKE_DIRECTORY ${folder})
    foreach(
        step IN
        ITEMS
            "init -q"
            "remote add origin ${SPINE_RUNTIMES_URL}"
            "sparse-checkout set --no-cone /spine-cpp/spine-cpp/ /spine-cpp/src/ /spine-cpp/include/ /LICENSE"
            "fetch -q --depth 1 --filter=blob:none origin ${commit}"
            "checkout -q FETCH_HEAD")
        separate_arguments(arguments UNIX_COMMAND "${step}")
        execute_process(
            COMMAND ${GIT_EXECUTABLE} ${arguments}
            WORKING_DIRECTORY ${folder}
            RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "Fetching spine-cpp failed at: git ${step}")
        endif()
    endforeach()
endfunction()

foreach(version 4.1 4.2 4.3)
    string(REPLACE "." "_" suffix ${version})
    set(folder ${CMAKE_BINARY_DIR}/_deps/spine-runtimes-${suffix})
    fetch_spine_cpp(${SPINE_RUNTIME_${suffix}_COMMIT} ${folder})

    set(sources ${folder}/spine-cpp)
    if(EXISTS ${sources}/spine-cpp)
        set(sources ${sources}/spine-cpp)
    endif()
    file(GLOB spine_sources CONFIGURE_DEPENDS ${sources}/src/spine/*.cpp)
    add_library(spine_cpp_${suffix} STATIC ${spine_sources})
    target_include_directories(spine_cpp_${suffix} PUBLIC ${sources}/include)
    set_target_properties(spine_cpp_${suffix} PROPERTIES CXX_STANDARD 11)
    if(MSVC)
        target_compile_options(spine_cpp_${suffix} PRIVATE /w)
    else()
        target_compile_options(spine_cpp_${suffix} PRIVATE -w)
    endif()

    string(REPLACE "." ";" parts ${version})
    list(GET parts 1 minor)
    add_executable(spine_runtime_check_${suffix} tests/spine_runtime_check.cpp)
    target_link_libraries(spine_runtime_check_${suffix} PRIVATE kinetik_core spine_cpp_${suffix})
    target_compile_definitions(
        spine_runtime_check_${suffix} PRIVATE KINETIK_SPINE_RUNTIME_VERSION="${version}"
                                              KINETIK_SPINE_RUNTIME_MINOR=${minor})
    add_test(NAME spine_runtime_check_${suffix} COMMAND spine_runtime_check_${suffix}
                                                        ${CMAKE_SOURCE_DIR}/examples)
endforeach()
