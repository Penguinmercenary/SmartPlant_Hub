# 注意：这里**不写** REQUIRES esp32-camera。
# 官方 README 的用法是：在 idf_component.yml 里声明依赖
# （idf.py add-dependency "espressif/esp32-camera" 等价于我们手写的
#   components/cam/idf_component.yml），组件管理器会自动把依赖加成
# 本组件的 requirement，然后代码里直接 #include "esp_camera.h"。
idf_component_register(
    SRCS "cam.c"
    INCLUDE_DIRS "include"
)
