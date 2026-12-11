# -*- cmake -*-
# libcrystalfrost replacement for indra/cmake/Copy3rdPartyLibs.cmake.
# Upstream stages the viewer's runtime DLLs (FMOD, CEF, VLC, ...).
# Everything we use is linked statically, so this is an empty target
# that llcommon can still depend on.
include_guard()

if (NOT TARGET stage_third_party_libs)
    add_custom_target(stage_third_party_libs)
endif ()
