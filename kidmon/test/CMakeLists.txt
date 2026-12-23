set(PROJECT_TST kidmon-test)

set(TEST_SRCS
   agent/KidmonAgentTest.cpp
   common/UtilsTest.cpp
   data/MessagesTest.cpp
   os/ApiTest.cpp
   os/ProcessLauncherTest.cpp
   repo/AsyncRepositoryTest.cpp
   repo/CountingRepositoryTest.cpp
   repo/FileSystemRepositoryTest.cpp
   repo/MultiRepositoryTest.cpp
   repo/RawFileRangeTest.cpp
   repo/RepositoryFactoryTest.cpp
   repo/RepositoryMigratorTest.cpp
   repo/SqliteRepositoryTest.cpp
   server/AgentManagerTest.cpp
   server/AuthorizationHandlerTest.cpp
   server/KidmonServerTest.cpp
)

add_executable(${PROJECT_TST} ${TEST_SRCS})
target_link_libraries(${PROJECT_TST} PRIVATE kidmon)

# RawFileRangeTest exercises an internal header that lives under src/ (it is not
# part of the library's public include surface). The test root itself is on the
# include path so tests can pull in shared helpers via "support/...".
target_include_directories(${PROJECT_TST}
   PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_CURRENT_SOURCE_DIR}/../src
)

# For code coverage
InstrumentForCoverage(${PROJECT_TST})
CleanCoverage(${PROJECT_TST})

AddTests(${PROJECT_TST})
