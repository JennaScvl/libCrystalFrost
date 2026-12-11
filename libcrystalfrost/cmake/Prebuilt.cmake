# -*- cmake -*-
# libcrystalfrost replacement for indra/cmake/Prebuilt.cmake.
#
# Upstream shells out to the autobuild tool. We read the same package
# URL and hash straight from autobuild.xml and fetch/extract it ourselves,
# so upstream dependency bumps arrive automatically on merge.
include_guard()

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(CF_AUTOBUILD_XML "${CF_ROOT_DIR}/autobuild.xml")
set(CF_AUTOBUILD_PLATFORM "windows64" CACHE STRING "autobuild.xml platform key")
set(CF_PACKAGE_CACHE "${CMAKE_BINARY_DIR}/package-cache")

function(cf_install_prebuilt _binary)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" -I
                "${CF_CMAKE_DIR}/autobuild_package.py"
                "${CF_AUTOBUILD_XML}" "${_binary}" "${CF_AUTOBUILD_PLATFORM}"
        OUTPUT_VARIABLE _info
        ERROR_VARIABLE _err
        RESULT_VARIABLE _rc
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    if (NOT _rc EQUAL 0)
        message(FATAL_ERROR "Prebuilt '${_binary}': ${_err}")
    endif ()
    list(GET _info 0 _url)
    list(GET _info 1 _hash)
    list(GET _info 2 _algo)
    string(TOUPPER "${_algo}" _algo)

    set(_marker "${AUTOBUILD_INSTALL_DIR}/cmake_tracking/${_binary}.hash")
    if (EXISTS "${_marker}")
        file(READ "${_marker}" _installed)
        if ("${_installed}" STREQUAL "${_hash}")
            return()
        endif ()
    endif ()

    get_filename_component(_file "${_url}" NAME)
    set(_archive "${CF_PACKAGE_CACHE}/${_file}")
    set(_hash_args)
    if (_hash AND _algo MATCHES "^(MD5|SHA1|SHA256|SHA512)$")
        set(_hash_args EXPECTED_HASH "${_algo}=${_hash}")
    else ()
        message(WARNING "Prebuilt '${_binary}': hash algorithm '${_algo}' not verifiable by CMake")
    endif ()

    message(STATUS "Fetching prebuilt ${_binary} (${_file})")
    file(DOWNLOAD "${_url}" "${_archive}" ${_hash_args} STATUS _status TLS_VERIFY ON)
    list(GET _status 0 _dl_rc)
    if (NOT _dl_rc EQUAL 0)
        list(GET _status 1 _dl_msg)
        file(REMOVE "${_archive}")
        message(FATAL_ERROR "Prebuilt '${_binary}': download failed: ${_dl_msg}")
    endif ()

    file(ARCHIVE_EXTRACT INPUT "${_archive}" DESTINATION "${AUTOBUILD_INSTALL_DIR}")
    file(WRITE "${_marker}" "${_hash}")
endfunction()

macro (use_prebuilt_binary _binary)
    cf_install_prebuilt(${_binary})
endmacro ()

# Same as upstream: only meaningful for Conan builds.
macro (use_system_binary package)
  if (USE_CONAN)
    target_link_libraries(ll::${package} INTERFACE CONAN_PKG::${package})
    foreach (extra_pkg "${ARGN}")
      if (extra_pkg)
        target_link_libraries(ll::${package} INTERFACE CONAN_PKG::${extra_pkg})
      endif ()
    endforeach ()
    return()
  endif ()
endmacro ()
