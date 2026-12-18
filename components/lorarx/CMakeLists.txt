idf_component_register(SRCS "lorarx_core.c" INCLUDE_DIRS ".")
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-parentheses -Wno-unused-parameter -fsigned-char)
