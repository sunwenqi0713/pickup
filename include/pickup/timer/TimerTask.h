#pragma once

#include <memory>

#include "pickup/utils/platform.h"

namespace pickup {
namespace timer {

class PICKUP_API TimerTask {
 public:
  virtual ~TimerTask();
  virtual void run() = 0;
};

using TimerTaskPtr = std::shared_ptr<TimerTask>;

}  // namespace timer
}  // namespace pickup
