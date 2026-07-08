# 公共协议头文件目录
# Guard 和 Alert 均通过依赖本目录获取 protocol.h

set(PUBLIC_HEADER "${PUBLIC_HEADER}" "${CMAKE_CURRENT_SOURCE_DIR}" PARENT_SCOPE)
