idf_component_register(
  SRCS "lcd_touch_bsp.cpp"
  REQUIRES i2c_bsp esp_driver_gpio
  INCLUDE_DIRS "./")
