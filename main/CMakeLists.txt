idf_component_register(SRCS "main.cpp" "ndef.cpp"
    REQUIRES esp_common esp_driver_gpio esp_driver_usb_serial_jtag freertos abobija__rc522)
