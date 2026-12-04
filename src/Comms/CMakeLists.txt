# ============================================================================
# Communications Module
# Handles all communication links (TCP, UDP, Serial, Bluetooth, etc.)
# ============================================================================

# ----------------------------------------------------------------------------
# Core Communication Sources
# ----------------------------------------------------------------------------
target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        LinkConfiguration.cc
        LinkConfiguration.h
        LinkInterface.cc
        LinkInterface.h
        LinkManager.cc
        LinkManager.h
        LogReplayLink.cc
        LogReplayLink.h
        LogReplayLinkController.cc
        LogReplayLinkController.h
        MAVLinkProtocol.cc
        MAVLinkProtocol.h
        TCPLink.cc
        TCPLink.h
        UdpIODevice.cc
        UdpIODevice.h
        UDPLink.cc
        UDPLink.h
)

# USB board information JSON data
qt_add_resources(${CMAKE_PROJECT_NAME} json_comm
    PREFIX "/json"
    FILES USBBoardInfo.json
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Uncomment to enable Qt socket debugging
# target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QABSTRACTSOCKET_DEBUG)

# ============================================================================
# Optional Communication Features
# ============================================================================

# ----------------------------------------------------------------------------
# Serial Port Communication
# ----------------------------------------------------------------------------

if(QGC_NO_SERIAL_LINK)
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_NO_SERIAL_LINK)
else()
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            QGCSerialPortInfo.cc
            QGCSerialPortInfo.h
            SerialLink.cc
            SerialLink.h
    )

    if(NOT ANDROID)
        target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE Qt6::SerialPort)
    endif()
endif()

# ----------------------------------------------------------------------------
# TTYS Link (POSIX serial link for the built-in UARTs of Android ground stations)
# ----------------------------------------------------------------------------
if(ANDROID)
    option(QGC_TTYS_LINK "Enable TTYS (built-in serial port) links" ON)
else()
    option(QGC_TTYS_LINK "Enable TTYS (built-in serial port) links" OFF)
endif()

if(QGC_TTYS_LINK)
    if(WIN32)
        message(FATAL_ERROR "QGC: QGC_TTYS_LINK needs a POSIX platform")
    endif()

    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            TTYSLink.cc
            TTYSLink.h
    )
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_TTYS_LINK)
endif()

# ----------------------------------------------------------------------------
# TCP Server Link (MAVLink forwarding over TCP)
# ----------------------------------------------------------------------------
if(QGC_TCP_FORWARDING_LINK)
    target_sources(${CMAKE_PROJECT_NAME}
        PRIVATE
            TCPServerLink.cc
            TCPServerLink.h
    )
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_TCP_FORWARDING_LINK)
endif()

# ----------------------------------------------------------------------------
# Bluetooth Communication
# ----------------------------------------------------------------------------
add_subdirectory(Bluetooth)

# ----------------------------------------------------------------------------
# ZeroConf/mDNS Service Discovery
# ----------------------------------------------------------------------------
if(QGC_ZEROCONF_ENABLED)
    CPMAddPackage(
        NAME qmdnsengine
        GITHUB_REPOSITORY Taisync/qmdnsengine
        GIT_TAG 09f089138ca2ec99cf500fd68de5ce2a8161bfa3
        EXCLUDE_FROM_ALL YES
        OPTIONS
            "BUILD_DOC OFF"
            "BUILD_EXAMPLES OFF"
            "BUILD_TESTS OFF"
    )

    if(TARGET qmdnsengine)
        qgc_disable_dependency_warnings(qmdnsengine)
        target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE qmdnsengine)
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE QGC_ZEROCONF_ENABLED)
    else()
        message(WARNING "QGC: qmdnsengine target not created, ZeroConf will be disabled")
    endif()
endif()

# ============================================================================
# Communication Link Subdirectories
# ============================================================================

add_subdirectory(MockLink)
