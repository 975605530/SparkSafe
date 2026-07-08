add_subdirectory_if_exist(app)
add_subdirectory_if_exist(drivers)
add_subdirectory_if_exist(services)

set(SOURCES "${SOURCES}" PARENT_SCOPE)
set(PUBLIC_HEADER "${PUBLIC_HEADER}" PARENT_SCOPE)