# Services and applications. Sources are found by globbing; what gets started
# is decided by the application.fam manifests, which scripts/fam.py turns
# into the registry (applications.c) at configure time.
if(CMAKE_BUILD_EARLY_EXPANSION)
    # ESP-IDF first reads this file in script mode, only to learn the requirements.
    file(GLOB_RECURSE app_sources "*.c")
else()
    # In the real configure step, new or removed files trigger a re-configure.
    file(GLOB_RECURSE app_sources CONFIGURE_DEPENDS "*.c")
    file(GLOB_RECURSE app_manifests CONFIGURE_DEPENDS "application.fam")
endif()

set(app_registry "${CMAKE_CURRENT_BINARY_DIR}/applications.c")

if(NOT CMAKE_BUILD_EARLY_EXPANSION)
    idf_build_get_property(python PYTHON)
    execute_process(
        COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/../scripts/fam.py"
                --applications "${CMAKE_CURRENT_LIST_DIR}"
                --output "${app_registry}"
        RESULT_VARIABLE fam_result
    )
    if(NOT fam_result EQUAL 0)
        message(FATAL_ERROR "scripts/fam.py failed: fix the application.fam manifests")
    endif()
    # Re-run the configure step when a manifest changes.
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${app_manifests})
endif()

idf_component_register(
    SRCS ${app_sources} "${app_registry}"
    INCLUDE_DIRS "services" "main" "settings" "."
    REQUIRES furi furi_hal lib
)
