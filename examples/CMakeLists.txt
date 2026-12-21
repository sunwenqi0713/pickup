# ============================================================
# Examples
# ============================================================

# 示例统一通过导入目标 linkage 获取头文件目录、C++20 要求与 UTF-8 选项，
# 不再直接引用 CMAKE_SOURCE_DIR/include
function(add_pickup_example name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE ${PROJECT_NAME}::${PROJECT_NAME})
endfunction()

add_pickup_example(FactoryDemo)
add_pickup_example(StopWatchDemo)
add_pickup_example(unusedDemo)
add_pickup_example(DateTimeDemo)
