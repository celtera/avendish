include(CTest)

function(avnd_add_static_test theTarget theFile)
  add_library("${theTarget}" STATIC "${theFile}")
  avnd_common_setup("" "${theTarget}")
endfunction()

function(avnd_add_executable_test theTarget theFile)
  add_executable("${theTarget}" "${theFile}")
  add_test(NAME "${theTarget}" COMMAND "${theTarget}")
  avnd_common_setup("" "${theTarget}")
endfunction()

function(avnd_add_catch_test theTarget theFile)
  add_executable("${theTarget}" "${theFile}")
  add_test(NAME "${theTarget}" COMMAND "${theTarget}")
  avnd_common_setup("" "${theTarget}")
  target_link_libraries("${theTarget}" PRIVATE Catch2::Catch2WithMain)
endfunction()

if(BUILD_TESTING)
  if(TARGET Reverser_AUDIO_EFFECT_godot)
    set_property(TARGET Reverser_AUDIO_EFFECT_godot PROPERTY AVND_GODOT_TEST_SCRIPT
      "${AVND_SOURCE_DIR}/tests/godot/reverser_properties.gd")
  endif()

  if(NOT TARGET Catch2::Catch2WithMain)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.16.1
    )
    
    FetchContent_MakeAvailable(Catch2)
    if(NOT TARGET Catch2::Catch2WithMain)
        message(WARNING "libremidi: Catch2::Catch2WithMain target not found")
        return()
    endif()
  endif()


  avnd_add_static_test(test_introspection tests/test_introspection.cpp)
  avnd_add_static_test(test_introspection_rec tests/test_introspection_rec.cpp)
  avnd_add_static_test(test_predicate tests/test_predicate.cpp)
  avnd_add_static_test(test_vintage tests/tests_vintage.cpp)
  avnd_add_static_test(test_channels tests/tests_channels.cpp)
  avnd_add_static_test(test_function_reflection tests/tests_function_reflection.cpp)
  avnd_add_static_test(test_audioprocessor tests/test_audioprocessor.cpp)
  avnd_add_static_test(test_index_in_struct tests/test_index_in_struct.cpp)

  avnd_add_executable_test(test_introspection_many tests/test_introspection_many.cpp)
  avnd_add_executable_test(test_reflection tests/test_reflection.cpp)
  avnd_add_executable_test(test_flat_tie tests/test_flat_tie.cpp)
  avnd_add_executable_test(test_parse_number tests/test_parse_number.cpp)
  avnd_add_executable_test(test_dynamic_combobox tests/test_dynamic_combobox.cpp)
  avnd_add_executable_test(test_process_tick tests/test_process_tick.cpp)

  avnd_add_catch_test(test_quantification tests/quantification.cpp)
  avnd_add_catch_test(test_gain tests/objects/gain.cpp)
  avnd_add_catch_test(test_rhythm tests/objects/rhythm.cpp)
  avnd_add_catch_test(test_patternal tests/objects/patternal.cpp)
  avnd_add_catch_test(test_array_combiner tests/objects/array_combiner.cpp)

  if(TARGET ossia::ossia)
    avnd_add_catch_test(test_ossia_values tests/test_ossia_values.cpp)
    target_link_libraries(test_ossia_values PRIVATE ossia::ossia)
    avnd_add_catch_test(test_ossia_timed_values tests/test_ossia_timed_values.cpp)
    target_link_libraries(test_ossia_timed_values PRIVATE ossia::ossia)
    avnd_add_catch_test(test_ossia_midi tests/test_ossia_midi.cpp)
    target_link_libraries(test_ossia_midi PRIVATE ossia::ossia)
    avnd_add_catch_test(test_ossia_voices tests/test_ossia_voices.cpp)
    target_link_libraries(test_ossia_voices PRIVATE ossia::ossia)
    avnd_add_catch_test(test_ossia_audio tests/test_ossia_audio.cpp)
    target_link_libraries(test_ossia_audio PRIVATE ossia::ossia)

    # The sequencer graph fixture is not installed with the public SDK.
    get_target_property(ossia_src ossia::ossia SOURCE_DIR)
    set(ossia_tests "${ossia_src}/../tests")
    if(EXISTS "${ossia_tests}/Dataflow/EffectLanesRig.hpp" AND
       EXISTS "${ossia_src}/ossia/dataflow/nodes/effect_lanes.hpp")
      avnd_add_catch_test(test_ossia_effect_lanes tests/test_ossia_effect_lanes.cpp)
      target_include_directories(test_ossia_effect_lanes PRIVATE
        "${ossia_tests}" "${ossia_tests}/catch")
      target_link_libraries(test_ossia_effect_lanes PRIVATE ossia::ossia)
    endif()
  endif()

  # Polyphony: one effect instance per channel, each seeing only its own
  # samples (a binding calling init_channels with the compile-time count made
  # channel 1 a copy of channel 0).
  avnd_add_catch_test(test_polyphony_channels tests/objects/polyphony_channels.cpp)

  # Report parsing / stall detection of the Max golden harness. Pure Python, no
  # Max needed -- these cover the bugs that once made the harness blame slow
  # objects for crashing Max.
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(
      NAME test_max_golden_harness
      COMMAND "${Python3_EXECUTABLE}" -m unittest discover
              -s "${AVND_SOURCE_DIR}/tooling/tests"
      WORKING_DIRECTORY "${AVND_SOURCE_DIR}")
  endif()

  # clap_plugin_params::flush event application.
  if(AVND_ENABLE_CLAP AND CLAP_HEADER)
    avnd_add_catch_test(test_params_flush tests/objects/params_flush.cpp)
    target_include_directories(test_params_flush PRIVATE "${CLAP_HEADER}")
  endif()
endif()

