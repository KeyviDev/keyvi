/* keyvi - A key value store.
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

#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/dictionary_merger.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/dictionary_types.h"
#include "keyvi/dictionary/fsa/internal/json_dictionary_compiler_version_wrapper.h"
#include "keyvi/dictionary/fsa/internal/json_dictionary_merger_version_wrapper.h"
#include "keyvi/dictionary/fsa/internal/secondary_key_json_dictionary_compiler_version_wrapper.h"
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/dictionary/secondary_key_dictionary.h"
#include "keyvi/testing/temp_dictionary.h"
#include "keyvi/testing/temp_path.h"
#include "keyvi/util/configuration.h"

namespace keyvi::dictionary {

using fsa::internal::DEFAULT_JSON_FORMAT;
using fsa::internal::value_store_t;

namespace {

testing::TempDictionary Compile(const keyvi::util::parameters_t& params,
                                std::vector<std::pair<std::string, std::string>> data) {
  return testing::TempDictionary::makeTempDictionaryFromJson(&data, params);
}

value_store_t ValueStoreType(const std::string& filename) {
  return DictionaryProperties::FromFile(filename).GetValueStoreType();
}

// the concrete implementations have the API of the wrappers, the aliases can be switched to them
static_assert(JsonDictionaryCompiler_V1::GetValueStoreType() == value_store_t::JSON);
static_assert(JsonDictionaryCompiler_V2::GetValueStoreType() == value_store_t::JSON_V2);
static_assert(SecondaryKeyJsonDictionaryCompiler_V1::GetValueStoreType() == value_store_t::JSON);
static_assert(SecondaryKeyJsonDictionaryCompiler_V2::GetValueStoreType() == value_store_t::JSON_V2);
static_assert(JsonDictionaryIndexCompiler_V1::GetValueStoreType() == value_store_t::JSON);
static_assert(JsonDictionaryIndexCompiler_V2::GetValueStoreType() == value_store_t::JSON_V2);
static_assert(JsonDictionaryMerger_V1::GetValueStoreType() == value_store_t::JSON);
static_assert(JsonDictionaryMerger_V2::GetValueStoreType() == value_store_t::JSON_V2);
// no runtime choice for the index compiler, the format is given by the type
static_assert(JsonDictionaryIndexCompiler::GetValueStoreType() == value_store_t::JSON);

}  // namespace

BOOST_AUTO_TEST_SUITE(JsonDictionaryCompilerTests)

BOOST_AUTO_TEST_CASE(CompilerFormat) {
  for (const auto& [params, expected_type] : std::vector<std::pair<keyvi::util::parameters_t, value_store_t>>{
           {{}, value_store_t::JSON},
           {{{"value_store_version", "1"}}, value_store_t::JSON},
           {{{"value_store_version", "2"}}, value_store_t::JSON_V2},
           {{{"value_store_version", "2"}, {"compression", "zstd"}}, value_store_t::JSON_V2}}) {
    const JsonDictionaryCompiler compiler(params);
    BOOST_CHECK(compiler.GetValueStoreType() == expected_type);

    const testing::TempDictionary dictionary = Compile(params, {{"a", R"({"x":1})"}, {"b", "[1,2]"}});
    BOOST_CHECK(ValueStoreType(dictionary.GetFileName()) == expected_type);
    const Dictionary d(dictionary.GetFsa());
    BOOST_CHECK_EQUAL(R"({"x":1})", d["a"]->GetValueAsString());
    BOOST_CHECK_EQUAL("[1,2]", d["b"]->GetValueAsString());
  }
}

BOOST_AUTO_TEST_CASE(CompilerWriteToStream) {
  for (const auto& [version, expected_type] :
       std::vector<std::pair<std::string, value_store_t>>{{"1", value_store_t::JSON}, {"2", value_store_t::JSON_V2}}) {
    JsonDictionaryCompiler compiler({{"value_store_version", version}});
    compiler.Add("a", R"({"x":1})");
    compiler.Compile();
    const std::string filename = testing::UniqueTempPath();
    {
      std::ofstream out(filename, std::ios::binary);
      compiler.Write(out);
    }

    BOOST_CHECK(ValueStoreType(filename) == expected_type);
    {
      const Dictionary d(filename);
      BOOST_CHECK_EQUAL(R"({"x":1})", d["a"]->GetValueAsString());
    }
    std::filesystem::remove(filename);
  }
}

BOOST_AUTO_TEST_CASE(CompilerUnknownFormat) {
  BOOST_CHECK_EXCEPTION(
      JsonDictionaryCompiler({{"value_store_version", "3"}}), std::invalid_argument,
      [](const std::invalid_argument& e) { return std::string(e.what()) == "unknown value_store_version: 3"; });
  BOOST_CHECK_THROW(SecondaryKeyJsonDictionaryCompiler({"user_id"}, {{"value_store_version", "3"}}),
                    std::invalid_argument);
}

namespace {

template <typename IndexCompiler>
void CheckIndexCompiler(const value_store_t expected_type) {
  IndexCompiler compiler;
  compiler.Add("a", "1");
  compiler.Add("b", "2");
  compiler.Add("a", "3");
  compiler.Delete("b");
  compiler.Compile();
  const std::string filename = testing::UniqueTempPath();
  compiler.WriteToFile(filename);

  BOOST_CHECK(ValueStoreType(filename) == expected_type);
  {
    const Dictionary d(filename);
    BOOST_CHECK_EQUAL("3", d["a"]->GetValueAsString());
    BOOST_CHECK(!d.Contains("b"));
  }
  std::filesystem::remove(filename);
}

}  // namespace

BOOST_AUTO_TEST_CASE(IndexCompilerFormat) {
  CheckIndexCompiler<JsonDictionaryIndexCompiler_V1>(value_store_t::JSON);
  CheckIndexCompiler<JsonDictionaryIndexCompiler_V2>(value_store_t::JSON_V2);
}

BOOST_AUTO_TEST_CASE(SecondaryKeyCompilerFormat) {
  for (const auto& [version, expected_type] :
       std::vector<std::pair<std::string, value_store_t>>{{"1", value_store_t::JSON}, {"2", value_store_t::JSON_V2}}) {
    SecondaryKeyJsonDictionaryCompiler compiler({"user_id"}, {{"value_store_version", version}});
    BOOST_CHECK(compiler.GetValueStoreType() == expected_type);
    compiler.Add("key", {{"user_id", "1"}}, R"({"a":2})");
    compiler.Add("key", {{"user_id", "2"}}, R"({"a":3})");
    compiler.SetManifest("manifest");
    compiler.Compile();
    const std::string filename = testing::UniqueTempPath();
    compiler.WriteToFile(filename);

    BOOST_CHECK(ValueStoreType(filename) == expected_type);
    {
      const SecondaryKeyDictionary d(filename);
      BOOST_CHECK_EQUAL(R"({"a":2})", d.GetFirst("key", {{"user_id", "1"}})->GetValueAsString());
      BOOST_CHECK_EQUAL(R"({"a":3})", d.GetFirst("key", {{"user_id", "2"}})->GetValueAsString());
    }
    std::filesystem::remove(filename);
  }
}

BOOST_AUTO_TEST_CASE(MergerFormatFromInputs) {
  for (const auto& [version, expected_type] :
       std::vector<std::pair<std::string, value_store_t>>{{"1", value_store_t::JSON}, {"2", value_store_t::JSON_V2}}) {
    const keyvi::util::parameters_t params = {{"value_store_version", version}};
    const testing::TempDictionary input_1 = Compile(params, {{"a", "1"}, {"b", "2"}});
    const testing::TempDictionary input_2 = Compile(params, {{"b", "3"}, {"c", "4"}});

    // value_store_version does not apply to the merger, it is ignored
    JsonDictionaryMerger merger({{"value_store_version", version == "1" ? "2" : "1"}});
    BOOST_CHECK(merger.GetValueStoreType() == DEFAULT_JSON_FORMAT);
    // the manifest can be set before the format is known
    merger.SetManifest("manifest");
    merger.Add(input_1.GetFileName());
    BOOST_CHECK(merger.GetValueStoreType() == expected_type);
    merger.Add(input_2.GetFileName());
    const std::string merged = testing::UniqueTempPath();
    merger.Merge(merged);

    BOOST_CHECK(ValueStoreType(merged) == expected_type);
    BOOST_CHECK_EQUAL("manifest", DictionaryProperties::FromFile(merged).GetManifest());
    {
      const Dictionary d(merged);
      BOOST_CHECK_EQUAL("1", d["a"]->GetValueAsString());
      BOOST_CHECK_EQUAL("3", d["b"]->GetValueAsString());
      BOOST_CHECK_EQUAL("4", d["c"]->GetValueAsString());
    }
    std::filesystem::remove(merged);
  }
}

BOOST_AUTO_TEST_CASE(MergerManifestAfterAdd) {
  for (const std::string version : {"1", "2"}) {
    const testing::TempDictionary input = Compile({{"value_store_version", version}}, {{"a", "1"}});

    JsonDictionaryMerger merger;
    merger.Add(input.GetFileName());
    merger.SetManifest("manifest");
    const std::string merged = testing::UniqueTempPath();
    merger.Merge(merged);

    BOOST_CHECK_EQUAL("manifest", DictionaryProperties::FromFile(merged).GetManifest());
    std::filesystem::remove(merged);
  }
}

BOOST_AUTO_TEST_CASE(MergerMixedFormats) {
  const testing::TempDictionary json = Compile({}, {{"a", "1"}});
  const testing::TempDictionary json2 = Compile({{"value_store_version", "2"}}, {{"b", "2"}});

  JsonDictionaryMerger merger;
  merger.Add(json.GetFileName());
  BOOST_CHECK_THROW(merger.Add(json2.GetFileName()), std::invalid_argument);
  merger.Merge();
  BOOST_CHECK_EQUAL(1, merger.GetStats().number_of_keys_);
}

BOOST_AUTO_TEST_CASE(MergerNotJson) {
  std::vector<std::pair<std::string, std::string>> input = {{"a", "b"}};
  const testing::TempDictionary strings(&input);

  JsonDictionaryMerger merger;
  BOOST_CHECK_THROW(merger.Add(strings.GetFileName()), std::invalid_argument);
  BOOST_CHECK(merger.GetValueStoreType() == DEFAULT_JSON_FORMAT);
}

BOOST_AUTO_TEST_CASE(MergerFailedAddDoesNotSetFormat) {
  const testing::TempDictionary json = Compile({}, {{"a", "1"}});
  const testing::TempDictionary json2 = Compile({{"value_store_version", "2"}, {"compression", "zstd"}}, {{"b", "2"}});

  // a JSON_V2 file with a valid header, but an unknown compression: loading it fails
  std::string data;
  {
    std::ifstream in(json2.GetFileName(), std::ios::binary);
    data.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  const size_t position = data.find(R"("zstd")");
  BOOST_REQUIRE(position != std::string::npos);
  data.replace(position, 6, R"("zstx")");
  const std::string broken = testing::UniqueTempPath();
  {
    std::ofstream out(broken, std::ios::binary);
    out << data;
  }

  JsonDictionaryMerger merger;
  BOOST_CHECK_THROW(merger.Add(broken), std::exception);
  BOOST_CHECK(merger.GetValueStoreType() == DEFAULT_JSON_FORMAT);

  // the format is determined by the first input that was added successfully
  merger.Add(json.GetFileName());
  BOOST_CHECK(merger.GetValueStoreType() == value_store_t::JSON);
  const std::string merged = testing::UniqueTempPath();
  merger.Merge(merged);
  BOOST_CHECK(ValueStoreType(merged) == value_store_t::JSON);
  std::filesystem::remove(broken);
  std::filesystem::remove(merged);
}

BOOST_AUTO_TEST_CASE(MergerNoInputs) {
  JsonDictionaryMerger merger;
  BOOST_CHECK_THROW(merger.WriteToFile(testing::UniqueTempPath()), merger_exception);
  BOOST_CHECK_EQUAL(0, merger.GetStats().number_of_keys_);

  const std::string merged = testing::UniqueTempPath();
  merger.Merge(merged);
  BOOST_CHECK(merger.GetValueStoreType() == DEFAULT_JSON_FORMAT);
  BOOST_CHECK_EQUAL(0, DictionaryProperties::FromFile(merged).GetNumberOfKeys());
  std::filesystem::remove(merged);
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary
