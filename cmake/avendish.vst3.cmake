# Skip this back-end's setup (and its dependencies) entirely when it is disabled,
# so a single-back-end build -- e.g. one avnd-addon CI lane that passes
# -DAVND_ENABLE_VST3=OFF -- doesn't fetch/build what it won't use (godot-cpp, the
# VST3 SDK, ...). Matches _avnd_dispatch_backend: only act when explicitly OFF.
if(DEFINED AVND_ENABLE_VST3 AND NOT AVND_ENABLE_VST3)
  return()
endif()

set(VST3_SDK_ROOT "" CACHE PATH "VST3 SDK path")
option(AVND_FETCH_VST3_SDK "Fetch the VST3 SDK when VST3_SDK_ROOT is not set" OFF)

if(NOT VST3_SDK_ROOT AND AVND_FETCH_VST3_SDK)
  include(FetchContent)
  FetchContent_Declare(
    avnd_vst3sdk
    GIT_REPOSITORY "https://github.com/steinbergmedia/vst3sdk"
    GIT_TAG v3.7.14_build_55
    GIT_SUBMODULES base cmake pluginterfaces public.sdk
    GIT_PROGRESS true
  )
  FetchContent_GetProperties(avnd_vst3sdk)
  if(NOT avnd_vst3sdk_POPULATED)
    FetchContent_Populate(avnd_vst3sdk)
  endif()
  if(EXISTS "${avnd_vst3sdk_SOURCE_DIR}/pluginterfaces/base/funknown.h")
    set(VST3_SDK_ROOT "${avnd_vst3sdk_SOURCE_DIR}" CACHE PATH "VST3 SDK path" FORCE)
    # Plug-in library only: no samples, hosting tools, validator or vstgui
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
  endif()
endif()

if(NOT VST3_SDK_ROOT)
  function(avnd_make_vst3)
  endfunction()

  return()
endif()

if(APPLE)
  set(AVND_VST3_CODESIGN_IDENTITY "-" CACHE STRING
    "Identity that signs macOS VST3 bundles after each link (- for an ad-hoc signature, empty to skip signing)")
endif()

if(WIN32)
  # Needed because on windows we need admin permissions which does not work on CI
  # (see smtg_create_directory_as_admin_win)
  set(SMTG_PLUGIN_TARGET_PATH "${CMAKE_CURRENT_BINARY_DIR}/vst3_path" CACHE PATH "vst3 folder")
  file(MAKE_DIRECTORY "${SMTG_PLUGIN_TARGET_PATH}")
endif()

# https://forums.steinberg.net/t/pluginterfaces-lib-compilation-error-win-10-vs-2022/768976/3
if(MSVC)
  set(SMTG_USE_STDATOMIC_H OFF)
endif()

set(SMTG_ADD_VST3_HOSTING_SAMPLES 0)
set(SMTG_ADD_VST3_HOSTING_SAMPLES 0 CACHE INTERNAL "")

add_definitions(-DDEVELOPMENT)
include_directories("${VST3_SDK_ROOT}")

# VST3 uses COM APIs which require no virtual dtors in interfaces
if(NOT MSVC)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-non-virtual-dtor")
endif()

# When the surrounding build uses the static CRT (/MT) -- e.g. an addon that ships
# a Max external forces CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded for the whole tree
# (see avendish.cmake) -- the VST3 SDK must use it too: it doesn't honour
# CMAKE_MSVC_RUNTIME_LIBRARY, so its base.lib stays /MD and clashes with the /MT
# objects at link time (LNK2038). Detect the static runtime directly (the "...DLL"
# variants are the dynamic /MD ones) rather than keying on AVND_ENABLE_MAX, so a
# single-backend build (e.g. the vst3-only CI lane, where MAX is off but the addon
# still set /MT globally) is covered too.
if(MSVC AND (AVND_ENABLE_MAX
    OR (CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "MultiThreaded"
        AND NOT CMAKE_MSVC_RUNTIME_LIBRARY MATCHES "DLL")))
  set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)
endif()

add_subdirectory("${VST3_SDK_ROOT}" "${CMAKE_BINARY_DIR}/vst3_sdk")

# The SDK's `base` target uses pluginterfaces symbols (FUID, FUnknown, ...)
# but never declares the dependency; with a single-pass linker (GNU ld) base
# then ends up after pluginterfaces on the link line and the plug-ins ship
# with undefined Steinberg::FUID::* symbols. Declare it for them.
if(TARGET base AND TARGET pluginterfaces)
  target_link_libraries(base PUBLIC pluginterfaces)
endif()

function(avnd_make_vst3)
  cmake_parse_arguments(AVND "" "TARGET;MAIN_FILE;MAIN_CLASS;C_NAME" "" ${ARGN})
  set(AVND_FX_TARGET "${AVND_TARGET}_vst3")
  add_library(${AVND_FX_TARGET} MODULE)

  configure_file(
    "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/prototype.cpp.in"
    "${CMAKE_BINARY_DIR}/${AVND_C_NAME}_vst3.cpp"
    @ONLY
    NEWLINE_STYLE LF
  )

  target_sources(
    ${AVND_FX_TARGET}
    PRIVATE
      "${AVND_MAIN_FILE}"
      "${CMAKE_BINARY_DIR}/${AVND_C_NAME}_vst3.cpp"
  )

  # Compute the per-OS arch subdir per the VST3 spec layout.
  # https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Locations+Format/Plugin+Format.html
  string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _avnd_vst3_proc)
  if(APPLE)
    set(_avnd_vst3_archdir "MacOS")
  elseif(WIN32)
    if(_avnd_vst3_proc MATCHES "amd64|x86_64|x64")
      set(_avnd_vst3_archdir "x86_64-win")
    elseif(_avnd_vst3_proc MATCHES "arm64|aarch64")
      set(_avnd_vst3_archdir "arm64-win")
    elseif(_avnd_vst3_proc MATCHES "arm")
      set(_avnd_vst3_archdir "arm-win")
    else()
      set(_avnd_vst3_archdir "x86-win")
    endif()
  else()
    if(_avnd_vst3_proc MATCHES "amd64|x86_64|x64")
      set(_avnd_vst3_archdir "x86_64-linux")
    elseif(_avnd_vst3_proc MATCHES "aarch64|arm64")
      set(_avnd_vst3_archdir "aarch64-linux")
    elseif(_avnd_vst3_proc MATCHES "armv7|arm")
      set(_avnd_vst3_archdir "armv7l-linux")
    elseif(_avnd_vst3_proc MATCHES "i.86")
      set(_avnd_vst3_archdir "i386-linux")
    else()
      set(_avnd_vst3_archdir "${_avnd_vst3_proc}-linux")
    endif()
  endif()

  # VST3 spec wants <name>.so on Linux (no lib prefix), <name>.vst3 on Windows,
  # and a plain <name> binary inside MacOS/ on macOS.
  if(APPLE)
    # macOS: produce the bundle <C_NAME>.vst3/Contents/MacOS/<C_NAME>, with
    # Contents/Info.plist written by CMake from the template at generate time
    # (hosts and Gatekeeper reject a bundle without it). To change the bundle
    # identifier or version, set MACOSX_BUNDLE_GUI_IDENTIFIER,
    # MACOSX_BUNDLE_BUNDLE_VERSION or MACOSX_BUNDLE_SHORT_VERSION_STRING on
    # the <target>_vst3 target.
    set_target_properties(
      ${AVND_FX_TARGET}
      PROPERTIES
        OUTPUT_NAME "${AVND_C_NAME}"
        PREFIX ""
        SUFFIX ""
        BUNDLE TRUE
        BUNDLE_EXTENSION "vst3"
        MACOSX_BUNDLE_INFO_PLIST "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "${AVND_C_NAME}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "ossia.${AVND_C_NAME}.vst3"
        MACOSX_BUNDLE_BUNDLE_VERSION "1.0"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
        XCODE_ATTRIBUTE_MACH_O_TYPE mh_bundle
        LIBRARY_OUTPUT_DIRECTORY vst3
        RUNTIME_OUTPUT_DIRECTORY vst3
        ARCHIVE_OUTPUT_DIRECTORY vst3
    )

    # Add Contents/PkgInfo, then sign the whole bundle. On Apple silicon the
    # linker signs the binary alone, and this signature also covers
    # Info.plist and PkgInfo.
    add_custom_command(
      TARGET ${AVND_FX_TARGET} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy
              "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/PkgInfo"
              "$<TARGET_BUNDLE_CONTENT_DIR:${AVND_FX_TARGET}>/PkgInfo"
      VERBATIM
    )
    if(AVND_VST3_CODESIGN_IDENTITY)
      set(_avnd_vst3_codesign_flags --force --sign "${AVND_VST3_CODESIGN_IDENTITY}")
      if(NOT AVND_VST3_CODESIGN_IDENTITY STREQUAL "-")
        # A certificate signature is meant for notarization, which needs the
        # hardened runtime and a secure timestamp.
        list(APPEND _avnd_vst3_codesign_flags --options runtime --timestamp)
      endif()
      add_custom_command(
        TARGET ${AVND_FX_TARGET} POST_BUILD
        COMMAND codesign ${_avnd_vst3_codesign_flags}
                "$<TARGET_BUNDLE_DIR:${AVND_FX_TARGET}>"
        VERBATIM
      )
    endif()
  else()
    set(_avnd_vst3_outdir "vst3/${AVND_C_NAME}.vst3/Contents/${_avnd_vst3_archdir}")
    if(WIN32)
      set(_avnd_vst3_suffix ".vst3")
    else()
      set(_avnd_vst3_suffix ".so")
    endif()

    # The MSVC linker writes the import library (.lib) and the exports file
    # (.exp) into ARCHIVE_OUTPUT_DIRECTORY. Hosts do not use them, so keep
    # them out of the bundle.
    set_target_properties(
      ${AVND_FX_TARGET}
      PROPERTIES
        OUTPUT_NAME "${AVND_C_NAME}"
        PREFIX ""
        SUFFIX "${_avnd_vst3_suffix}"
        LIBRARY_OUTPUT_DIRECTORY "${_avnd_vst3_outdir}"
        RUNTIME_OUTPUT_DIRECTORY "${_avnd_vst3_outdir}"
        ARCHIVE_OUTPUT_DIRECTORY vst3_implib
        VS_GLOBAL_IgnoreImportLibrary true
    )
  endif()

  target_link_libraries(
    ${AVND_FX_TARGET}
    PUBLIC
      Avendish::Avendish_vst3
      sdk_common pluginterfaces
      DisableExceptions
  )
  if(APPLE)
    find_library(COREFOUNDATION_FK CoreFoundation)
    target_link_libraries(
      ${AVND_FX_TARGET}
      PRIVATE
        ${COREFOUNDATION_FK}
    )
  endif()

  avnd_common_setup("${AVND_TARGET}" "${AVND_FX_TARGET}")
endfunction()

add_library(Avendish_vst3 INTERFACE)
target_link_libraries(Avendish_vst3 INTERFACE Avendish)
add_library(Avendish::Avendish_vst3 ALIAS Avendish_vst3)

target_sources(Avendish PRIVATE
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/audio_effect.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/bus_info.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/component.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/component_base.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/configure.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/connection_point.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/controller.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/controller_base.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/factory.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/helpers.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/metadata.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/programs.hpp"
  "${AVND_SOURCE_DIR}/include/avnd/binding/vst3/refcount.hpp"
)
