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

#include <zdict.h>
#include <zstd.h>

// tests of v2 only, see ../json_value_store_test.cpp for tests of both versions

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <ios>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/compression/compression_selector.h"
#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/dictionary_types.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/value_store_properties.h"
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/testing/temp_dictionary.h"
#include "keyvi/testing/value_store_file.h"
#include "keyvi/util/configuration.h"
#include "keyvi/util/json_value.h"

namespace keyvi::dictionary::fsa::internal::v2 {

namespace {

std::string CompressionPrefix(const ValueStoreProperties& properties) {
  return SpecializedValueStoreProperties::FromValueStoreProperties(properties).compression_prefix;
}

size_t CompressionDictionarySize(const ValueStoreProperties& properties) {
  return SpecializedValueStoreProperties::FromValueStoreProperties(properties).compression_dictionary_size;
}

using ValueStoreFile = testing::ValueStoreFile<JsonValueStoreReader>;

constexpr std::string_view kZstdMagic("\x28\xb5\x2f\xfd", 4);

/** a JSON_V2 dictionary with the given compression */
testing::TempDictionary CompileV2(const std::string& compression, std::vector<std::pair<std::string, std::string>> data,
                                  const std::string& compression_dictionary = {}) {
  return testing::TempDictionary::makeTempDictionaryFromJson(&data,
                                                             {{"value_store_version", "2"},
                                                              {"memory_limit_mb", "10"},
                                                              {COMPRESSION_KEY, compression},
                                                              {COMPRESSION_DICTIONARY_KEY, compression_dictionary}});
}

/** JSON values for training and testing zstd dictionaries */
std::string ProductJson(const int i) {
  return R"({"name":"product )" + std::to_string(i) + R"(","category":"shoes","color":"red","price":)" +
         std::to_string(i % 100) + "}";
}

/** A zstd dictionary trained on JSON values */
std::string TrainCompressionDictionary(const int seed = 0) {
  std::string samples;
  std::vector<size_t> sample_sizes;
  for (int i = 0; i < 1000; ++i) {
    msgpack::sbuffer msgpack_buffer;
    keyvi::util::JsonStringToMsgPack(ProductJson(i + seed), &msgpack_buffer, false);
    samples.append(msgpack_buffer.data(), msgpack_buffer.size());
    sample_sizes.push_back(msgpack_buffer.size());
  }

  std::string dictionary(4096, '\0');
  const size_t size = ZDICT_trainFromBuffer(dictionary.data(), dictionary.size(), samples.data(), sample_sizes.data(),
                                            static_cast<unsigned>(sample_sizes.size()));
  BOOST_REQUIRE(ZDICT_isError(size) == 0U);
  dictionary.resize(size);
  return dictionary;
}

/**
 * Write a value store file by hand: zstd frames with a stored prefix of the given length, the rest is stored per
 * value. Simulates files written with a different frame start.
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
    BOOST_REQUIRE(data.size() < 64);  // single byte flagged varint, not flagged as uncompressed
    offsets->push_back(payload.size());
    payload.push_back(static_cast<char>(data.size()));
    payload.append(data);
  }

  const std::string filename = testing::UniqueValueStorePath();
  std::ofstream out_stream(filename, std::ios::binary);
  const ValueStoreProperties properties(0, payload.size(), json_values.size(), json_values.size(), compression,
                                        SpecializedValueStoreProperties{.compression_prefix = *prefix}.ToJson());
  properties.WriteAsJsonV2(out_stream);
  out_stream << payload;
  return filename;
}

}  // namespace

// The name of the suite must be a different name to your class
BOOST_AUTO_TEST_SUITE(JsonValueV2Test)

BOOST_AUTO_TEST_CASE(single_compressor_for_all_values) {
  // values are compressed with the configured compressor, unless compressing does not make them smaller
  // zlib is stored as raw deflate (ZLIB_DEFLATE), as the compression is stored once for all values
  for (const auto& [name, code] : std::vector<std::pair<std::string, compression::CompressionAlgorithm>>{
           {"raw", compression::CompressionAlgorithm::NO_COMPRESSION},
           {"zlib", compression::CompressionAlgorithm::ZLIB_DEFLATE},
           {"snappy", compression::CompressionAlgorithm::SNAPPY_COMPRESSION},
           {"zstd", compression::CompressionAlgorithm::ZSTD_MAGICLESS}}) {
    JsonValueStore json_value_store(testing::ValueStoreParams({{COMPRESSION_KEY, name}}));
    bool no_minimization = false;
    const std::string small_value = R"({"a":1})";
    const std::string large_value = "{\"" + std::string(1000, 'a') + "\":42}";
    const uint64_t v = json_value_store.AddValue(small_value, &no_minimization);
    const uint64_t w = json_value_store.AddValue(large_value, &no_minimization);

    // the small value is stored uncompressed: 1 byte varint header + msgpack (4 bytes)
    BOOST_CHECK_EQUAL(0, v);
    BOOST_CHECK_EQUAL(1 + 4, w);
    // and deduplicated
    BOOST_CHECK_EQUAL(v, json_value_store.AddValue(small_value, &no_minimization));
    BOOST_CHECK_EQUAL(w, json_value_store.AddValue(large_value, &no_minimization));

    ValueStoreFile file = ValueStoreFile::Write(&json_value_store);
    const auto reader = file.OpenReader();

    // stored with the user facing name
    BOOST_CHECK_EQUAL(name, file.GetProperties().GetCompression());
    // zstd stores the magic number once as prefix instead of per value
    BOOST_CHECK_EQUAL(std::string(name == "zstd" ? kZstdMagic : std::string_view()),
                      CompressionPrefix(file.GetProperties()));

    const auto raw_code = code == compression::CompressionAlgorithm::ZSTD_MAGICLESS
                              ? compression::CompressionAlgorithm::ZSTD_COMPRESSION
                              : code;
    for (const auto& [offset, json, expected_code] :
         {std::tuple{v, small_value, compression::CompressionAlgorithm::NO_COMPRESSION},
          std::tuple{w, large_value, raw_code}}) {
      BOOST_CHECK_EQUAL(json, reader->GetValueAsString(offset));

      // raw values of zstd are standard zstd values (decodable by older versions), the others use the stored code,
      // uncompressed values the code of no compression
      const std::string raw = reader->GetRawValueAsString(offset);
      BOOST_CHECK_EQUAL(expected_code, raw[0]);
      BOOST_CHECK_EQUAL(json, keyvi::util::DecodeJsonValue(raw.data(), raw.size()));

      // msgpack can be requested in any compression, decodable by the standard decoder of that compression
      for (const auto other_code :
           {compression::CompressionAlgorithm::NO_COMPRESSION, compression::CompressionAlgorithm::ZLIB_COMPRESSION,
            compression::CompressionAlgorithm::ZLIB_DEFLATE, compression::CompressionAlgorithm::ZSTD_MAGICLESS,
            compression::CompressionAlgorithm::SNAPPY_COMPRESSION,
            compression::CompressionAlgorithm::ZSTD_COMPRESSION}) {
        const std::string compressed = reader->GetMsgPackedValueAsString(offset, other_code);
        const std::string packed = compression::decompressor_by_code(other_code)(compressed.data(), compressed.size());
        BOOST_CHECK_EQUAL(json, keyvi::util::MsgpackToJson(packed.data(), packed.size()));
      }
    }
  }
}

BOOST_AUTO_TEST_CASE(short_values_uncompressed) {
  for (const auto& name : {"zlib", "snappy", "zstd"}) {
    JsonValueStore json_value_store(testing::ValueStoreParams({{COMPRESSION_KEY, name}}));
    bool no_minimization = false;

    // msgpack: fixstr, 1 byte + string, compresses but is short
    const std::string short_value = '"' + std::string(ALWAYS_UNCOMPRESSED_MAX_SIZE - 1, 'a') + '"';
    // msgpack: str8, 2 bytes + string
    const std::string long_value = '"' + std::string(100, 'a') + '"';
    const std::string short_value_2 = '"' + std::string(ALWAYS_UNCOMPRESSED_MAX_SIZE - 1, 'b') + '"';
    const uint64_t u = json_value_store.AddValue(short_value, &no_minimization);
    const uint64_t v = json_value_store.AddValue(long_value, &no_minimization);
    const uint64_t w = json_value_store.AddValue(short_value_2, &no_minimization);

    // stored uncompressed: 1 byte flagged varint + msgpack
    BOOST_CHECK_EQUAL(0, u);
    BOOST_CHECK_EQUAL(1 + ALWAYS_UNCOMPRESSED_MAX_SIZE, v);
    // stored compressed
    BOOST_CHECK_LT(w - v, 1 + 2 + 100);

    ValueStoreFile file = ValueStoreFile::Write(&json_value_store);
    const auto reader = file.OpenReader();
    BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::NO_COMPRESSION, reader->GetRawValueAsString(u)[0]);
    BOOST_CHECK_EQUAL(short_value, reader->GetValueAsString(u));
    BOOST_CHECK_EQUAL(long_value, reader->GetValueAsString(v));
    BOOST_CHECK_EQUAL(short_value_2, reader->GetValueAsString(w));
  }
}

BOOST_AUTO_TEST_CASE(merge_requires_same_compression) {
  const testing::TempDictionary zlib_1 = CompileV2("zlib", {{"abc", R"({"a":1})"}, {"abd", R"({"b":2})"}});
  const testing::TempDictionary zlib_2 = CompileV2("zlib", {{"abd", R"({"b":3})"}, {"xyz", "[1,2,3]"}});
  const testing::TempDictionary snappy = CompileV2("snappy", {{"def", R"({"c":3})"}});
  const testing::TempDictionary raw = CompileV2("", {{"ghi", R"({"d":4})"}});
  const testing::TempDictionary zstd_1 = CompileV2("zstd", {{"abc", R"({"a":1})"}});
  const testing::TempDictionary zstd_2 = CompileV2("zstd", {{"xyz", "[1,2,3]"}});

  BOOST_CHECK_EQUAL("zlib",
                    DictionaryProperties::FromFile(zlib_1.GetFileName()).GetValueStoreProperties().GetCompression());
  BOOST_CHECK_EQUAL("zstd",
                    DictionaryProperties::FromFile(zstd_1.GetFileName()).GetValueStoreProperties().GetCompression());
  BOOST_CHECK_EQUAL("raw",
                    DictionaryProperties::FromFile(raw.GetFileName()).GetValueStoreProperties().GetCompression());
  // JSON_V2 requires file version 4, independent of the compression
  for (const auto* dictionary : {&zlib_1, &snappy, &raw, &zstd_1}) {
    BOOST_CHECK_EQUAL(4, DictionaryProperties::FromFile(dictionary->GetFileName()).GetVersion());
  }

  for (const auto& params : {keyvi::util::parameters_t{{"memory_limit_mb", "10"}},
                             keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {"merge_mode", "append"}}}) {
    const std::string merged = testing::UniqueValueStorePath();

    // same compression: merge works and the compression is preserved
    {
      JsonDictionaryMerger_V2 merger(params);
      merger.Add(zlib_1.GetFileName());
      merger.Add(zlib_2.GetFileName());
      merger.Merge(merged);

      const DictionaryProperties properties = DictionaryProperties::FromFile(merged);
      BOOST_CHECK(properties.GetValueStoreType() == value_store_t::JSON_V2);
      BOOST_CHECK_EQUAL("zlib", properties.GetValueStoreProperties().GetCompression());
      BOOST_CHECK_EQUAL(4, properties.GetVersion());
      // values are counted: 3 merged values (abd is overwritten), append merge counts all input values
      BOOST_CHECK_EQUAL(params.contains("merge_mode") ? 4 : 3,
                        properties.GetValueStoreProperties().GetNumberOfValues());

      const Dictionary d(merged);
      BOOST_CHECK_EQUAL(R"({"a":1})", d["abc"]->GetValueAsString());
      BOOST_CHECK_EQUAL(R"({"b":3})", d["abd"]->GetValueAsString());
      BOOST_CHECK_EQUAL("[1,2,3]", d["xyz"]->GetValueAsString());
      (void)std::remove(merged.c_str());
    }

    // the compression prefix (zstd magic number) is preserved
    {
      JsonDictionaryMerger_V2 merger(params);
      merger.Add(zstd_1.GetFileName());
      merger.Add(zstd_2.GetFileName());
      merger.Merge(merged);

      const DictionaryProperties properties = DictionaryProperties::FromFile(merged);
      BOOST_CHECK_EQUAL("zstd", properties.GetValueStoreProperties().GetCompression());
      BOOST_CHECK_EQUAL(std::string(kZstdMagic), CompressionPrefix(properties.GetValueStoreProperties()));

      const Dictionary d(merged);
      BOOST_CHECK_EQUAL(R"({"a":1})", d["abc"]->GetValueAsString());
      BOOST_CHECK_EQUAL("[1,2,3]", d["xyz"]->GetValueAsString());
      (void)std::remove(merged.c_str());
    }

    // different compression: merge is rejected
    for (const auto* other : {&snappy, &raw, &zstd_1}) {
      JsonDictionaryMerger_V2 merger(params);
      merger.Add(zlib_1.GetFileName());
      merger.Add(other->GetFileName());
      BOOST_CHECK_THROW(merger.Merge(merged), std::invalid_argument);
      (void)std::remove(merged.c_str());
    }
  }
}

BOOST_AUTO_TEST_CASE(merge_uncompressed_values) {
  // short values are stored uncompressed, long ones compressed, merge deduplicates both
  const std::string large_value = "{\"" + std::string(1000, 'a') + "\":42}";
  const testing::TempDictionary zstd_1 = CompileV2("zstd", {{"abc", R"({"a":1})"}, {"abd", large_value}});
  const testing::TempDictionary zstd_2 =
      CompileV2("zstd", {{"xyz", R"({"a":1})"}, {"xzz", large_value}, {"yyy", "[1,2,3]"}});

  const std::string merged = testing::UniqueValueStorePath();
  JsonDictionaryMerger_V2 merger(keyvi::util::parameters_t{{"memory_limit_mb", "10"}});
  merger.Add(zstd_1.GetFileName());
  merger.Add(zstd_2.GetFileName());
  merger.Merge(merged);

  BOOST_CHECK_EQUAL(3, DictionaryProperties::FromFile(merged).GetValueStoreProperties().GetNumberOfUniqueValues());

  const Dictionary d(merged);
  BOOST_CHECK_EQUAL(R"({"a":1})", d["abc"]->GetValueAsString());
  BOOST_CHECK_EQUAL(R"({"a":1})", d["xyz"]->GetValueAsString());
  BOOST_CHECK_EQUAL(large_value, d["abd"]->GetValueAsString());
  BOOST_CHECK_EQUAL(large_value, d["xzz"]->GetValueAsString());
  BOOST_CHECK_EQUAL("[1,2,3]", d["yyy"]->GetValueAsString());
  (void)std::remove(merged.c_str());
}

BOOST_AUTO_TEST_CASE(merge_error_names_the_compression) {
  const testing::TempDictionary zstd = CompileV2("zstd", {{"abc", R"({"a":1})"}});
  const testing::TempDictionary snappy = CompileV2("snappy", {{"abc", R"({"a":1})"}});

  // a copy with a different compression prefix (same length, the header stays valid)
  const std::string other_prefix = testing::UniqueValueStorePath();
  {
    std::ifstream in(zstd.GetFileName(), std::ios::binary);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::string prefix = R"(\"compression_prefix\":\"28b52ffd\")";
    const size_t pos = content.find(prefix);
    BOOST_REQUIRE(pos != std::string::npos);
    content.replace(pos, prefix.size(), R"(\"compression_prefix\":\"28b52ffe\")");
    std::ofstream out(other_prefix, std::ios::binary);
    out << content;
  }
  BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfe", 4),
                    CompressionPrefix(DictionaryProperties::FromFile(other_prefix).GetValueStoreProperties()));

  auto merge_error = [](const std::string& a, const std::string& b) -> std::string {
    try {
      JsonDictionaryMerger_V2 merger(keyvi::util::parameters_t{{"memory_limit_mb", "10"}});
      merger.Add(a);
      merger.Add(b);
      merger.Merge(testing::UniqueValueStorePath());
    } catch (const std::invalid_argument& e) {
      return e.what();
    }
    return "";
  };

  // same name, different prefix: not supported
  BOOST_CHECK_EQUAL("unsupported compression prefix for compression zstd",
                    merge_error(zstd.GetFileName(), other_prefix));

  // different names: the names are enough
  BOOST_CHECK_EQUAL(
      "Dictionaries must use the same compression, " + snappy.GetFileName() + " uses snappy, expected zstd",
      merge_error(zstd.GetFileName(), snappy.GetFileName()));

  (void)std::remove(other_prefix.c_str());
}

BOOST_AUTO_TEST_CASE(zstd_prefix) {
  const std::vector<std::string> json_values = {R"({"a":1})", R"({"b":[1,2,3]})", R"("some string")"};

  // the zstd magic number
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    ValueStoreFile file(WriteZstdValueStoreWithPrefix(json_values, 4, "zstd", &offsets, &prefix));
    BOOST_CHECK_EQUAL(compression::ZstdMagiclessCompressionStrategy::FramePrefix(), prefix);
    BOOST_CHECK_EQUAL(prefix, CompressionPrefix(file.GetProperties()));
    const auto reader = file.OpenReader();

    for (size_t i = 0; i < json_values.size(); ++i) {
      const uint64_t offset = offsets[i];
      BOOST_CHECK_EQUAL(json_values[i], reader->GetValueAsString(offset));

      // msgpack in any compression
      const std::string msgpack = reader->GetMsgPackedValueAsString(offset);
      BOOST_CHECK_EQUAL(json_values[i], keyvi::util::MsgpackToJson(msgpack.data(), msgpack.size()));
      for (const auto algorithm :
           {compression::CompressionAlgorithm::ZLIB_COMPRESSION, compression::CompressionAlgorithm::ZSTD_COMPRESSION,
            compression::CompressionAlgorithm::ZSTD_MAGICLESS, compression::CompressionAlgorithm::ZLIB_DEFLATE}) {
        const std::string compressed = reader->GetMsgPackedValueAsString(offset, algorithm);
        BOOST_CHECK_EQUAL(msgpack, compression::decompressor_by_code(algorithm)(compressed.data(), compressed.size()));
      }

      // raw value: a standard zstd value, decodable without knowing the value store
      const std::string raw = reader->GetRawValueAsString(offset);
      BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::ZSTD_COMPRESSION, raw[0]);
      BOOST_CHECK_EQUAL(prefix, raw.substr(1, prefix.size()));
      BOOST_CHECK_EQUAL(json_values[i], keyvi::util::DecodeJsonValue(raw.data(), raw.size()));
    }
  }

  // a different frame start (magic number + frame header descriptor) is not supported
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    ValueStoreFile file(WriteZstdValueStoreWithPrefix(json_values, 5, "zstd", &offsets, &prefix));
    BOOST_CHECK_THROW(file.OpenReader(), std::invalid_argument);
  }

  // the prefix is required
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    const std::string filename = WriteZstdValueStoreWithPrefix(json_values, 4, "zstd", &offsets, &prefix);
    // rewrite without prefix property: same payload, properties without prefix
    {
      std::ifstream in_stream(filename, std::ios::binary);
      const ValueStoreProperties with_prefix = ValueStoreProperties::FromJson(in_stream);
      in_stream.seekg(static_cast<std::streamoff>(with_prefix.GetOffset()));
      const std::string payload((std::istreambuf_iterator<char>(in_stream)), std::istreambuf_iterator<char>());
      in_stream.close();

      std::ofstream out_stream(filename, std::ios::binary | std::ios::trunc);
      const ValueStoreProperties without_prefix(0, payload.size(), json_values.size(), json_values.size(), "zstd");
      without_prefix.WriteAsJsonV2(out_stream);
      out_stream << payload;
    }

    ValueStoreFile file(filename);
    BOOST_CHECK(CompressionPrefix(file.GetProperties()).empty());
    BOOST_CHECK_THROW(file.OpenReader(), std::invalid_argument);
  }

  // a prefix for a compression that does not support it
  {
    std::vector<uint64_t> offsets;
    std::string prefix;
    ValueStoreFile file(WriteZstdValueStoreWithPrefix(json_values, 4, "zlib", &offsets, &prefix));
    BOOST_CHECK_THROW(file.OpenReader(), std::invalid_argument);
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
  BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::ZSTD_DICT_COMPRESSION,
                    CompressionAlgorithmFromName("zstd_dict"));

  // a value store with an internal name is rejected
  for (const std::string& name : {std::string("zlib_deflate"), std::string("zstd_magicless")}) {
    std::vector<uint64_t> offsets;
    std::string prefix;
    ValueStoreFile file(WriteZstdValueStoreWithPrefix({R"({"a":1})"}, 0, name, &offsets, &prefix));
    BOOST_CHECK_THROW(file.OpenReader(), std::invalid_argument);
  }
}

BOOST_AUTO_TEST_CASE(no_compression_prefix) {
  JsonValueStore json_value_store(testing::ValueStoreParams());
  bool no_minimization = false;

  // {"a":1} as msgpack: fixmap(1), fixstr(1) "a", positive fixint 1
  const std::string expected_msgpack =
      "\x81\xa1"
      "a\x01";
  const uint64_t v = json_value_store.AddValue(R"({"a":1})", &no_minimization);
  const uint64_t w = json_value_store.AddValue(R"({"b":2})", &no_minimization);

  // 1 byte varint length + msgpack, no compression code
  BOOST_CHECK_EQUAL(0, v);
  BOOST_CHECK_EQUAL(1 + expected_msgpack.size(), w);

  ValueStoreFile file = ValueStoreFile::Write(&json_value_store);
  BOOST_CHECK_EQUAL("raw", file.GetProperties().GetCompression());
  BOOST_CHECK_EQUAL(2 * (1 + expected_msgpack.size()), file.GetProperties().GetSize());

  const auto reader = file.OpenReader();
  BOOST_CHECK_EQUAL(expected_msgpack, reader->GetMsgPackedValueAsString(v));
  // the raw value keeps the format of JsonValueStore: compression code + msgpack
  BOOST_CHECK_EQUAL(std::string(1, compression::CompressionAlgorithm::NO_COMPRESSION) + expected_msgpack,
                    reader->GetRawValueAsString(v));
  BOOST_CHECK_EQUAL(R"({"a":1})", reader->GetValueAsString(v));
  BOOST_CHECK_EQUAL(R"({"b":2})", reader->GetValueAsString(w));
}

BOOST_AUTO_TEST_CASE(zstd_dict) {
  const std::string dictionary = TrainCompressionDictionary();
  JsonValueStore json_value_store(
      testing::ValueStoreParams({{COMPRESSION_KEY, "zstd_dict"}, {COMPRESSION_DICTIONARY_KEY, dictionary}}));
  JsonValueStore zstd_value_store(testing::ValueStoreParams({{COMPRESSION_KEY, "zstd"}}));
  bool no_minimization = false;

  std::vector<std::pair<uint64_t, std::string>> values;
  for (int i = 5000; i < 5100; ++i) {
    values.emplace_back(json_value_store.AddValue(ProductJson(i), &no_minimization), ProductJson(i));
    zstd_value_store.AddValue(ProductJson(i), &no_minimization);
  }
  // short values are stored uncompressed
  const std::string short_value = R"({"a":1})";
  values.emplace_back(json_value_store.AddValue(short_value, &no_minimization), short_value);
  // minimization
  BOOST_CHECK_EQUAL(values[0].first, json_value_store.AddValue(values[0].second, &no_minimization));

  ValueStoreFile file = ValueStoreFile::Write(&json_value_store);
  const ValueStoreFile zstd_file = ValueStoreFile::Write(&zstd_value_store);

  const ValueStoreProperties& properties = file.GetProperties();
  BOOST_CHECK_EQUAL("zstd_dict", properties.GetCompression());
  BOOST_CHECK_EQUAL(std::string(kZstdMagic), CompressionPrefix(properties));
  // the dictionary is stored as part of the value store, at the end of the payload after the values
  BOOST_CHECK_EQUAL(dictionary.size(), CompressionDictionarySize(properties));
  BOOST_CHECK_EQUAL(0, values[0].first);
  {
    std::ifstream in(file.GetFileName(), std::ios::binary);
    std::string payload(properties.GetSize(), '\0');
    in.seekg(static_cast<std::streamoff>(properties.GetOffset()));
    in.read(payload.data(), static_cast<std::streamsize>(payload.size()));
    BOOST_CHECK_EQUAL(dictionary, payload.substr(payload.size() - dictionary.size()));
  }
  BOOST_CHECK_EQUAL(dictionary, ReadCompressionDictionary(file.GetFileName(), properties));
  // the values are smaller than with zstd
  BOOST_CHECK_LT(properties.GetSize() - CompressionDictionarySize(properties), zstd_file.GetProperties().GetSize());

  const auto reader = file.OpenReader();
  for (const auto& [offset, json] : values) {
    BOOST_CHECK_EQUAL(json, reader->GetValueAsString(offset));

    // the raw value does not contain the dictionary, it is decompressed
    const std::string raw = reader->GetRawValueAsString(offset);
    BOOST_CHECK_EQUAL(compression::CompressionAlgorithm::NO_COMPRESSION, raw[0]);
    BOOST_CHECK_EQUAL(json, keyvi::util::DecodeJsonValue(raw.data(), raw.size()));

    for (const auto code :
         {compression::CompressionAlgorithm::NO_COMPRESSION, compression::CompressionAlgorithm::ZLIB_COMPRESSION,
          compression::CompressionAlgorithm::SNAPPY_COMPRESSION, compression::CompressionAlgorithm::ZSTD_COMPRESSION}) {
      const std::string compressed = reader->GetMsgPackedValueAsString(offset, code);
      const std::string packed = compression::decompressor_by_code(code)(compressed.data(), compressed.size());
      BOOST_CHECK_EQUAL(json, keyvi::util::MsgpackToJson(packed.data(), packed.size()));
    }
  }
}

BOOST_AUTO_TEST_CASE(zstd_dict_parameter) {
  // the dictionary is required
  BOOST_CHECK_THROW(JsonValueStore(testing::ValueStoreParams({{COMPRESSION_KEY, "zstd_dict"}})), std::invalid_argument);
  BOOST_CHECK_THROW(
      JsonValueStore(testing::ValueStoreParams({{COMPRESSION_KEY, "zstd_dict"}, {COMPRESSION_DICTIONARY_KEY, ""}})),
      std::invalid_argument);

  // ignored for other compressions
  const std::string dictionary = TrainCompressionDictionary();
  JsonValueStore json_value_store(
      testing::ValueStoreParams({{COMPRESSION_KEY, "zstd"}, {COMPRESSION_DICTIONARY_KEY, dictionary}}));
  bool no_minimization = false;
  const uint64_t v = json_value_store.AddValue(ProductJson(1), &no_minimization);
  ValueStoreFile file = ValueStoreFile::Write(&json_value_store);
  BOOST_CHECK_EQUAL("zstd", file.GetProperties().GetCompression());
  BOOST_CHECK_EQUAL(0, CompressionDictionarySize(file.GetProperties()));
  BOOST_CHECK_EQUAL(ProductJson(1), file.OpenReader()->GetValueAsString(v));
}

BOOST_AUTO_TEST_CASE(zstd_dict_merge) {
  const std::string dictionary = TrainCompressionDictionary();
  const std::string other_dictionary = TrainCompressionDictionary(1000);
  const testing::TempDictionary dict_1 =
      CompileV2("zstd_dict", {{"abc", ProductJson(1)}, {"abd", ProductJson(2)}, {"abe", R"({"a":1})"}}, dictionary);
  const testing::TempDictionary dict_2 =
      CompileV2("zstd_dict", {{"abd", ProductJson(3)}, {"xyz", ProductJson(1)}}, dictionary);
  const testing::TempDictionary dict_other = CompileV2("zstd_dict", {{"def", ProductJson(4)}}, other_dictionary);

  for (const auto& params : {keyvi::util::parameters_t{{"memory_limit_mb", "10"}},
                             keyvi::util::parameters_t{{"memory_limit_mb", "10"}, {"merge_mode", "append"}}}) {
    const std::string merged = testing::UniqueValueStorePath();
    {
      JsonDictionaryMerger_V2 merger(params);
      merger.Add(dict_1.GetFileName());
      merger.Add(dict_2.GetFileName());
      merger.Merge(merged);

      const ValueStoreProperties properties = DictionaryProperties::FromFile(merged).GetValueStoreProperties();
      BOOST_CHECK_EQUAL("zstd_dict", properties.GetCompression());
      // the dictionary is stored once
      BOOST_CHECK_EQUAL(dictionary.size(), CompressionDictionarySize(properties));
      if (!params.contains("merge_mode")) {
        // abd is overwritten, ProductJson(1) is deduplicated
        BOOST_CHECK_EQUAL(3, properties.GetNumberOfUniqueValues());
      }

      const Dictionary d(merged);
      BOOST_CHECK_EQUAL(ProductJson(1), d["abc"]->GetValueAsString());
      BOOST_CHECK_EQUAL(ProductJson(3), d["abd"]->GetValueAsString());
      BOOST_CHECK_EQUAL(R"({"a":1})", d["abe"]->GetValueAsString());
      BOOST_CHECK_EQUAL(ProductJson(1), d["xyz"]->GetValueAsString());
      (void)std::remove(merged.c_str());
    }

    // a different dictionary can not be merged
    {
      JsonDictionaryMerger_V2 merger(params);
      merger.Add(dict_1.GetFileName());
      merger.Add(dict_other.GetFileName());
      BOOST_CHECK_EXCEPTION(merger.Merge(merged), std::invalid_argument, [](const std::invalid_argument& e) {
        return std::string(e.what()).find("same compression dictionary") != std::string::npos;
      });
      (void)std::remove(merged.c_str());
    }
  }
}

BOOST_AUTO_TEST_CASE(specialized_value_store_properties) {
  // all byte values, including 0 and > 0x7f
  std::string all_bytes;
  for (int i = 0; i < 256; ++i) {
    all_bytes.push_back(static_cast<char>(i));
  }

  for (const std::string& compression_prefix : {std::string(), std::string(kZstdMagic), all_bytes}) {
    for (const size_t compression_dictionary_size : {0, 1, 10}) {
      const SpecializedValueStoreProperties specialized_properties{
          .compression_prefix = compression_prefix, .compression_dictionary_size = compression_dictionary_size};
      const std::string json = specialized_properties.ToJson();
      BOOST_CHECK_EQUAL(compression_prefix.empty() && compression_dictionary_size == 0, json.empty());

      std::stringstream stream;
      ValueStoreProperties(0, 10, 2, 1, "zstd", json).WriteAsJsonV2(stream);
      stream << std::string(10, 'x');  // the payload
      stream.seekg(0);

      const ValueStoreProperties read_properties = ValueStoreProperties::FromJson(stream);
      BOOST_CHECK_EQUAL(compression_prefix, CompressionPrefix(read_properties));
      BOOST_CHECK_EQUAL(compression_dictionary_size, CompressionDictionarySize(read_properties));
    }
  }

  BOOST_CHECK_EQUAL(
      R"({"compression_prefix":"28b52ffd","compression_dictionary_size":"10"})",
      (SpecializedValueStoreProperties{.compression_prefix = std::string(kZstdMagic), .compression_dictionary_size = 10}
           .ToJson()));

  // the file is corrupt: invalid json, invalid hex or not a string, dictionary larger than the value store
  for (const std::string& invalid :
       {std::string("{"), std::string("[]"), std::string(R"("abc")"), std::string(R"({"compression_prefix":"abc"})"),
        std::string(R"({"compression_prefix":"zz"})"), std::string(R"({"compression_prefix":1234})"),
        std::string(R"({"compression_prefix":null})"), std::string(R"({"compression_dictionary_size":"11"})")}) {
    BOOST_CHECK_THROW(
        SpecializedValueStoreProperties::FromValueStoreProperties(ValueStoreProperties(0, 10, 2, 1, "zstd", invalid)),
        std::invalid_argument);
  }
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal::v2
