idf_component_register(SRCS "p25_voice.cpp"
    "dmr.cpp" "dsd_decoder.cpp" "dsd_filters.cpp" "dsd_logger.cpp" "dsd_mbe.cpp" "dsd_opts.cpp" "dsd_state.cpp" "dsd_symbol.cpp" "dsd_sync.cpp" "dstar.cpp" "ysf.cpp" "dpmr.cpp" "nxdn.cpp" "nxdnconvolution.cpp" "nxdncrc.cpp" "nxdnmessage.cpp" "p25p1_heuristics.cpp" "dsd_upsample.cpp" "fec.cpp" "viterbi.cpp" "viterbi3.cpp" "viterbi5.cpp" "crc.cpp" "pn.cpp" "mbefec.cpp" "locator.cpp" "phaselock.cpp" "timeutil.cpp"
    INCLUDE_DIRS "." PRIV_REQUIRES esp_timer)
target_compile_definitions(${COMPONENT_LIB} PUBLIC dsdcc_STATIC)

# Local-only opt-in. The supplied codec tree stays outside KSDR's redistributable package.
if(DEFINED KSDR_MBELIB_DIR AND NOT KSDR_MBELIB_DIR STREQUAL "")
    set(codec_sources mbelib.c ecc.c ambe3600x2400.c ambe3600x2450.c imbe7100x4400.c imbe7200x4400.c)
    list(TRANSFORM codec_sources PREPEND "${KSDR_MBELIB_DIR}/")
    add_library(ksdr_mbe STATIC ${codec_sources})
    set_property(SOURCE "${KSDR_MBELIB_DIR}/mbelib.c" APPEND PROPERTY COMPILE_OPTIONS
        "-include" "${CMAKE_CURRENT_SOURCE_DIR}/ksdr_mbe_cos.h")
    target_include_directories(ksdr_mbe PUBLIC "${KSDR_MBELIB_DIR}")
    target_compile_options(ksdr_mbe PRIVATE -Wno-missing-braces)
    target_link_libraries(ksdr_mbe PRIVATE idf::newlib idf::log m)
    target_link_libraries(${COMPONENT_LIB} PRIVATE ksdr_mbe)
    target_compile_definitions(${COMPONENT_LIB} PUBLIC DSD_USE_MBELIB KSDR_MBE_VOICE)
endif()
