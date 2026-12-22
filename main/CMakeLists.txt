if(EXISTS "$ENV{IDF_PATH}/components/esp_driver_spi/CMakeLists.txt")
    set(io_components esp_driver_spi esp_driver_gpio esp_driver_uart)
else()
    set(io_components driver)
endif()

idf_component_register(SRCS "main.c"
                            "tmc5160.c"
                            "tmc5160_autotune.c"
                            "tmc5160_gpio_probe.c"
                            "motor_ctrl.c"
                            "serial_console.c"
                       PRIV_REQUIRES ${io_components} esp_rom)
