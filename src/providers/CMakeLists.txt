find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_package(ZLIB REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Concurrent)

add_library(lyric_providers STATIC
    providertransport.h providertransport.cpp
    providerdecode.h providerdecode.cpp
    neteaseencoding.h neteaseencoding.cpp
    qqqrcdecoder.h qqqrcdecoder.cpp
    qqmusicprovider.h qqmusicprovider.cpp
    neteaseprovider.h neteaseprovider.cpp
)
target_link_libraries(lyric_providers PUBLIC lyric_core Qt6::Network PRIVATE Qt6::Concurrent OpenSSL::Crypto ZLIB::ZLIB)
target_include_directories(lyric_providers PUBLIC "${PROJECT_SOURCE_DIR}/src")

add_executable(provider_probe "${PROJECT_SOURCE_DIR}/tests/integration/provider_probe.cpp")
target_link_libraries(provider_probe PRIVATE lyric_providers)
add_executable(qrc_probe "${PROJECT_SOURCE_DIR}/tests/integration/qrc_probe.cpp")
target_link_libraries(qrc_probe PRIVATE lyric_providers)

if(BUILD_TESTING)
    add_executable(test_provider "${PROJECT_SOURCE_DIR}/tests/unit/provider_test.cpp")
    target_link_libraries(test_provider PRIVATE lyric_providers Qt6::Test OpenSSL::Crypto)
    target_compile_definitions(test_provider PRIVATE PROVIDER_FIXTURE_DIR="${PROJECT_SOURCE_DIR}/tests/fixtures")
    lyric_add_test(NAME provider_boundary COMMAND test_provider)
    set_tests_properties(provider_boundary PROPERTIES TIMEOUT 30)
endif()
