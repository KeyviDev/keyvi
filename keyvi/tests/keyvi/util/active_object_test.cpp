//
// keyvi - A key value store.
//
// Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//

/*
 * active_object_test.cpp
 *
 *  Created on: Dec 21, 2017
 *      Author: hendrik
 */

#include <atomic>
#include <chrono>  //NOLINT
#include <sstream>
#include <thread>  //NOLINT

#include <boost/test/unit_test.hpp>

#include "keyvi/util/active_object.h"

namespace keyvi {
namespace util {

BOOST_AUTO_TEST_SUITE(ActiveObjectTests)

// The number of calls in a fixed time window depends on the scheduler and the timer resolution (~15.6ms on windows),
// therefore wait for a number of calls and check that they did not happen too early.
constexpr size_t kExpectedCalls = 5;
constexpr std::chrono::seconds kTimeout(10);

BOOST_AUTO_TEST_CASE(scheduledtasktimingemptyqueue) {
  const std::chrono::milliseconds interval(20);
  std::ostringstream string_stream;
  std::atomic<size_t> calls{0};
  size_t calls_before_shutdown = 0;

  const auto start_time = std::chrono::steady_clock::now();
  {
    const ActiveObject<std::ostringstream> wrapped_stream(&string_stream, [&calls] { ++calls; }, interval);
    while (calls < kExpectedCalls && std::chrono::steady_clock::now() - start_time < kTimeout) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    calls_before_shutdown = calls;
    const auto elapsed = std::chrono::steady_clock::now() - start_time;

    BOOST_CHECK_GE(calls_before_shutdown, kExpectedCalls);
    BOOST_CHECK(elapsed >= calls_before_shutdown * interval);
  }

  // the task runs a last time on shutdown
  BOOST_CHECK_GT(calls.load(), calls_before_shutdown);
}

BOOST_AUTO_TEST_CASE(scheduledtasktimingfullqueue) {
  const std::chrono::milliseconds interval(8);
  size_t executed = 0;
  size_t enqueued = 0;
  std::atomic<size_t> calls{0};
  size_t calls_before_shutdown = 0;

  const auto start_time = std::chrono::steady_clock::now();
  {
    ActiveObject<size_t> wrapped_counter(&executed, [&calls] { ++calls; }, interval);
    while (calls < kExpectedCalls && std::chrono::steady_clock::now() - start_time < kTimeout) {
      // keep the queue filled, but bounded
      if (wrapped_counter.Size() < 1000) {
        wrapped_counter([](size_t& counter) { ++counter; });
        ++enqueued;
      } else {
        std::this_thread::yield();
      }
    }
    calls_before_shutdown = calls;
    const auto elapsed = std::chrono::steady_clock::now() - start_time;

    BOOST_CHECK_GE(calls_before_shutdown, kExpectedCalls);
    BOOST_CHECK(elapsed >= calls_before_shutdown * interval);
  }

  // the task runs a last time on shutdown, after all items have been executed
  BOOST_CHECK_GT(calls.load(), calls_before_shutdown);
  BOOST_CHECK_EQUAL(executed, enqueued);
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace util */
} /* namespace keyvi */
