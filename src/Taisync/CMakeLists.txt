# ============================================================================
# Taisync Module
# Link data of the Taisync radio in the remote controller
# ============================================================================

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        TaisyncInfo.cc
        TaisyncInfo.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
