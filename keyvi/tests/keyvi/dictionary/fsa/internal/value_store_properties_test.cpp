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

#include <array>
#include <bit>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/value_store_properties.h"
#include "keyvi/dictionary/util/endian.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

namespace {

/** reads value store properties from the given json, followed by a payload of size 1 */
ValueStoreProperties ReadProperties(const std::string& json) {
  std::stringstream stream;
  const uint32_t size = htobe32(json.size());
  const auto size_bytes = std::bit_cast<std::array<char, sizeof(size)>>(size);
  stream.write(size_bytes.data(), size_bytes.size());
  stream << json << "x";
  stream.seekg(0);
  return ValueStoreProperties::FromJson(stream);
}

}  // namespace

BOOST_AUTO_TEST_SUITE(ValueStorePropertiesTest)

BOOST_AUTO_TEST_CASE(property_tree_bwc) {}

BOOST_AUTO_TEST_CASE(compression_property) {
  auto read = [](const std::string& compression) {
    return ReadProperties(R"({"size":"1","__compression":)" + compression + "}");
  };

  BOOST_CHECK(read(R"("zlib")").GetStatistics().find(R"("__compression":"zlib")") != std::string::npos);

  // not a string: the file is corrupt
  for (const char* invalid : {"42", "[]", "{}", "null", "true"}) {
    BOOST_CHECK_THROW(read(invalid), std::invalid_argument);
  }
}

BOOST_AUTO_TEST_CASE(specialized_value_store_properties) {
  for (const std::string& specialized : {std::string(), std::string(R"({"a":"1","b":"\u0000"})")}) {
    const ValueStoreProperties properties(0, 1, 2, 3, "zstd", specialized);
    BOOST_CHECK_EQUAL(specialized, properties.GetSpecializedValueStoreProperties());

    std::stringstream stream;
    properties.WriteAsJsonV2(stream);
    stream << "x";  // payload of size 1
    stream.seekg(0);

    const ValueStoreProperties read_properties = ValueStoreProperties::FromJson(stream);
    BOOST_CHECK_EQUAL(specialized, read_properties.GetSpecializedValueStoreProperties());
    BOOST_CHECK_EQUAL("zstd", read_properties.GetCompression());

    // not part of the statistics
    BOOST_CHECK(properties.GetStatistics().find(SPECIALIZED_VALUE_STORE_PROPERTY) == std::string::npos);
  }

  // not a string: the file is corrupt
  for (const char* invalid : {"42", "[]", "{}", "null", "true"}) {
    BOOST_CHECK_THROW(
        ReadProperties(std::string(R"({"size":"1","specialized_value_store_properties":)") + invalid + "}"),
        std::invalid_argument);
  }
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
