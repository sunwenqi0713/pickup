#pragma once

#include <cmath>

#include "pickup/utils/platform.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace pickup {
namespace math {

/**
 * @brief 角度相关的工具函数
 *
 * 角度与弧度的转换关系如下：
 * - radians = degrees × π / 180
 * - degrees = radians × 180 / π
 */

/**
 * @brief 将角度从度数转换为弧度
 * @param degrees 输入的角度值（度数）
 * @return 对应的弧度值
 */
PICKUP_API double fromDegrees(double degrees);

/**
 * @brief 将弧度转换为角度（度数）
 * @param radians 输入的弧度值
 * @return 对应的角度值（度数）
 */
PICKUP_API double toDegrees(double radians);

/**
 * @brief 将角度归一化到[0, 2π)区间
 * @param angle 输入的角度值（弧度）
 * @return 归一化后的角度值（弧度），范围[0, 2π)
 *
 * @details 该函数通过取模运算将输入角度映射到0到2π范围内，
 *          例如：3π 将被归一化为π
 */
PICKUP_API double normalizeAnglePositive(double angle);

/**
 * @brief 将角度归一化到[-π, π)区间
 * @param angle 输入的角度值（弧度）
 * @return 归一化后的角度值（弧度），范围[-π, π)
 *
 * @details 该函数先将角度归一化到[0, 2π)范围，再通过相位平移
 *          将其转换到[-π, π)范围。例如：3π/2 将被转换为-π/2
 */
PICKUP_API double normalizeAngle(double angle);

}  // namespace math
}  // namespace pickup