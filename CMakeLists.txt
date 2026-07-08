# 公共协议（Guard 和 Alert 共享）
add_subdirectory_if_exist(common)

if(DEFINED CONFIG_SAMPLE_SUPPORT_SPARKALERT)
    add_subdirectory_if_exist(SparkAlert)
endif()

if(DEFINED CONFIG_SAMPLE_SUPPORT_SPARKGUARD)
    add_subdirectory_if_exist(SparkGuard)
endif()

set(SOURCES "${SOURCES}" PARENT_SCOPE)

if(DEFINED CONFIG_SAMPLE_SUPPORT_SPARKGUARD)
    # Guard 的 wifi.c 需要 paho MQTT 头文件
    set(PUBLIC_HEADER "${PUBLIC_HEADER}" "${CMAKE_SOURCE_DIR}/open_source/mqtt/paho.mqtt.c/src" PARENT_SCOPE)
else()
    set(PUBLIC_HEADER "${PUBLIC_HEADER}" PARENT_SCOPE)
endif()