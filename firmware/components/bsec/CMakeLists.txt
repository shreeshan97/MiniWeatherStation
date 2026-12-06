idf_component_register(SRCS "bsec_config.c"
                       INCLUDE_DIRS "include")

# Bosch BSEC2 prebuilt algorithm (closed source, Bosch licence).
add_prebuilt_library(libalgobsec lib/${IDF_TARGET}/libalgobsec.a)
target_link_libraries(${COMPONENT_LIB} PUBLIC libalgobsec)
