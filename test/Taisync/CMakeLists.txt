# ============================================================================
# Taisync Unit Tests
# Tests for the link data of the Taisync radio in the remote controller
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        TaisyncInfoTest.cc
        TaisyncInfoTest.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(TaisyncInfoTest LABELS Integration Vehicle)
