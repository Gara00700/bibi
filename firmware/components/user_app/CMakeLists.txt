idf_component_register(
  SRCS "user_app.cpp" "photo_sync.cpp" "photo_reactions.cpp" "bibi_wifi.cpp" "pet.cpp" "tama.cpp" "genes.cpp" "album.cpp" "shop.cpp" "family.cpp" "pet_link.cpp" "icons.cpp" "room.cpp" "catch_game.cpp" "minigames.cpp" "together.cpp" "power_fx.cpp" "update_fx.cpp" "near.cpp" "goals.cpp" "pet_art.c" "reaction_art.c" "haptics.cpp"
       "bibi_server.cpp" "bibi_ota.cpp" "ui.cpp"
       "home_art.c" "home_gfx.cpp" "home_actor.cpp" "home_life.cpp" "home_scene.cpp" "home_prologue.cpp" "home_view.cpp" "home_gift.cpp"
       "bibi_font_16.c" "bibi_font_20.c" "bibi_font_26.c"
  PRIV_REQUIRES main lvgl_port_bsp i2c_bsp driver esp_driver_usb_serial_jtag
  REQUIRES lcd_touch_bsp esp_driver_gpio esp_driver_ledc esp_timer esp_adc nvs_flash esp_wifi esp_event esp_netif esp_http_client esp_http_server esp_https_ota app_update esp_hw_support mbedtls bt
  INCLUDE_DIRS "./")

target_compile_options(${COMPONENT_LIB} PRIVATE
  -Wno-error=missing-field-initializers
  -Wno-error=stringop-truncation)

# Optional override of the server address. The default lives in bibi_server.h.
if(DEFINED ENV{BIBI_SERVER_ORIGIN})
  if(NOT "$ENV{BIBI_SERVER_ORIGIN}" MATCHES "^https://[A-Za-z0-9.-]+$")
    message(FATAL_ERROR "BIBI_SERVER_ORIGIN must be https://host without a trailing slash")
  endif()
  target_compile_definitions(${COMPONENT_LIB} PRIVATE "BIBI_SERVER_ORIGIN=\"$ENV{BIBI_SERVER_ORIGIN}\"")
endif()
