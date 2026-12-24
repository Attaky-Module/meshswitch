set(boot_state "${CMAKE_CURRENT_LIST_DIR}/../../../components/boot_state")
idf_component_register(SRCS "bootloader_start.c" "${boot_state}/boot_state.c"
                       INCLUDE_DIRS "${boot_state}/include"
                       REQUIRES bootloader bootloader_support spi_flash)

idf_build_get_property(target IDF_TARGET)
target_linker_script(${COMPONENT_LIB} INTERFACE
    "${IDF_PATH}/components/bootloader/subproject/main/ld/${target}/bootloader.ld"
    "${IDF_PATH}/components/bootloader/subproject/main/ld/${target}/bootloader.rom.ld")
