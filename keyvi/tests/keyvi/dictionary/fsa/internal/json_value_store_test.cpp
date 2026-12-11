/** keyvi - A key value store.
 *
 * Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * json_value_store_test.cpp
 *
 *  Created on: Nov 5, 2014
 *      Author: hendrik
 */

// tests for both JSON value store versions, see v2/json_value_store_test.cpp for tests of v2 only

#include <cstdint>
#include <filesystem>
#include <string>
#include <type_traits>

#include <boost/mpl/list.hpp>
#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/v1/json_value_store.h"
#include "keyvi/dictionary/fsa/internal/v2/json_value_store.h"
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/testing/value_store_file.h"
#include "keyvi/util/configuration.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

namespace {

using json_value_store_types = boost::mpl::list<std::integral_constant<value_store_t, value_store_t::JSON>,
                                                std::integral_constant<value_store_t, value_store_t::JSON_V2>>;

template <typename T>
using writer_t = typename ValueStoreComponents<T::value>::value_store_writer_t;

template <typename T>
using reader_t = typename ValueStoreComponents<T::value>::value_store_reader_t;

std::string LargeValue(const size_t size) {
  return "{\"" + std::string(size, 'a') + "\":42}";
}

}  // namespace

// The name of the suite must be a different name to your class
BOOST_AUTO_TEST_SUITE(JsonValueTest)

BOOST_AUTO_TEST_CASE_TEMPLATE(minimization, T, json_value_store_types) {
  writer_t<T> strings(testing::ValueStoreParams());
  bool no_minimization = false;
  const uint64_t v = strings.AddValue(R"({"mytestvalue":25, "mytestvalue2":23})", &no_minimization);
  BOOST_CHECK_EQUAL(v, 0);
  const uint64_t w = strings.AddValue("othervalue", &no_minimization);
  const uint64_t x = strings.AddValue(R"({"mytestvalue3":55, "mytestvalue4":773})", &no_minimization);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, strings.AddValue(R"({"mytestvalue": 25, "mytestvalue2": 23})", &no_minimization));
  BOOST_CHECK_EQUAL(x, strings.AddValue(R"({"mytestvalue3":55, "mytestvalue4":773})", &no_minimization));
  BOOST_CHECK_EQUAL(w, strings.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(minimization_largevalues, T, json_value_store_types) {
  writer_t<T> values(testing::ValueStoreParams());
  bool no_minimization = false;
  // create a value that is longer than a ushort can store
  const std::string value = LargeValue(70000);

  const uint64_t v = values.AddValue(value, &no_minimization);
  BOOST_CHECK_EQUAL(v, 0);
  const uint64_t w = values.AddValue("othervalue", &no_minimization);
  BOOST_CHECK(v != w);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, values.AddValue(value, &no_minimization));
  BOOST_CHECK_EQUAL(w, values.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(minimization_largevalue_small_memory, T, json_value_store_types) {
  // combination of small value store and large values, spawning more than 1 chunk
  writer_t<T> values(keyvi::util::parameters_t{{TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()},
                                               {"memory_limit", "500000"}});
  bool no_minimization = false;
  // create a value that almost fills the 1st chunk
  std::string padding_value = "{\"";
  padding_value += std::string(49990, 'a');
  padding_value += "\":33}";
  values.AddValue(padding_value, &no_minimization);

  std::string value = "{\"";
  value += std::string(60000, 'a');
  value += "\":42, ";
  value += std::string(30000, 'b');
  value += "\":99,";
  value += std::string(4000, 'c');
  value += "\":12}";

  const uint64_t v = values.AddValue(value, &no_minimization);
  // v2 stores 1 byte less, as there is no compression code prefix
  BOOST_CHECK_EQUAL(v, T::value == value_store_t::JSON ? 49999 : 49998);
  const uint64_t w = values.AddValue("othervalue", &no_minimization);
  BOOST_CHECK(v != w);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, values.AddValue(value, &no_minimization));
  BOOST_CHECK_EQUAL(w, values.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE_TEMPLATE(minimization2, T, json_value_store_types) {
  writer_t<T> strings(testing::ValueStoreParams());
  bool no_minimization = false;

  const uint64_t v = strings.AddValue(
      R"({"f": 5571575, "df": 1362790, "uqf": 2129086, "tf1df": 99838, "tf2df": 274586, "tf3df": 481278, )"
      R"("tf5df": 811157})",
      &no_minimization);
  const uint64_t w = strings.AddValue(R"({"f": 3, "df": 1, "uqf": 1, "tf1df": 0, "tf2df": 0, "tf3df": 0, "tf5df": 0})",
                                      &no_minimization);
  BOOST_CHECK(v != w);
}

BOOST_AUTO_TEST_CASE_TEMPLATE(persistence, T, json_value_store_types) {
  writer_t<T> json_value_store(testing::ValueStoreParams());
  bool no_minimization = false;
  const std::string value = LargeValue(60000);

  const uint64_t v = json_value_store.AddValue(value, &no_minimization);
  const uint64_t w = json_value_store.AddValue(R"({"mytestvalue2":23})", &no_minimization);

  auto file = testing::ValueStoreFile<reader_t<T>>::Write(&json_value_store);
  const auto reader = file.OpenReader();

  BOOST_CHECK_EQUAL(value, reader->GetValueAsString(v));
  BOOST_CHECK_EQUAL(R"({"mytestvalue2":23})", reader->GetValueAsString(w));
  BOOST_CHECK(reader->GetValueStoreType() == T::value);
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
