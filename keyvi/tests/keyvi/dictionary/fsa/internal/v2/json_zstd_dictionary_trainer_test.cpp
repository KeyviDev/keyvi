/* * keyvi - A key value store.
 *
 * Copyright 2026 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include "keyvi/dictionary/fsa/internal/v2/json_zstd_dictionary_trainer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "msgpack.hpp"

#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/v2/json_value_encoder.h"
#include "keyvi/testing/temp_dictionary.h"

namespace keyvi::dictionary::fsa::internal::v2 {

namespace {

constexpr std::array<const char*, 6> COLORS = {"red", "blue", "black", "white", "green", "grey"};
constexpr std::array<const char*, 5> CATEGORIES = {"shoes", "boots", "jackets", "shirts", "bags"};

/** JSON values with some structure, like product data */
std::string ProductJson(const size_t i) {
  return R"({"name":"product )" + std::to_string(i * 7919 % 1000) + R"(","category":")" +
         CATEGORIES.at(i % CATEGORIES.size()) + R"(","color":")" + COLORS.at(i * 3 % COLORS.size()) + R"(","price":)" +
         std::to_string(i % 300) + ".5}";
}

std::string Train(const size_t count, const keyvi::util::parameters_t& params = {}) {
  JsonZstdDictionaryTrainer trainer(params);
  for (size_t i = 0; i < count; ++i) {
    trainer.Add(ProductJson(i));
  }
  return trainer.Train();
}

/** the size of the value store of a JSON_V2 dictionary with product values */
size_t ValueStoreSize(const std::string& compression, const std::string& compression_dictionary = {}) {
  std::vector<std::pair<std::string, std::string>> data;
  for (size_t i = 10000; i < 12000; ++i) {
    data.emplace_back("key" + std::to_string(i), ProductJson(i));
  }
  const testing::TempDictionary dictionary = testing::TempDictionary::makeTempDictionaryFromJson(
      &data, {{"value_store_version", "2"},
              {"memory_limit_mb", "10"},
              {COMPRESSION_KEY, compression},
              {COMPRESSION_DICTIONARY_KEY, compression_dictionary}});

  const Dictionary d(dictionary.GetFileName());
  for (const auto& [key, value] : data) {
    BOOST_CHECK_EQUAL(value, d[key]->GetValueAsString());
  }
  return DictionaryProperties::FromFile(dictionary.GetFileName()).GetValueStoreProperties().GetSize();
}

}  // namespace

BOOST_AUTO_TEST_SUITE(JsonZstdDictionaryTrainerTests)

BOOST_AUTO_TEST_CASE(TrainedDictionaryCompresses) {
  JsonZstdDictionaryTrainer trainer({}, 1000);
  for (size_t i = 0; i < 5000; ++i) {
    trainer.Add(ProductJson(i));
  }
  BOOST_CHECK_EQUAL(5000, trainer.GetNumberOfValues());
  BOOST_CHECK_EQUAL(1000, trainer.GetNumberOfSamples());

  // the dictionary is stored in the value store, it pays off for the values even including the dictionary
  BOOST_CHECK_LT(ValueStoreSize("zstd_dict", trainer.Train()), ValueStoreSize("zstd"));
}

BOOST_AUTO_TEST_CASE(Parameters) {
  // values are encoded like in the value store
  msgpack::sbuffer single;
  JsonValueEncoder({{SINGLE_PRECISION_FLOAT_KEY, "single"}}).Encode("1.5", &single);
  msgpack::sbuffer standard;
  JsonValueEncoder().Encode("1.5", &standard);
  BOOST_CHECK_EQUAL(5, single.size());
  BOOST_CHECK_EQUAL(9, standard.size());

  // the trainer encodes like the value store
  BOOST_CHECK(Train(2000, {{SINGLE_PRECISION_FLOAT_KEY, "single"}}) != Train(2000));

  // parameters that do not apply are ignored
  BOOST_CHECK(Train(2000, {{"value_store_version", "2"}, {COMPRESSION_KEY, "zstd_dict"}, {"memory_limit_mb", "10"}}) ==
              Train(2000));
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal::v2
