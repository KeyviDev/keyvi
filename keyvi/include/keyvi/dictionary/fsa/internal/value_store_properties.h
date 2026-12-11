/* * keyvi - A key value store.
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
 * value_store_properties.h
 *
 *  Created on: Nov 9, 2018
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PROPERTIES_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PROPERTIES_H_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <ios>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

#include "keyvi/dictionary/util/endian.h"
#include "keyvi/util/serialization_utils.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi::dictionary::fsa::internal {

static constexpr const char* COMPRESSION_PROPERTY = "__compression";
// bytes (hex encoded) removed from the start of every compressed value, e.g. the zstd magic number,
// prepend them to decode a value with a standard decoder
static constexpr const char* COMPRESSION_PREFIX_PROPERTY = "__compression_prefix";
static constexpr const char* SIZE_PROPERTY = "size";
static constexpr const char* UNIQUE_VALUES_PROPERTY = "unique_values";
static constexpr const char* VALUES_PROPERTY = "values";

class ValueStoreProperties final {
 public:
  ValueStoreProperties() = default;

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  ValueStoreProperties(const size_t offset, const size_t size, const size_t number_of_values,
                       const size_t number_of_unique_values, std::string compression,
                       std::string compression_prefix = {})
      : offset_(offset),
        size_(size),
        number_of_values_(number_of_values),
        number_of_unique_values_(number_of_unique_values),
        compression_(std::move(compression)),
        compression_prefix_(std::move(compression_prefix)) {}

  [[nodiscard]] size_t GetSize() const { return size_; }

  [[nodiscard]] size_t GetOffset() const { return offset_; }

  [[nodiscard]] size_t GetNumberOfValues() const { return number_of_values_; }

  [[nodiscard]] size_t GetNumberOfUniqueValues() const { return number_of_unique_values_; }

  [[nodiscard]] const std::string& GetCompression() const { return compression_; }

  /** Bytes removed from the start of every compressed value (raw bytes, not hex), empty if none. */
  [[nodiscard]] const std::string& GetCompressionPrefix() const { return compression_prefix_; }

  [[nodiscard]] std::string GetStatistics() const {
    rapidjson::StringBuffer string_buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(string_buffer);

    writer.StartObject();
    GetStatistics(&writer);
    writer.EndObject();

    return string_buffer.GetString();
  }

  void GetStatistics(rapidjson::Writer<rapidjson::StringBuffer>* writer) const {
    writer->Key("Value Store");
    writer->StartObject();
    writer->Key(SIZE_PROPERTY);
    writer->Uint64(size_);
    writer->Key(VALUES_PROPERTY);
    writer->Uint64(number_of_values_);
    writer->Key(UNIQUE_VALUES_PROPERTY);
    writer->Uint64(number_of_unique_values_);
    if (!compression_.empty()) {
      writer->Key(COMPRESSION_PROPERTY);
      writer->String(compression_);
    }
    if (!compression_prefix_.empty()) {
      writer->Key(COMPRESSION_PREFIX_PROPERTY);
      writer->String(ToHex(compression_prefix_));
    }
    writer->EndObject();
  }

  /**
   * Write as json using the version 2 binary format.
   *
   * Historically, version 2 used boost property trees which serialize everything as string,
   * that's why we do here as well.
   */
  void WriteAsJsonV2(std::ostream& stream) const {
    rapidjson::StringBuffer string_buffer;

    {
      rapidjson::Writer<rapidjson::StringBuffer> writer(string_buffer);

      writer.StartObject();
      writer.Key(SIZE_PROPERTY);
      writer.String(std::to_string(size_));
      writer.Key(VALUES_PROPERTY);
      writer.String(std::to_string(number_of_values_));
      writer.Key(UNIQUE_VALUES_PROPERTY);
      writer.String(std::to_string(number_of_unique_values_));
      if (!compression_.empty()) {
        writer.Key(COMPRESSION_PROPERTY);
        writer.String(compression_);
      }
      if (!compression_prefix_.empty()) {
        writer.Key(COMPRESSION_PREFIX_PROPERTY);
        writer.String(ToHex(compression_prefix_));
      }
      writer.EndObject();
    }

    const uint32_t size = htobe32(string_buffer.GetLength());
    const auto size_bytes = std::bit_cast<std::array<char, sizeof(size)>>(size);
    stream.write(size_bytes.data(), size_bytes.size());
    stream.write(string_buffer.GetString(), static_cast<std::streamsize>(string_buffer.GetLength()));
  }

  static ValueStoreProperties FromJson(std::istream& stream) {
    rapidjson::Document value_store_properties;
    keyvi::util::SerializationUtils::ReadLengthPrefixedJsonRecord(stream, &value_store_properties);
    const auto offset = static_cast<size_t>(stream.tellg());
    const size_t size =
        keyvi::util::SerializationUtils::GetOptionalSizeFromValueOrString(value_store_properties, SIZE_PROPERTY, 0);

    // check for file truncation
    if (size > 0) {
      stream.seekg(static_cast<std::streamoff>(size - 1), std::istream::cur);
      if (stream.peek() == EOF) {
        throw std::invalid_argument("file is corrupt(truncated)");
      }
    }

    const size_t number_of_values =
        keyvi::util::SerializationUtils::GetOptionalUInt64FromValueOrString(value_store_properties, VALUES_PROPERTY, 0);
    const size_t number_of_unique_values = keyvi::util::SerializationUtils::GetOptionalUInt64FromValueOrString(
        value_store_properties, UNIQUE_VALUES_PROPERTY, 0);

    std::string compression;
    const auto compression_member = value_store_properties.FindMember(COMPRESSION_PROPERTY);
    if (compression_member != value_store_properties.MemberEnd()) {
      if (!compression_member->value.IsString()) {
        throw std::invalid_argument("file is corrupt: invalid compression property");
      }
      compression = compression_member->value.GetString();
    }

    std::string compression_prefix;
    const auto compression_prefix_member = value_store_properties.FindMember(COMPRESSION_PREFIX_PROPERTY);
    if (compression_prefix_member != value_store_properties.MemberEnd()) {
      if (!compression_prefix_member->value.IsString()) {
        throw std::invalid_argument("file is corrupt: invalid compression prefix property");
      }
      compression_prefix = FromHex(compression_prefix_member->value.GetString());
    }

    return {
        offset, size, number_of_values, number_of_unique_values, std::move(compression), std::move(compression_prefix)};
  }

  /** Hex representation of bytes (lower case), e.g. of the compression prefix */
  static std::string ToHex(const std::string& bytes) {
    static constexpr std::string_view digits = "0123456789abcdef";
    std::string hex;
    hex.reserve(bytes.size() * 2);
    for (const char byte : bytes) {
      const unsigned int value = static_cast<unsigned char>(byte);
      hex.push_back(digits[value >> 4U]);
      hex.push_back(digits[value & 0xfU]);
    }
    return hex;
  }

 private:
  size_t offset_ = 0;
  size_t size_ = 0;
  size_t number_of_values_ = 0;
  size_t number_of_unique_values_ = 0;
  std::string compression_;
  std::string compression_prefix_;

  static std::string FromHex(const std::string& hex) {
    auto nibble = [&hex](const char digit) -> unsigned int {
      if (digit >= '0' && digit <= '9') {
        return static_cast<unsigned int>(digit - '0');
      }
      if (digit >= 'a' && digit <= 'f') {
        return static_cast<unsigned int>(digit - 'a' + 10);
      }
      if (digit >= 'A' && digit <= 'F') {
        return static_cast<unsigned int>(digit - 'A' + 10);
      }
      throw std::invalid_argument("invalid hex string: " + hex);
    };

    if (hex.size() % 2 != 0) {
      throw std::invalid_argument("invalid hex string: " + hex);
    }
    std::string bytes;
    bytes.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
      bytes.push_back(static_cast<char>((nibble(hex[i]) << 4U) | nibble(hex[i + 1])));
    }
    return bytes;
  }
};

}  // namespace keyvi::dictionary::fsa::internal

#endif  //  KEYVI_DICTIONARY_FSA_INTERNAL_VALUE_STORE_PROPERTIES_H_
