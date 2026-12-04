add_executable(CoreCSMTest  main.cpp)
target_link_libraries(CoreCSMTest PRIVATE AxionCore TestsConfig)
add_test(NAME CoreCSMTest COMMAND CoreCSMTest)
axion_setup_executable(CoreCSMTest "Tests")

axion_add_distribution(CoreCSMTest)
