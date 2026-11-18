add_library(lftpd STATIC
    lftpd_inet.c
    lftpd_path.c
    lftpd_string.c
    lftpd.c
)
add_dependencies(lftpd zephyr_generated_headers)
target_link_libraries(lftpd PRIVATE zephyr_interface kernel)
target_include_directories(lftpd PRIVATE private)
target_include_directories(lftpd PUBLIC include)
