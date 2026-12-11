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

BOOST_AUTO_TEST_CASE(compression_prefix) {
  // all byte values, including 0 and > 0x7f
  std::string prefix;
  for (int i = 0; i < 256; ++i) {
    prefix.push_back(static_cast<char>(i));
  }

  for (const std::string& compression_prefix : {std::string(), std::string("\x28\xb5\x2f\xfd", 4), prefix}) {
    const ValueStoreProperties properties(0, 1, 2, 3, "zstd_magicless", compression_prefix);
    BOOST_CHECK_EQUAL(compression_prefix, properties.GetCompressionPrefix());

    std::stringstream stream;
    properties.WriteAsJsonV2(stream);
    stream << "x";  // payload of size 1
    stream.seekg(0);

    const ValueStoreProperties read_properties = ValueStoreProperties::FromJson(stream);
    BOOST_CHECK_EQUAL(compression_prefix, read_properties.GetCompressionPrefix());
    BOOST_CHECK_EQUAL("zstd_magicless", read_properties.GetCompression());

    const std::string statistics = properties.GetStatistics();
    BOOST_CHECK_EQUAL(compression_prefix.empty(), statistics.find(COMPRESSION_PREFIX_PROPERTY) == std::string::npos);
  }

  const ValueStoreProperties magic(0, 1, 2, 3, "zstd_magicless", std::string("\x28\xb5\x2f\xfd", 4));
  BOOST_CHECK(magic.GetStatistics().find("\"__compression_prefix\":\"28b52ffd\"") != std::string::npos);

  // invalid hex or not a string
  for (const std::string& invalid :
       {std::string("\"abc\""), std::string("\"zz\""), std::string("1234"), std::string("[]"), std::string("null")}) {
    BOOST_CHECK_THROW(ReadProperties(R"({"size":"1","__compression_prefix":)" + invalid + "}"), std::invalid_argument);
  }
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
