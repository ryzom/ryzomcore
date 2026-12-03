if (NOT TARGET unit_test)
    add_custom_target(unit_test)
endif()

function(add_test_executable name)
    add_executable(${ARGV})
    target_link_libraries("${name}"
            PRIVATE
            GTest::gtest_main
            GTest::gmock
    )

    add_test(NAME "${name}" COMMAND "${name}")
    target_compile_features("${name}" PRIVATE cxx_std_17)

    add_dependencies(unit_test "${name}")
endfunction()

# A test program that needs a target the build may not have (a library or a tool of an optional feature). When the
# feature that makes the target is on and the target is not defined (yet), the configuration is wrong: it stops with
# the reason, rather than leaving the tests out without a word. When the feature is off, what the test leaves out is
# said with a warning. test: the test program; target: what it needs; feature: the option (or condition) that builds
# the target, by name, and its value; what: what of the test needs the target.
function(require_test_target test target feature feature_on what)
    if (TARGET ${target})
        return()
    endif ()
    if (feature_on)
        message(FATAL_ERROR "${test}: ${feature} is on but ${target} is not a target when the test is configured, so ${what} would be left out: "
                "define ${target} before ${test} (the order of the ADD_SUBDIRECTORY calls), or turn ${feature} off")
    endif ()
    message(WARNING "${test}: ${target} is not built (${feature} is off), so ${what} are left out")
endfunction()
