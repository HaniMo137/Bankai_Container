cmake_minimum_required(VERSION 3.16)

project(Bankai VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_compile_options(-Wall -Wextra)

# Provision the default rootfs shell alongside the build executables.
set(BANKAI_BUSYBOX_DIR "${CMAKE_CURRENT_BINARY_DIR}/dependencies")
add_custom_command(
    OUTPUT "${BANKAI_BUSYBOX_DIR}/busybox"
    COMMAND ${CMAKE_COMMAND} -DARCH=${CMAKE_SYSTEM_PROCESSOR}
            "-DDEST=${BANKAI_BUSYBOX_DIR}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProvisionBusyBox.cmake"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProvisionBusyBox.cmake"
    VERBATIM
)
add_custom_target(bankai_busybox DEPENDS "${BANKAI_BUSYBOX_DIR}/busybox")

add_library(namespaces STATIC src/namespaces.cpp src/rootfs.cpp src/namespace_identity.cpp)

add_executable(bankai src/main.cpp)
target_compile_definitions(bankai PRIVATE BANKAI_VERSION="${PROJECT_VERSION}")
target_link_libraries(bankai PRIVATE namespaces cgroup_manager)
add_dependencies(bankai bankai_busybox)

target_include_directories(namespaces PUBLIC include)

add_library(cgroup_manager STATIC src/cgroup_manager.cpp)
target_sources(cgroup_manager PRIVATE src/cgroup_resources.cpp)
target_include_directories(cgroup_manager PUBLIC include)

add_executable(cgroup_lifecycle_test tests/cgroup_lifecycle_test.cpp)
target_link_libraries(cgroup_lifecycle_test PRIVATE cgroup_manager)

add_executable(namespace_test tests/namespace_test.cpp)
target_link_libraries(namespace_test PRIVATE namespaces)
add_dependencies(namespace_test bankai_busybox)

enable_testing()

add_test(NAME cgroup_lifecycle_test COMMAND cgroup_lifecycle_test)
set_tests_properties(cgroup_lifecycle_test PROPERTIES TIMEOUT 10)

add_test(
    NAME namespace_test
    COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_namespaces.sh
                 $<TARGET_FILE:namespace_test>
)

set_tests_properties(namespace_test PROPERTIES TIMEOUT 15)


set(BANKAI_ALPINE_ROOTFS "" CACHE PATH "Path to an extracted Alpine rootfs for integration tests")
add_test(
    NAME launcher_cli_test
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher.py
                    $<TARGET_FILE:bankai> --expected-version "${PROJECT_VERSION}"
)
set_tests_properties(launcher_cli_test PROPERTIES TIMEOUT 30)

set(BANKAI_LAUNCHER_TEST_ARGS --integration --expected-version "${PROJECT_VERSION}")
if(BANKAI_ALPINE_ROOTFS)
    list(APPEND BANKAI_LAUNCHER_TEST_ARGS --rootfs "${BANKAI_ALPINE_ROOTFS}")
endif()
add_test(
    NAME launcher_integration_test
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_launcher.py
                    $<TARGET_FILE:bankai> ${BANKAI_LAUNCHER_TEST_ARGS}
)
set_tests_properties(launcher_integration_test PROPERTIES TIMEOUT 120)

if(BANKAI_ALPINE_ROOTFS)
    add_test(
        NAME alpine_rootfs_test
        COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_rootfs.sh
                     $<TARGET_FILE:namespace_test> ${BANKAI_ALPINE_ROOTFS}
    )
    set_tests_properties(alpine_rootfs_test PROPERTIES TIMEOUT 20)
endif()

add_executable(cgroup_resources_test tests/cgroup_resources_test.cpp)
target_link_libraries(cgroup_resources_test PRIVATE cgroup_manager)
add_test(NAME cgroup_resources_test COMMAND cgroup_resources_test)
set_tests_properties(cgroup_resources_test PROPERTIES TIMEOUT 10)
