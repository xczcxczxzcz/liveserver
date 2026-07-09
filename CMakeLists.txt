cmake_minimum_required(VERSION 3.16)
project(liveserver VERSION 0.1.3 LANGUAGES CXX)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(liveserver
        src/main.cpp
        src/liveserver/Logger.cpp
        src/liveserver/Logger.h
        src/liveserver/DirectoryListing.cpp
        src/liveserver/DirectoryListing.h
        src/liveserver/LiveReloadClient.cpp
        src/liveserver/LiveReloadClient.h
        src/liveserver/WebSocket.cpp
        src/liveserver/WebSocket.h
        src/liveserver/Server.cpp
        src/liveserver/Server.h
        src/liveserver/Request.cpp
        src/liveserver/Request.h
        src/liveserver/Response.cpp
        src/liveserver/Response.h
        src/liveserver/Route.h
        src/liveserver/KVList.h
        src/liveserver/Helpers.h
        external/minjson.hpp
        src/liveserver/ThreadPool.h
        src/liveserver/Config.h
        src/liveserver/Config.cpp
)
target_include_directories(liveserver PRIVATE external src)

install(TARGETS liveserver
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(FILES README.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
)

install(FILES LICENSE
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
        RENAME copyright
)

set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "liveserver")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_CONTACT "Theo <contact@imtheo.lol>")
set(CPACK_PACKAGE_VENDOR "liveserver")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Small Linux-only static dev server with live reload")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER ${CPACK_PACKAGE_CONTACT})
set(CPACK_DEBIAN_PACKAGE_SECTION "web")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6, libstdc++6")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)

include(CPack)
