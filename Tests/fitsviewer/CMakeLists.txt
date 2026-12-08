if (StellarSolver_FOUND)
ADD_EXECUTABLE( testfitsdata testfitsdata.cpp )
TARGET_LINK_LIBRARIES( testfitsdata ${TEST_LIBRARIES})
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/m47_sim_stars.fits
            ${CMAKE_CURRENT_BINARY_DIR}/m47_sim_stars.fits)
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/ngc4535-autofocus1.fits
            ${CMAKE_CURRENT_BINARY_DIR}/ngc4535-autofocus1.fits)
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/ngc4535-autofocus2.fits
            ${CMAKE_CURRENT_BINARY_DIR}/ngc4535-autofocus2.fits)
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/ngc4535-autofocus3.fits
            ${CMAKE_CURRENT_BINARY_DIR}/ngc4535-autofocus3.fits)
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/bahtinov-focus.fits
            ${CMAKE_CURRENT_BINARY_DIR}/bahtinov-focus.fits)
ADD_CUSTOM_COMMAND( TARGET testfitsdata POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/header_with_slashes.fits
            ${CMAKE_CURRENT_BINARY_DIR}/header_with_slashes.fits)
ADD_TEST( NAME FitsDataTest COMMAND testfitsdata )
SET_TESTS_PROPERTIES( FitsDataTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( teststackmemoryestimator teststackmemoryestimator.cpp )
TARGET_LINK_LIBRARIES( teststackmemoryestimator ${TEST_LIBRARIES})
ADD_TEST( NAME StackMemoryEstimatorTest COMMAND teststackmemoryestimator )
SET_TESTS_PROPERTIES( StackMemoryEstimatorTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testfitsstack testfitsstack.cpp )
TARGET_LINK_LIBRARIES( testfitsstack ${TEST_LIBRARIES})
ADD_TEST( NAME FitsStackTest COMMAND testfitsstack )
SET_TESTS_PROPERTIES( FitsStackTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testfitsdirwatcher testfitsdirwatcher.cpp )
TARGET_LINK_LIBRARIES( testfitsdirwatcher ${TEST_LIBRARIES})
ADD_TEST( NAME FitsDirWatcherTest COMMAND testfitsdirwatcher )
SET_TESTS_PROPERTIES( FitsDirWatcherTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testsolverbenchmark testsolverbenchmark.cpp )
TARGET_LINK_LIBRARIES( testsolverbenchmark ${TEST_LIBRARIES})
ADD_TEST( NAME SolverBenchmarkTest COMMAND testsolverbenchmark )
SET_TESTS_PROPERTIES( SolverBenchmarkTest PROPERTIES LABELS "benchmark")

ADD_EXECUTABLE( testfitsviewroi testfitsviewroi.cpp )
TARGET_LINK_LIBRARIES( testfitsviewroi ${TEST_LIBRARIES})
ADD_CUSTOM_COMMAND( TARGET testfitsviewroi POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/roi-selection.fits
            ${CMAKE_CURRENT_BINARY_DIR}/roi-selection.fits)
ADD_TEST( NAME FitsViewROITest COMMAND testfitsviewroi )
SET_TESTS_PROPERTIES( FitsViewROITest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testlivestackdirectory testlivestackdirectory.cpp )
TARGET_LINK_LIBRARIES( testlivestackdirectory ${TEST_LIBRARIES})
ADD_TEST( NAME LiveStackDirectoryTest COMMAND testlivestackdirectory )
SET_TESTS_PROPERTIES( LiveStackDirectoryTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testlineprofile testlineprofile.cpp )
TARGET_LINK_LIBRARIES( testlineprofile ${TEST_LIBRARIES})
ADD_TEST( NAME LineProfileTest COMMAND testlineprofile )
SET_TESTS_PROPERTIES( LineProfileTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( testartificialflat testartificialflat.cpp )
TARGET_LINK_LIBRARIES( testartificialflat ${TEST_LIBRARIES})
ADD_TEST( NAME ArtificialFlatTest COMMAND testartificialflat )
SET_TESTS_PROPERTIES( ArtificialFlatTest PROPERTIES LABELS "stable")

ADD_EXECUTABLE( test_livestackwebcast test_livestackwebcast.cpp )
TARGET_LINK_LIBRARIES( test_livestackwebcast ${TEST_LIBRARIES})
ADD_CUSTOM_COMMAND( TARGET test_livestackwebcast POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy
            ${CMAKE_CURRENT_SOURCE_DIR}/m47_sim_stars.fits
            ${CMAKE_CURRENT_BINARY_DIR}/m47_sim_stars.fits)
ADD_TEST( NAME LiveStackWebcastTest COMMAND test_livestackwebcast )
SET_TESTS_PROPERTIES( LiveStackWebcastTest PROPERTIES LABELS "stable")
endif()
