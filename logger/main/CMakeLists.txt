idf_component_register(SRCS "main.c" "logfile.c" "sensors.c" "web.c" "tesla.c" "canbus.c" "health.c" "form.c" "ha.c" "settings.c" "settings_form.c" "homenet.c" "ota.c" "trips.c" "tripstore.c" "password.c" "writer.c"
                       INCLUDE_DIRS "."
                       PRIV_REQUIRES driver esp_timer esp_ringbuf fatfs sdmmc
                                     esp_wifi esp_netif esp_event esp_http_server nvs_flash mqtt lwip
                                     app_update esp_https_ota esp_http_client mbedtls bootloader_support spi_flash
                                     esp_app_format esp_driver_tsens esp_driver_usb_serial_jtag)

# the page is embedded gzipped and served that way
idf_build_get_property(python PYTHON)
set(page_gz ${CMAKE_CURRENT_BINARY_DIR}/page.html.gz)
add_custom_command(OUTPUT ${page_gz}
    COMMAND ${python} -c "import gzip,sys; open(sys.argv[2],'wb').write(gzip.compress(open(sys.argv[1],'rb').read(),9,mtime=0))"
            ${COMPONENT_DIR}/page.html ${page_gz}
    DEPENDS ${COMPONENT_DIR}/page.html VERBATIM)
add_custom_target(page_gz DEPENDS ${page_gz})
target_add_binary_data(${COMPONENT_LIB} ${page_gz} BINARY DEPENDS page_gz)

# test builds only: take updates from another address, e.g. -DOTA_URL=http://host:8000/joulelog.bin
if(OTA_URL)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE OTA_URL="${OTA_URL}")
endif()

# bench test builds: idf.py -DBENCH=1 or -DSLEEPTEST=1
if(BENCH)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE BENCH=1)
endif()
if(FAULT STREQUAL "crash")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FAULT_CRASH=1)
elseif(FAULT STREQUAL "hang")
    target_compile_definitions(${COMPONENT_LIB} PRIVATE FAULT_HANG=1)
endif()
if(SLEEPTEST)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE SLEEPTEST=1)
endif()
