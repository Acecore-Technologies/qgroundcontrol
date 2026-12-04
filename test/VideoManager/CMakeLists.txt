# ============================================================================
# VideoManager Tests
# ============================================================================

add_subdirectory(GStreamer)

target_sources(${CMAKE_PROJECT_NAME}
    PRIVATE
        VideoManagerInitTest.cc
        VideoManagerInitTest.h
        VideoManagerSettingsTest.cc
        VideoManagerSettingsTest.h
)

add_qgc_test(VideoManagerInitTest LABELS Unit)
add_qgc_test(VideoManagerSettingsTest LABELS Unit)
