cmake_minimum_required(VERSION 3.16)
project(liveserver)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 20)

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
)
target_include_directories(liveserver PRIVATE external src)

install(TARGETS liveserver
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
