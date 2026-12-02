set(DEMO_NAME set_avia_ip)
add_executable(${DEMO_NAME} set_avia_ip.cpp)

target_link_libraries(${DEMO_NAME}
        PRIVATE
        ${PROJECT_NAME}_static
        )
