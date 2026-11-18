add_library(hci_ipc STATIC src/hci_ipc.c)
add_dependencies(hci_ipc zephyr_generated_headers)
target_link_libraries(hci_ipc PRIVATE zephyr_interface)
target_include_directories(hci_ipc INTERFACE include)
