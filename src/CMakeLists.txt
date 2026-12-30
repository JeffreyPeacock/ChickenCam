file(GLOB sources "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
idf_component_register(SRCS ${sources} INCLUDE_DIRS "." "../include")
