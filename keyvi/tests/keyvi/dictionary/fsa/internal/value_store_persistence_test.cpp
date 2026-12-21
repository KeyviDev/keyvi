/* * keyvi - A key value store.
 *
 * Copyright 2025 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include "keyvi/dictionary/fsa/internal/value_store_persistence.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <boost/filesystem/operations.hpp>
#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/memory_map_manager.h"
#include "keyvi/testing/temp_path.h"
#include "keyvi/util/vint.h"

namespace keyvi::dictionary::fsa::internal {

namespace {

template <bool FLAGGED>
BasicRawPointerForCompare<MemoryMapManager, int32_t, FLAGGED> MakeCompare(const std::string& value, const size_t size,
                                                                          const bool flag,
                                                                          MemoryMapManager* persistence) {
  if constexpr (FLAGGED) {
    return {value.data(), size, flag, persistence};
  } else {
    return {value.data(), size, persistence};
  }
}

template <bool FLAGGED>
void CheckCompare() {
  const boost::filesystem::path path(testing::UniqueTempPath());
  boost::filesystem::create_directory(path);
  {
    // small chunks, so values and length prefixes cross chunk boundaries
    MemoryMapManager persistence(1024, path, "compare test");
    const std::vector<bool> flags = FLAGGED ? std::vector<bool>{false, true} : std::vector<bool>{false};

    // a short value, a value with a 2 byte length prefix and a value longer than the length kept in RawPointer
    for (const size_t size : {size_t{10}, size_t{100}, size_t{70000}}) {
      const std::string value(size, 'a');
      const std::string other_value = std::string(size - 1, 'a') + 'b';

      for (const bool stored_flag : flags) {
        const uint64_t offset = persistence.GetSize();
        std::string length_prefix;
        if constexpr (FLAGGED) {
          keyvi::util::encodeFlaggedVarInt(size, stored_flag, &length_prefix);
        } else {
          keyvi::util::encodeVarInt(size, &length_prefix);
        }
        persistence.Append(length_prefix.data(), length_prefix.size());
        persistence.Append(value.data(), value.size());

        for (const bool flag : flags) {
          const auto same = MakeCompare<FLAGGED>(value, size, flag, &persistence);
          BOOST_CHECK_EQUAL(flag == stored_flag, same == RawPointer<>(offset, same.GetHashcode(), size));

          // same hashcode (collision), but different bytes or a different length
          const auto other = MakeCompare<FLAGGED>(other_value, size, flag, &persistence);
          BOOST_CHECK(!(other == RawPointer<>(offset, other.GetHashcode(), size)));
          const auto shorter = MakeCompare<FLAGGED>(value, size - 1, flag, &persistence);
          BOOST_CHECK(!(shorter == RawPointer<>(offset, shorter.GetHashcode(), size)));
          // much shorter: for the long value the stored length is unknown and the new value is shorter than that
          const auto half = MakeCompare<FLAGGED>(value, size / 2, flag, &persistence);
          BOOST_CHECK(!(half == RawPointer<>(offset, half.GetHashcode(), size)));
        }
      }
    }
  }
  boost::filesystem::remove_all(path);
}

}  // namespace

BOOST_AUTO_TEST_SUITE(ValueStorePersistenceTests)

BOOST_AUTO_TEST_CASE(Compare) {
  CheckCompare<false>();
}

BOOST_AUTO_TEST_CASE(FlaggedCompare) {
  CheckCompare<true>();
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal
