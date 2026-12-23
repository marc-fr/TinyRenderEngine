## Setup

set(LINK_LIB_LIST ${PROJECT_NAME} ${OPENGL_LIBRARY} ${GLEW_SHARED_LIBRARY_RELEASE} ${SDL2_LIBRARY} ${SDL2_IMAGE_LIBRARY} ${FREETYPE_LIBRARIES} ${TIFF_LIBRARIES} ${OPUS_LIBRARIES})
message(STATUS "${PROJECT_NAME} : LINK_LIB_LIST is ${LINK_LIB_LIST}")

add_definitions(-DTESTIMPORTPATH=\"${CMAKE_SOURCE_DIR}/\")

include_directories(${CMAKE_SOURCE_DIR})

## Add executables

add_executable(meshViewer WIN32 meshViewer.cpp)
target_link_libraries(meshViewer ${LINK_LIB_LIST})

add_executable(tickCompanion WIN32 tickCompanion.cpp)
target_link_libraries(tickCompanion ${LINK_LIB_LIST})
