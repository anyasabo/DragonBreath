# The web/dist check and the header file of the security headers (roadmap B5, B7).
# CMakeLists.txt includes this file. tests/test_ui_cmake.py runs it in script mode:
#   cmake -DDIST=web/dist -DOUT=db_ui_headers.h -P components/db_ui/ui_dist.cmake

# Fail with the fix if a file of the UI build is missing.
function(db_ui_check_dist dist)
    foreach(file IN ITEMS index.html.gz headers.json bundle-packages.json)
        if(NOT EXISTS "${dist}/${file}")
            message(FATAL_ERROR "db_ui: ${dist}/${file} is missing. Run: mise run build:ui")
        endif()
    endforeach()
endfunction()

# Write a C header with one #define for each header of headers.json.
function(db_ui_write_headers headers_file out)
    file(READ "${headers_file}" headers_json)
    set(defines "")
    foreach(name IN ITEMS Content-Security-Policy X-Content-Type-Options Referrer-Policy Permissions-Policy)
        string(JSON value ERROR_VARIABLE json_error GET "${headers_json}" "${name}")
        if(json_error)
            message(FATAL_ERROR "db_ui: ${headers_file} has no ${name}. Run: mise run build:ui")
        endif()
        string(REPLACE "\\" "\\\\" value "${value}")
        string(REPLACE "\"" "\\\"" value "${value}")
        string(TOUPPER "${name}" macro)
        string(REPLACE "-" "_" macro "${macro}")
        string(APPEND defines "#define DB_UI_${macro} \"${value}\"\n")
    endforeach()
    file(CONFIGURE OUTPUT "${out}"
         CONTENT "// Generated from web/dist/headers.json by components/db_ui/ui_dist.cmake.\n#pragma once\n${defines}")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    db_ui_check_dist("${DIST}")
    db_ui_write_headers("${DIST}/headers.json" "${OUT}")
endif()
