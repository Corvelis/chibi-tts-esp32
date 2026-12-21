cmake_minimum_required(VERSION 3.22)
set(IDF_TARGET esp32p4)
set(PROJECT_VER "1.0.0-dev")
set(COMPONENTS main)
set(P4_GFX m5stack__m5gfx)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(chibi_corep4x)
# M5GFX 0.3.2 uses the new name from later IDF 6.x revisions.
if(IDF_VERSION_MAJOR EQUAL 6 AND IDF_VERSION_MINOR EQUAL 0 AND IDF_VERSION_PATCH EQUAL 0)
    idf_component_get_property(gfx ${P4_GFX} COMPONENT_LIB)
    target_link_libraries(${gfx} PRIVATE idf::bootloader_support)
    target_compile_options(${gfx} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-includeesp_flash_encrypt.h>"
        -Desp_efuse_is_flash_encryption_enabled=esp_flash_encryption_enabled)
endif()
