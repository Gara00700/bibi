idf_component_register(
  SRCS "user_app.cpp" "speaker_test.cpp" "photo_sync.cpp" "photo_reactions.cpp" "bibi_wifi.cpp" "pixel_dog.cpp" "haptics.cpp"
       "bibi_server.cpp" "bibi_ota.cpp"
       "bibi_font_16.c" "bibi_font_20.c" "bibi_font_26.c"
  PRIV_REQUIRES main lvgl_port_bsp i2c_bsp driver esp_codec_dev esp_driver_i2s
  REQUIRES lcd_touch_bsp esp_driver_gpio esp_driver_ledc esp_timer esp_adc nvs_flash esp_wifi esp_event esp_netif esp_http_client esp_http_server esp_https_ota app_update mbedtls bt
  INCLUDE_DIRS "./")

target_compile_options(${COMPONENT_LIB} PRIVATE
  -Wno-error=missing-field-initializers
  -Wno-error=stringop-truncation)

if(NOT "$ENV{BIBI_DEVICE_KEY}" MATCHES "^[0-9a-fA-F]+$")
  message(FATAL_ERROR "Set BIBI_DEVICE_KEY in the build environment")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE "BIBI_DEVICE_API_KEY=\"$ENV{BIBI_DEVICE_KEY}\"")

# Optional overrides for another keychain or server. Defaults live in bibi_server.h.
if(DEFINED ENV{BIBI_DEVICE_CODE})
  if(NOT "$ENV{BIBI_DEVICE_CODE}" MATCHES "^BIBI-[A-Z0-9]+$")
    message(FATAL_ERROR "BIBI_DEVICE_CODE must look like BIBI-7K2P9")
  endif()
  target_compile_definitions(${COMPONENT_LIB} PRIVATE "BIBI_DEVICE_CODE=\"$ENV{BIBI_DEVICE_CODE}\"")
endif()
if(DEFINED ENV{BIBI_SERVER_ORIGIN})
  if(NOT "$ENV{BIBI_SERVER_ORIGIN}" MATCHES "^https://[A-Za-z0-9.-]+$")
    message(FATAL_ERROR "BIBI_SERVER_ORIGIN must be https://host without a trailing slash")
  endif()
  target_compile_definitions(${COMPONENT_LIB} PRIVATE "BIBI_SERVER_ORIGIN=\"$ENV{BIBI_SERVER_ORIGIN}\"")
endif()
