# Tests/ekos/mount — tests for the Ekos Mount module
IF (INDI_FOUND)
INCLUDE_DIRECTORIES(${INDI_INCLUDE_DIR})

ENDIF ()

ADD_EXECUTABLE( test_autocenter test_autocenter.cpp )
TARGET_LINK_LIBRARIES( test_autocenter ${TEST_LIBRARIES})
ADD_TEST( NAME TestAutoCenter COMMAND test_autocenter )
SET_TESTS_PROPERTIES( TestAutoCenter PROPERTIES LABELS "stable")
