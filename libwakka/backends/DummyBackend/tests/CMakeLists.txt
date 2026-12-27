add_unit_test(dummytest
    DummyTest.cpp
)

add_unit_test(updatedummytest
    UpdateDummyTest.cpp
)
target_link_libraries(updatedummytest
    KF6::CoreAddons
)

add_test(NAME headless-updates
         COMMAND Wakka::App --backends dummy --headless-update)

# Must exit on its own when there is nothing to update
add_test(NAME headless-updates-none
         COMMAND Wakka::App --backends dummy --headless-update)
set_tests_properties(headless-updates-none PROPERTIES
                     ENVIRONMENT WAKKA_DUMMY_NO_UPDATES=1
                     TIMEOUT 30)
