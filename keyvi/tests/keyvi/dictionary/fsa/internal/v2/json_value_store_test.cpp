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
 * v2/json_value_store_test.cpp
 *
 *  Created on: Nov 5, 2014
 *      Author: hendrik
 */

#include "keyvi/dictionary/fsa/internal/v2/json_value_store.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/interprocess/file_mapping.hpp>
#include <boost/test/unit_test.hpp>

#include "keyvi/compression/compression_selector.h"
#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/dictionary_compiler.h"
#include "keyvi/dictionary/dictionary_merger.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/value_store_properties.h"
#include "keyvi/util/configuration.h"
#include "keyvi/util/json_value.h"

namespace keyvi::dictionary::fsa::internal::v2 {

using Json2DictionaryCompiler = DictionaryCompiler<value_store_t::JSON_V2>;
using Json2DictionaryMerger = DictionaryMerger<value_store_t::JSON_V2>;

// The name of the suite must be a different name to your class
BOOST_AUTO_TEST_SUITE(JsonValueV2Test)

BOOST_AUTO_TEST_CASE(minimization) {
  JsonValueStore strings(keyvi::util::parameters_t{
      {TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()}, {"memory_limit_mb", "10"}});
  bool no_minimization = false;
  const uint64_t v = strings.AddValue(R"({"mytestvalue":25, "mytestvalue2":23})", &no_minimization);
  BOOST_CHECK_EQUAL(v, 0);
  const uint64_t w = strings.AddValue("othervalue", &no_minimization);
  const uint64_t x = strings.AddValue(R"({"mytestvalue3":55, "mytestvalue4":773})", &no_minimization);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, strings.AddValue("{\"mytestvalue\": 25, \"mytestvalue2\": 23}", &no_minimization));
  BOOST_CHECK_EQUAL(x, strings.AddValue(R"({"mytestvalue3":55, "mytestvalue4":773})", &no_minimization));
  BOOST_CHECK_EQUAL(w, strings.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE(minimization_largevalues) {
  JsonValueStore values(keyvi::util::parameters_t{{TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()},
                                                  {"memory_limit_mb", "10"}});
  bool no_minimization = false;
  // create a value that is longer than a ushort can store
  std::string value = "{\"";
  value += std::string(70000, 'a');
  value += "\":42}";

  const uint64_t v = values.AddValue(value, &no_minimization);
  BOOST_CHECK_EQUAL(v, 0);
  const uint64_t w = values.AddValue("othervalue", &no_minimization);
  BOOST_CHECK(v != w);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, values.AddValue(value, &no_minimization));
  BOOST_CHECK_EQUAL(w, values.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE(minimization_largevalue_small_memory) {
  // combination of small value store and large values, spawning more than 1 chunk
  JsonValueStore values(keyvi::util::parameters_t{{TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()},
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
  // 49999 in JsonValueStore, 1 byte less as there is no compression code prefix
  BOOST_CHECK_EQUAL(v, 49998);
  const uint64_t w = values.AddValue("othervalue", &no_minimization);
  BOOST_CHECK(v != w);

  BOOST_CHECK(w > 0);
  BOOST_CHECK_EQUAL(v, values.AddValue(value, &no_minimization));
  BOOST_CHECK_EQUAL(w, values.AddValue("othervalue", &no_minimization));
}

BOOST_AUTO_TEST_CASE(minimization2) {
  JsonValueStore strings(keyvi::util::parameters_t{
      {TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()}, {"memory_limit_mb", "10"}});
  bool no_minimization = false;

  const uint64_t v = strings.AddValue(
      R"({"f": 5571575, "df": 1362790, "uqf": 2129086, "tf1df": 99838, "tf2df": 274586, "tf3df": 481278, )"
      R"("tf5df": 811157})",
      &no_minimization);
  const uint64_t w = strings.AddValue(R"({"f": 3, "df": 1, "uqf": 1, "tf1df": 0, "tf2df": 0, "tf3df": 0, "tf5df": 0})",
                                      &no_minimization);
  BOOST_CHECK(v != w);
}

BOOST_AUTO_TEST_CASE(persistence) {
  JsonValueStore json_value_store(keyvi::util::parameters_t{
      {TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()}, {"memory_limit_mb", "10"}});
  bool no_minimization = false;
  std::string value = "{\"";
  value += std::string(60000, 'a');
  value += "\":42}";

  const uint64_t v = json_value_store.AddValue(value, &no_minimization);
  const uint64_t w = json_value_store.AddValue("{\"mytestvalue2\":23}", &no_minimization);

  boost::filesystem::path temp_path = boost::filesystem::temp_directory_path();

  temp_path /= boost::filesystem::unique_path("dictionary-unit-test-temp-dictionary-%%%%-%%%%-%%%%-%%%%");

  const std::string filename = temp_path.string();

  std::ofstream out_stream(filename, std::ios::binary);
  json_value_store.Write(out_stream);
  out_stream.close();

  std::ifstream in_stream(filename, std::ios::binary);
  boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);

  const fsa::internal::ValueStoreProperties properties = fsa::internal::ValueStoreProperties::FromJson(in_stream);

  const JsonValueStoreReader reader(&file_mapping, properties, loading_strategy_types::lazy);

  BOOST_CHECK_EQUAL(value, reader.GetValueAsString(v));
  BOOST_CHECK_EQUAL("{\"mytestvalue2\":23}", reader.GetValueAsString(w));
  BOOST_CHECK(reader.GetValueStoreType() == value_store_t::JSON_V2);

  (void)std::remove(filename.c_str());
}

BOOST_AUTO_TEST_CASE(compile_load_merge) {
  const std::string filename1 = "json2-dict-1.kv";
  const std::string filename2 = "json2-dict-2.kv";

  {
    Json2DictionaryCompiler compiler(keyvi::util::parameters_t{{"memory_limit_mb", "10"}});
    compiler.Add("abc", "{\"a\":1}");
    compiler.Add("abd", "{\"b\":2}");
    compiler.Compile();
    compiler.WriteToFile(filename1);
  }
  {
    Json2DictionaryCompiler compiler(keyvi::util::parameters_t{{"memory_limit_mb", "10"}});
    compiler.Add("abd", "{\"b\":3}");
    compiler.Add("xyz", "[1,2,3]");
    compiler.Compile();
    compiler.WriteToFile(filename2);
  }

  {
    const fsa::automata_t f(new fsa::Automata(filename1));
    BOOST_CHECK(f->GetValueStoreType() == value_store_t::JSON_V2);
    const dictionary_t d(new Dictionary(f));
    BOOST_CHECK_EQUAL("{\"a\":1}", d->operator[]("abc")->GetValueAsString());
    BOOST_CHECK_EQUAL("{\"b\":2}", d->operator[]("abd")->GetValueAsString());
  }

  const std::array<keyvi::util::parameters_t, 2> merge_configurations = {
      keyvi::util::parameters_t{{"memory_limit_mb", "10"}},
      keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {"merge_mode", "append"}}};

  for (const auto& params : merge_configurations) {
    const std::string merged_filename = "json2-dict-merged.kv";
    Json2DictionaryMerger merger(params);
    merger.Add(filename1);
    merger.Add(filename2);
    merger.Merge(merged_filename);

    const fsa::automata_t f(new fsa::Automata(merged_filename));
    BOOST_CHECK(f->GetValueStoreType() == value_store_t::JSON_V2);
    const dictionary_t d(new Dictionary(f));
    BOOST_CHECK_EQUAL("{\"a\":1}", d->operator[]("abc")->GetValueAsString());
    // overwritten by 2nd
    BOOST_CHECK_EQUAL("{\"b\":3}", d->operator[]("abd")->GetValueAsString());
    BOOST_CHECK_EQUAL("[1,2,3]", d->operator[]("xyz")->GetValueAsString());

    (void)std::remove(merged_filename.c_str());
  }

  (void)std::remove(filename1.c_str());
  (void)std::remove(filename2.c_str());
}

BOOST_AUTO_TEST_CASE(single_compressor_for_all_values) {
  // there is no compression threshold: even tiny values use the configured compressor
  // zlib is stored as raw deflate (ZLIB_DEFLATE), as the compression is stored once for all values
  for (const auto& [name, code] : std::vector<std::pair<std::string, compression::CompressionAlgorithm>>{
           {"raw", compression::CompressionAlgorithm::NO_COMPRESSION},
           {"zlib", compression::CompressionAlgorithm::ZLIB_DEFLATE},
           {"snappy", compression::CompressionAlgorithm::SNAPPY_COMPRESSION},
           {"zstd", compression::CompressionAlgorithm::ZSTD_MAGICLESS}}) {
    JsonValueStore json_value_store(
        keyvi::util::parameters_t{{TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()},
                                  {"memory_limit_mb", "10"},
                                  {COMPRESSION_KEY, name}});
    bool no_minimization = false;
    const std::string small_value = "{\"a\":1}";
    std::string large_value = "{\"";
    large_value += std::string(1000, 'a');
    large_value += "\":42}";

    const uint64_t v = json_value_store.AddValue(small_value, &no_minimization);
    const uint64_t w = json_value_store.AddValue(large_value, &no_minimization);

    boost::filesystem::path temp_path = boost::filesystem::temp_directory_path();
    temp_path /= boost::filesystem::unique_path("dictionary-unit-test-temp-dictionary-%%%%-%%%%-%%%%-%%%%");
    const std::string filename = temp_path.string();

    std::ofstream out_stream(filename, std::ios::binary);
    json_value_store.Write(out_stream);
    out_stream.close();

    std::ifstream in_stream(filename, std::ios::binary);
    boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
    const fsa::internal::ValueStoreProperties properties = fsa::internal::ValueStoreProperties::FromJson(in_stream);
    const JsonValueStoreReader reader(&file_mapping, properties, loading_strategy_types::lazy);

    // raw values of zstd are standard zstd values (decodable by older versions), the others use the stored code
    const auto raw_code = code == compression::CompressionAlgorithm::ZSTD_MAGICLESS
                              ? compression::CompressionAlgorithm::ZSTD_COMPRESSION
                              : code;
    BOOST_CHECK_EQUAL(raw_code, reader.GetRawValueAsString(v)[0]);
    BOOST_CHECK_EQUAL(raw_code, reader.GetRawValueAsString(w)[0]);
    BOOST_CHECK_EQUAL(small_value, keyvi::util::DecodeJsonValue(reader.GetRawValueAsString(v).data(),
                                                                reader.GetRawValueAsString(v).size()));
    if (name == "zstd") {
      // a standard zstd frame: code + magic number + stored value
      BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfd", 4), reader.GetRawValueAsString(v).substr(1, 4));
    }
    BOOST_CHECK_EQUAL(small_value, reader.GetValueAsString(v));
    BOOST_CHECK_EQUAL(large_value, reader.GetValueAsString(w));

    if (name != "zstd") {
      BOOST_CHECK(properties.GetCompressionPrefix().empty());
    }

    // stored with the user facing name
    BOOST_CHECK_EQUAL(name, properties.GetCompression());

    if (name == "zlib") {
      // requesting zlib returns a standard zlib stream: 2 bytes header + 4 bytes checksum on top
      for (const auto offset : {v, w}) {
        BOOST_CHECK_EQUAL(
            reader.GetMsgPackedValueAsString(offset, compression::CompressionAlgorithm::ZLIB_DEFLATE).size() + 6,
            reader.GetMsgPackedValueAsString(offset, compression::CompressionAlgorithm::ZLIB_COMPRESSION).size());
      }
    }

    if (name == "zstd") {
      // values are stored without the magic number which is stored once as prefix
      // the magic number is stored once in the value store properties
      BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfd", 4), properties.GetCompressionPrefix());
      for (const auto& [offset, json] : {std::pair{v, small_value}, std::pair{w, large_value}}) {
        const std::string frame =
            properties.GetCompressionPrefix() +
            reader.GetMsgPackedValueAsString(offset, compression::CompressionAlgorithm::ZSTD_MAGICLESS);
        // a standard zstd decoder can decode it
        const std::string packed = compression::decompressor_by_code(
            compression::CompressionAlgorithm::ZSTD_COMPRESSION)(frame.data(), frame.size());
        BOOST_CHECK_EQUAL(json, keyvi::util::MsgpackToJson(packed.data(), packed.size()));
      }
      // requesting zstd returns a standard zstd frame: 4 bytes magic number on top
      for (const auto offset : {v, w}) {
        BOOST_CHECK_EQUAL(
            reader.GetMsgPackedValueAsString(offset, compression::CompressionAlgorithm::ZSTD_MAGICLESS).size() + 4,
            reader.GetMsgPackedValueAsString(offset, compression::CompressionAlgorithm::ZSTD_COMPRESSION).size());
      }
    }

    // msgpack can be requested in any compression, the result has no compression code prefix
    for (const auto& [other_name, other_code] : std::vector<std::pair<std::string, compression::CompressionAlgorithm>>{
             {"raw", compression::CompressionAlgorithm::NO_COMPRESSION},
             {"zlib", compression::CompressionAlgorithm::ZLIB_COMPRESSION},
             {"zlib_deflate", compression::CompressionAlgorithm::ZLIB_DEFLATE},
             {"zstd_magicless", compression::CompressionAlgorithm::ZSTD_MAGICLESS},
             {"snappy", compression::CompressionAlgorithm::SNAPPY_COMPRESSION},
             {"zstd", compression::CompressionAlgorithm::ZSTD_COMPRESSION}}) {
      const compression::decompress_func_t decompress = compression::decompressor_by_code(other_code);
      for (const auto& [offset, json] : {std::pair{v, small_value}, std::pair{w, large_value}}) {
        const std::string packed = decompress(reader.GetMsgPackedValueAsString(offset, other_code).data(),
                                              reader.GetMsgPackedValueAsString(offset, other_code).size());
        BOOST_CHECK_EQUAL(json, keyvi::util::MsgpackToJson(packed.data(), packed.size()));
      }
    }
    (void)std::remove(filename.c_str());
  }
}

BOOST_AUTO_TEST_CASE(merge_requires_same_compression_prefix) {
  const std::string file_1 = "json2-dict-prefix-1.kv";
  const std::string file_2 = "json2-dict-prefix-2.kv";
  const std::string snappy_file = "json2-dict-prefix-snappy.kv";
  for (const auto& [filename, compression] :
       {std::pair{file_1, std::string("zstd")}, std::pair{snappy_file, std::string("snappy")}}) {
    Json2DictionaryCompiler compiler(
        keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {COMPRESSION_KEY, compression}});
    compiler.Add("abc", "{\"a\":1}");
    compiler.Compile();
    compiler.WriteToFile(filename);
  }

  // a copy with a different compression prefix (same length, the header stays valid)
  {
    std::ifstream in(file_1, std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string prefix = R"("__compression_prefix":"28b52ffd")";
    const size_t pos = content.find(prefix);
    BOOST_REQUIRE(pos != std::string::npos);
    content.replace(pos, prefix.size(), R"("__compression_prefix":"28b52ffe")");
    std::ofstream out(file_2, std::ios::binary);
    out << content;
  }
  BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfe", 4),
                    DictionaryProperties::FromFile(file_2).GetValueStoreProperties().GetCompressionPrefix());

  auto merge_error = [](const std::string& a, const std::string& b) -> std::string {
    Json2DictionaryMerger merger(keyvi::util::parameters_t{{"memory_limit_mb", "10"}});
    merger.Add(a);
    merger.Add(b);
    try {
      merger.Merge("json2-dict-prefix-merged.kv");
    } catch (const std::invalid_argument& e) {
      return e.what();
    }
    return "";
  };

  // same name, different prefix: the prefixes are shown
  const std::string prefix_error = merge_error(file_1, file_2);
  BOOST_CHECK_EQUAL("Dictionaries must use the same compression, " + file_2 +
                        " uses zstd (prefix 28b52ffe), expected zstd (prefix 28b52ffd)",
                    prefix_error);

  // different names: the names are enough
  const std::string name_error = merge_error(file_1, snappy_file);
  BOOST_CHECK_EQUAL("Dictionaries must use the same compression, " + snappy_file + " uses snappy, expected zstd",
                    name_error);

  for (const auto& f : {file_1, file_2, snappy_file, std::string("json2-dict-prefix-merged.kv")}) {
    (void)std::remove(f.c_str());
  }
}

BOOST_AUTO_TEST_CASE(merge_requires_same_compression) {
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  auto compile = [](const std::string& filename, const std::string& compression,
                    const std::vector<std::pair<std::string, std::string>>& data) {
    Json2DictionaryCompiler compiler(
        keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {COMPRESSION_KEY, compression}});
    for (const auto& [key, value] : data) {
      compiler.Add(key, value);
    }
    compiler.Compile();
    compiler.WriteToFile(filename);
  };

  const std::string zlib_file_1 = "json2-dict-zlib-1.kv";
  const std::string zlib_file_2 = "json2-dict-zlib-2.kv";
  const std::string snappy_file = "json2-dict-snappy.kv";
  const std::string raw_file = "json2-dict-raw.kv";
  const std::string zstd_file_1 = "json2-dict-zstd-1.kv";
  const std::string zstd_file_2 = "json2-dict-zstd-2.kv";

  compile(zlib_file_1, "zlib", {{"abc", "{\"a\":1}"}, {"abd", "{\"b\":2}"}});
  compile(zlib_file_2, "zlib", {{"abd", "{\"b\":3}"}, {"xyz", "[1,2,3]"}});
  compile(snappy_file, "snappy", {{"def", "{\"c\":3}"}});
  compile(raw_file, "", {{"ghi", "{\"d\":4}"}});
  compile(zstd_file_1, "zstd", {{"abc", "{\"a\":1}"}});
  compile(zstd_file_2, "zstd", {{"xyz", "[1,2,3]"}});

  BOOST_CHECK_EQUAL("zlib", DictionaryProperties::FromFile(zlib_file_1).GetValueStoreProperties().GetCompression());
  BOOST_CHECK_EQUAL("zstd", DictionaryProperties::FromFile(zstd_file_1).GetValueStoreProperties().GetCompression());
  BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(zstd_file_1).GetVersion());
  // ZLIB_DEFLATE requires file version 4
  BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(zlib_file_1).GetVersion());
  // JSON_V2 requires version 4, independent of the compression
  BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(snappy_file).GetVersion());
  BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(raw_file).GetVersion());
  BOOST_CHECK_EQUAL("raw", DictionaryProperties::FromFile(raw_file).GetValueStoreProperties().GetCompression());

  const std::array<keyvi::util::parameters_t, 2> merge_configurations = {
      keyvi::util::parameters_t{{"memory_limit_mb", "10"}},
      keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {"merge_mode", "append"}}};

  for (const auto& params : merge_configurations) {
    const std::string merged_filename = "json2-dict-merged-compression.kv";

    // same compression: merge works and the compression is preserved
    {
      Json2DictionaryMerger merger(params);
      merger.Add(zlib_file_1);
      merger.Add(zlib_file_2);
      merger.Merge(merged_filename);

      BOOST_CHECK_EQUAL("zlib",
                        DictionaryProperties::FromFile(merged_filename).GetValueStoreProperties().GetCompression());
      BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(merged_filename).GetVersion());
      // values are counted: 3 merged values (abd is overwritten), append merge counts all input values
      const bool append = params.contains("merge_mode");
      BOOST_CHECK_EQUAL(append ? 4 : 3,
                        DictionaryProperties::FromFile(merged_filename).GetValueStoreProperties().GetNumberOfValues());

      const fsa::automata_t f(new fsa::Automata(merged_filename));
      const dictionary_t d(new Dictionary(f));
      BOOST_CHECK_EQUAL("{\"a\":1}", d->operator[]("abc")->GetValueAsString());
      BOOST_CHECK_EQUAL("{\"b\":3}", d->operator[]("abd")->GetValueAsString());
      BOOST_CHECK_EQUAL("[1,2,3]", d->operator[]("xyz")->GetValueAsString());
      (void)std::remove(merged_filename.c_str());
    }

    // the compression prefix (zstd magic number) is preserved
    {
      Json2DictionaryMerger merger(params);
      merger.Add(zstd_file_1);
      merger.Add(zstd_file_2);
      merger.Merge(merged_filename);

      const auto merged_properties = DictionaryProperties::FromFile(merged_filename).GetValueStoreProperties();
      BOOST_CHECK_EQUAL("zstd", merged_properties.GetCompression());
      BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(merged_filename).GetVersion());
      BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfd", 4), merged_properties.GetCompressionPrefix());

      const fsa::automata_t f(new fsa::Automata(merged_filename));
      const dictionary_t d(new Dictionary(f));
      BOOST_CHECK_EQUAL("{\"a\":1}", d->operator[]("abc")->GetValueAsString());
      BOOST_CHECK_EQUAL("[1,2,3]", d->operator[]("xyz")->GetValueAsString());
      (void)std::remove(merged_filename.c_str());
    }

    // different compression: merge is rejected
    for (const auto& other_file : {snappy_file, raw_file, zstd_file_1}) {
      Json2DictionaryMerger merger(params);
      merger.Add(zlib_file_1);
      merger.Add(other_file);
      BOOST_CHECK_THROW(merger.Merge(merged_filename), std::invalid_argument);
      (void)std::remove(merged_filename.c_str());
    }
  }

  for (const auto& f : {zlib_file_1, zlib_file_2, snappy_file, raw_file, zstd_file_1, zstd_file_2}) {
    (void)std::remove(f.c_str());
  }
}

namespace {

/**
 * Write a value store file by hand: zstd frames with a stored prefix of the given length, the rest is stored per
 * value. Simulates files written with a different frame start, e.g. by a future version with a different magic.
 */
std::string WriteZstdValueStoreWithPrefix(const std::vector<std::string>& json_values, const size_t prefix_length,
                                          const std::string& compression, std::vector<uint64_t>* offsets,
                                          std::string* prefix) {
  compression::CompressionStrategy* const zstd =
      compression::cached_compression_strategy_by_code(compression::CompressionAlgorithm::ZSTD_COMPRESSION);

  std::string payload;
  for (const auto& json : json_values) {
    msgpack::sbuffer msgpack_buffer;
    keyvi::util::JsonStringToMsgPack(json, &msgpack_buffer, false);
    const std::string frame = zstd->Compress(std::string(msgpack_buffer.data(), msgpack_buffer.size()));

    if (offsets->empty()) {
      *prefix = frame.substr(0, prefix_length);
    }
    // all values must share the prefix
    BOOST_REQUIRE_EQUAL(*prefix, frame.substr(0, prefix_length));

    const std::string data = frame.substr(prefix_length);
    BOOST_REQUIRE(data.size() < 128);  // single byte varint
    offsets->push_back(payload.size());
    payload.push_back(static_cast<char>(data.size()));
    payload.append(data);
  }

  boost::filesystem::path temp_path = boost::filesystem::temp_directory_path();
  temp_path /= boost::filesystem::unique_path("dictionary-unit-test-temp-dictionary-%%%%-%%%%-%%%%-%%%%");
  const std::string filename = temp_path.string();

  std::ofstream out_stream(filename, std::ios::binary);
  const ValueStoreProperties properties(0, payload.size(), json_values.size(), json_values.size(), compression,
                                        *prefix);
  properties.WriteAsJsonV2(out_stream);
  out_stream << payload;
  out_stream.close();
  return filename;
}

}  // namespace

BOOST_AUTO_TEST_CASE(zstd_different_prefix) {
  const std::vector<std::string> json_values = {"{\"a\":1}", "{\"b\":[1,2,3]}", "\"some string\""};

  // 4: the zstd magic number (shortcut), 5: magic number + frame header descriptor (generic path)
  for (const size_t prefix_length : {4, 5}) {
    std::vector<uint64_t> offsets;
    std::string prefix;
    const std::string filename = WriteZstdValueStoreWithPrefix(json_values, prefix_length, "zstd", &offsets, &prefix);
    BOOST_CHECK_EQUAL(prefix_length == 4, prefix == compression::ZstdMagiclessCompressionStrategy::FramePrefix());

    std::ifstream in_stream(filename, std::ios::binary);
    boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
    const ValueStoreProperties properties = ValueStoreProperties::FromJson(in_stream);
    BOOST_CHECK_EQUAL(prefix, properties.GetCompressionPrefix());
    const JsonValueStoreReader reader(&file_mapping, properties, loading_strategy_types::lazy);

    for (size_t i = 0; i < json_values.size(); ++i) {
      const uint64_t offset = offsets[i];
      BOOST_CHECK_EQUAL(json_values[i], reader.GetValueAsString(offset));

      // msgpack in any compression
      const std::string msgpack = reader.GetMsgPackedValueAsString(offset);
      BOOST_CHECK_EQUAL(json_values[i], keyvi::util::MsgpackToJson(msgpack.data(), msgpack.size()));
      for (const auto algorithm :
           {compression::CompressionAlgorithm::ZLIB_COMPRESSION, compression::CompressionAlgorithm::ZSTD_COMPRESSION,
            compression::CompressionAlgorithm::ZSTD_MAGICLESS, compression::CompressionAlgorithm::ZLIB_DEFLATE}) {
        const std::string compressed = reader.GetMsgPackedValueAsString(offset, algorithm);
        BOOST_CHECK_EQUAL(msgpack, compression::decompressor_by_code(algorithm)(compressed.data(), compressed.size()));
      }

      // raw value: a standard zstd value, decodable without knowing the value store
      const std::string raw = reader.GetRawValueAsString(offset);
      BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::ZSTD_COMPRESSION, raw[0]);
      BOOST_CHECK_EQUAL(prefix, raw.substr(1, prefix.size()));
      BOOST_CHECK_EQUAL(json_values[i], keyvi::util::DecodeJsonValue(raw.data(), raw.size()));
    }
    (void)std::remove(filename.c_str());
  }

  // no prefix stored: zstd1 magic number is assumed (shortcut)
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    const std::string filename = WriteZstdValueStoreWithPrefix(json_values, 4, "zstd", &offsets, &prefix);
    // rewrite without prefix property: same payload, properties without prefix
    std::ifstream in_stream(filename, std::ios::binary);
    const ValueStoreProperties with_prefix = ValueStoreProperties::FromJson(in_stream);
    in_stream.seekg(static_cast<std::streamoff>(with_prefix.GetOffset()));
    const std::string payload((std::istreambuf_iterator<char>(in_stream)), std::istreambuf_iterator<char>());
    in_stream.close();

    std::ofstream out_stream(filename, std::ios::binary | std::ios::trunc);
    const ValueStoreProperties without_prefix(0, payload.size(), json_values.size(), json_values.size(), "zstd");
    without_prefix.WriteAsJsonV2(out_stream);
    out_stream << payload;
    out_stream.close();

    std::ifstream in_stream2(filename, std::ios::binary);
    boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
    const ValueStoreProperties properties = ValueStoreProperties::FromJson(in_stream2);
    BOOST_CHECK(properties.GetCompressionPrefix().empty());
    const JsonValueStoreReader reader(&file_mapping, properties, loading_strategy_types::lazy);
    for (size_t i = 0; i < json_values.size(); ++i) {
      BOOST_CHECK_EQUAL(json_values[i], reader.GetValueAsString(offsets[i]));
    }
    (void)std::remove(filename.c_str());
  }

  // a prefix for a compression that does not support it
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    const std::string filename = WriteZstdValueStoreWithPrefix(json_values, 4, "zlib", &offsets, &prefix);
    std::ifstream in_stream(filename, std::ios::binary);
    boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
    const ValueStoreProperties properties = ValueStoreProperties::FromJson(in_stream);
    BOOST_CHECK_THROW(JsonValueStoreReader(&file_mapping, properties, loading_strategy_types::lazy),
                      std::invalid_argument);
    (void)std::remove(filename.c_str());
  }
}

BOOST_AUTO_TEST_CASE(compression_names) {
  // the user facing names are the names of the format
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::ZLIB_DEFLATE, CompressionAlgorithmFromName("zlib"));
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::ZSTD_MAGICLESS, CompressionAlgorithmFromName("zstd"));
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::SNAPPY_COMPRESSION, CompressionAlgorithmFromName("snappy"));
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::NO_COMPRESSION, CompressionAlgorithmFromName("raw"));
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::NO_COMPRESSION, CompressionAlgorithmFromName(""));

  // internal names are not part of the format
  BOOST_CHECK_THROW(CompressionAlgorithmFromName("zlib_deflate"), std::invalid_argument);
  BOOST_CHECK_THROW(CompressionAlgorithmFromName("zstd_magicless"), std::invalid_argument);
  BOOST_CHECK_THROW(CompressionAlgorithmFromName("lz4"), std::invalid_argument);
  // not supported
  BOOST_CHECK_THROW(CompressionAlgorithmFromName("zstd_dict"), std::invalid_argument);

  // a value store with an internal name is rejected
  const std::vector<std::string> json_values = {"{\"a\":1}"};
  for (const std::string& name : {std::string("zlib_deflate"), std::string("zstd_magicless")}) {
    std::vector<uint64_t> offsets;
    std::string prefix;
    const std::string filename = WriteZstdValueStoreWithPrefix(json_values, 0, name, &offsets, &prefix);
    std::ifstream in_stream(filename, std::ios::binary);
    boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
    const ValueStoreProperties properties = ValueStoreProperties::FromJson(in_stream);
    BOOST_CHECK_THROW(JsonValueStoreReader(&file_mapping, properties, loading_strategy_types::lazy),
                      std::invalid_argument);
    (void)std::remove(filename.c_str());
  }
}

BOOST_AUTO_TEST_CASE(no_compression_prefix) {
  JsonValueStore json_value_store(keyvi::util::parameters_t{
      {TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()}, {"memory_limit_mb", "10"}});
  bool no_minimization = false;

  // {"a":1} as msgpack: fixmap(1), fixstr(1) "a", positive fixint 1
  const std::string expected_msgpack =
      "\x81\xa1"
      "a\x01";
  const uint64_t v = json_value_store.AddValue("{\"a\":1}", &no_minimization);
  const uint64_t w = json_value_store.AddValue("{\"b\":2}", &no_minimization);

  // 1 byte varint length + msgpack, no compression code
  BOOST_CHECK_EQUAL(0, v);
  BOOST_CHECK_EQUAL(1 + expected_msgpack.size(), w);

  boost::filesystem::path temp_path = boost::filesystem::temp_directory_path();
  temp_path /= boost::filesystem::unique_path("dictionary-unit-test-temp-dictionary-%%%%-%%%%-%%%%-%%%%");
  const std::string filename = temp_path.string();

  std::ofstream out_stream(filename, std::ios::binary);
  json_value_store.Write(out_stream);
  out_stream.close();

  std::ifstream in_stream(filename, std::ios::binary);
  boost::interprocess::file_mapping file_mapping(filename.c_str(), boost::interprocess::read_only);
  const fsa::internal::ValueStoreProperties properties = fsa::internal::ValueStoreProperties::FromJson(in_stream);
  BOOST_CHECK_EQUAL("raw", properties.GetCompression());
  BOOST_CHECK_EQUAL(2 * (1 + expected_msgpack.size()), properties.GetSize());

  const JsonValueStoreReader reader(&file_mapping, properties, loading_strategy_types::lazy);
  BOOST_CHECK_EQUAL(expected_msgpack, reader.GetMsgPackedValueAsString(v));
  // the raw value keeps the format of JsonValueStore: compression code + msgpack
  BOOST_CHECK_EQUAL(std::string(1, compression::CompressionAlgorithm::NO_COMPRESSION) + expected_msgpack,
                    reader.GetRawValueAsString(v));
  BOOST_CHECK_EQUAL("{\"a\":1}", reader.GetValueAsString(v));
  BOOST_CHECK_EQUAL("{\"b\":2}", reader.GetValueAsString(w));
  (void)std::remove(filename.c_str());
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal::v2
