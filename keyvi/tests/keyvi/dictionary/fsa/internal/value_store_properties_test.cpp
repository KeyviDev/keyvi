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

#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/value_store_properties.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

BOOST_AUTO_TEST_SUITE(ValueStorePropertiesTest)

BOOST_AUTO_TEST_CASE(property_tree_bwc) {}

BOOST_AUTO_TEST_CASE(compression_property) {
  auto read = [](const std::string& compression) {
    std::stringstream stream;
    const std::string json = R"({"size":"1","__compression":)" + compression + "}";
    const uint32_t size = htobe32(json.size());
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    stream.write(reinterpret_cast<const char*>(&size), sizeof(uint32_t));
    stream << json << "x";  // payload of size 1
    stream.seekg(0);
    return ValueStoreProperties::FromJson(stream);
  };

  BOOST_CHECK(read(R"("zlib")").GetStatistics().find(R"("__compression":"zlib")") != std::string::npos);

  // not a string: the file is corrupt
  for (const char* invalid : {"42", "[]", "{}", "null", "true"}) {
    BOOST_CHECK_THROW(read(invalid), std::invalid_argument);
  }
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
