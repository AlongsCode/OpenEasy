# Point Boost_INCLUDE_DIR and OPENSSL_ROOT_DIR at an existing static SDK to
# skip the corresponding download. Keep source trees outside the checkout.
include(FetchContent)
if(NOT Boost_INCLUDE_DIR AND NOT BOOST_ROOT AND NOT DEFINED ENV{BOOST_ROOT})
    FetchContent_Declare(btboost
        URL https://archives.boost.io/release/1.86.0/source/boost_1_86_0.tar.bz2
        URL_HASH SHA256=1bed88e40401b2cb7a1f76d4bab499e352fa4d0c5f31c0dbae64e24d34d7513b
        SOURCE_SUBDIR headers-only)
    FetchContent_MakeAvailable(btboost)
    set(Boost_INCLUDE_DIR "${btboost_SOURCE_DIR}" CACHE PATH "Boost header directory")
endif()
set(Boost_NO_BOOST_CMAKE ON)
set(OPENSSL_USE_STATIC_LIBS TRUE)
set(OPENSSL_MSVC_STATIC_RT TRUE)
if(NOT OPENSSL_INCLUDE_DIR AND NOT OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR})
    find_program(BT_PERL perl REQUIRED)
    FetchContent_Declare(bttls
        URL https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz
        URL_HASH SHA256=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
        SOURCE_SUBDIR sources-only)
    FetchContent_MakeAvailable(bttls)
    set(tls "${bttls_BINARY_DIR}")
    file(MAKE_DIRECTORY "${tls}")
    if(MSVC)
        set(platform VC-WIN32)
        if(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(platform VC-WIN64A)
        endif()
        find_program(BT_MAKE nmake REQUIRED)
        set(build "${BT_MAKE}" /nologo build_libs)
    else()
        set(platform linux-x86_64 -fPIC -ffunction-sections -fdata-sections)
        if(CMAKE_SYSROOT)
            list(APPEND platform "--sysroot=${CMAKE_SYSROOT}" "-isystem${CMAKE_SYSROOT}/usr/include/x86_64-linux-gnu")
        endif()
        find_program(BT_MAKE make REQUIRED)
        set(build "${BT_MAKE}" -j4 build_libs)
    endif()
    if(NOT EXISTS "${tls}/complete")
        message(STATUS "Preparing static OpenSSL for ${platform} in ${tls}")
        execute_process(COMMAND "${BT_PERL}" "${bttls_SOURCE_DIR}/Configure" ${platform}
            no-shared no-apps no-tests no-asm no-module no-legacy no-docs no-dso
            "--prefix=${tls}/install" --libdir=lib
            WORKING_DIRECTORY "${tls}" COMMAND_ERROR_IS_FATAL ANY)
        execute_process(COMMAND ${build} WORKING_DIRECTORY "${tls}"
            OUTPUT_FILE "${tls}/build.log" COMMAND_ERROR_IS_FATAL ANY)
        file(COPY "${bttls_SOURCE_DIR}/include/openssl" "${tls}/include/openssl"
            DESTINATION "${tls}/sdk/include" FILES_MATCHING PATTERN "*.h")
        file(TOUCH "${tls}/complete")
    endif()
    set(OPENSSL_INCLUDE_DIR "${tls}/sdk/include" CACHE PATH "")
    if(MSVC)
        set(LIB_EAY_RELEASE "${tls}/libcrypto.lib" CACHE FILEPATH "")
        set(SSL_EAY_RELEASE "${tls}/libssl.lib" CACHE FILEPATH "")
    else()
        set(OPENSSL_CRYPTO_LIBRARY "${tls}/libcrypto.a" CACHE FILEPATH "")
        set(OPENSSL_SSL_LIBRARY "${tls}/libssl.a" CACHE FILEPATH "")
    endif()
endif()
find_package(OpenSSL REQUIRED COMPONENTS SSL Crypto)
FetchContent_Declare(lt
    URL https://github.com/arvidn/libtorrent/releases/download/v2.0.16/libtorrent-rasterbar-2.0.16.tar.gz
    URL_HASH SHA256=8463b8d786141c3923dbf54ab34e5c3312af9913b591239cb0e30f66ead34b9b)
FetchContent_MakeAvailable(lt)
