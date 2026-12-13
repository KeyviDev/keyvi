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

/*
 * v2/json_value_store.h
 *
 * Value store for JSON values (value store type JSON_V2), the successor of v1::JsonValueStore (based on
 * v1/json_value_store.h).
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_STORE_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_STORE_H_

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <memory>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "keyvi/dictionary/fsa/internal/intrinsics.h"
#ifdef KEYVI_SSE42
#define RAPIDJSON_SSE42
#endif

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/functional/hash.hpp>
#include <boost/interprocess/file_mapping.hpp>
#include <boost/interprocess/mapped_region.hpp>

#include "keyvi/compression/compression_algorithm.h"
#include "keyvi/compression/compression_selector.h"
#include "keyvi/compression/compression_strategy.h"
#include "keyvi/compression/zlib_compression_strategy.h"
#include "keyvi/compression/zstd_compression_strategy.h"
#include "keyvi/compression/zstd_dict_compression_strategy.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/ivalue_store.h"
#include "keyvi/dictionary/fsa/internal/lru_generation_cache.h"
#include "keyvi/dictionary/fsa/internal/memory_map_flags.h"
#include "keyvi/dictionary/fsa/internal/memory_map_manager.h"
#include "keyvi/dictionary/fsa/internal/value_store_append_merge.h"
#include "keyvi/dictionary/fsa/internal/value_store_persistence.h"
#include "keyvi/dictionary/fsa/internal/value_store_properties.h"
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/dictionary/loading_strategy.h"
#include "keyvi/util/configuration.h"
#include "keyvi/util/json_value.h"
#include "keyvi/util/msgpack_util.h"
#include "keyvi/util/serialization_utils.h"
#include "keyvi/util/vint.h"
#include "msgpack.hpp"
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi::dictionary::fsa::internal::v2 {

/**
 * JsonValueStore stores the compression once for all values, so values are stored without the framing of the
 * compression format. The value store properties contain the user facing name of the compression:
 *
 * - "zlib": raw deflate (ZLIB_DEFLATE), no zlib header and checksum
 * - "zstd": zstd without the magic number (ZSTD_MAGICLESS), the magic number is stored once as compression prefix
 *   (see SpecializedValueStoreProperties)
 * - "zstd_dict": zstd with the dictionary given by the parameter compression_dictionary, without magic
 *   number and dictionary id (ZSTD_DICT_COMPRESSION), the dictionary is stored at the end of the payload, after
 *   the values
 *   (see SpecializedValueStoreProperties)
 *
 * A value is stored as flagged varint (keyvi::util::encodeFlaggedVarInt) of the size followed by the stored bytes.
 * The flag marks values stored uncompressed (msgpack): all values of an uncompressed ("raw") store and values
 * compression does not make smaller, e.g. short values.
 */
static constexpr std::string_view ZLIB_COMPRESSION_NAME = "zlib";
static constexpr std::string_view ZSTD_COMPRESSION_NAME = "zstd";

// value store type JSON_V2 requires file version 4, older readers fail on the version check instead of the type
static constexpr uint64_t FILE_VERSION_MIN = 4;

// values (msgpack) up to this size are stored uncompressed without trying to compress them, compression rarely makes
// them smaller
static constexpr size_t ALWAYS_UNCOMPRESSED_MAX_SIZE = 16;

/** Maps the stored compression name of JsonValueStore to the compression algorithm of the stored values. */
inline compression::CompressionAlgorithm CompressionAlgorithmFromName(const std::string& name) {
  if (name == ZLIB_COMPRESSION_NAME) {
    return compression::CompressionAlgorithm::ZLIB_DEFLATE;
  }
  if (name == ZSTD_COMPRESSION_NAME) {
    return compression::CompressionAlgorithm::ZSTD_MAGICLESS;
  }

  const compression::CompressionAlgorithm algorithm = compression::compression_algorithm_by_name(name);
  // internal names, not part of the format
  if (algorithm == compression::CompressionAlgorithm::ZLIB_DEFLATE ||
      algorithm == compression::CompressionAlgorithm::ZSTD_MAGICLESS) {
    throw std::invalid_argument("invalid compression for JsonValueStore: " + name);
  }
  return algorithm;
}

/**
 * The properties specific to JsonValueStore, stored as json object in the specialized value store properties
 * (ValueStoreProperties::GetSpecializedValueStoreProperties).
 */
struct SpecializedValueStoreProperties final {
  // bytes (hex encoded) removed from the start of every compressed value, e.g. the zstd magic number,
  // prepend them to decode a value with a standard decoder
  static constexpr const char* COMPRESSION_PREFIX_PROPERTY = "compression_prefix";
  // size of the compression dictionary (binary) stored at the end of the value store payload, part of size
  static constexpr const char* COMPRESSION_DICTIONARY_SIZE_PROPERTY = "compression_dictionary_size";

  // raw bytes, not hex
  std::string compression_prefix;
  size_t compression_dictionary_size = 0;

  /** Json object, empty if there are no properties. Values are strings like in the rest of the binary format. */
  [[nodiscard]] std::string ToJson() const {
    if (compression_prefix.empty() && compression_dictionary_size == 0) {
      return {};
    }

    rapidjson::StringBuffer string_buffer;
    rapidjson::Writer<rapidjson::StringBuffer> writer(string_buffer);
    writer.StartObject();
    if (!compression_prefix.empty()) {
      writer.Key(COMPRESSION_PREFIX_PROPERTY);
      writer.String(ToHex(compression_prefix));
    }
    if (compression_dictionary_size > 0) {
      writer.Key(COMPRESSION_DICTIONARY_SIZE_PROPERTY);
      writer.String(std::to_string(compression_dictionary_size));
    }
    writer.EndObject();
    return string_buffer.GetString();
  }

  static SpecializedValueStoreProperties FromValueStoreProperties(const ValueStoreProperties& properties) {
    SpecializedValueStoreProperties specialized_properties;
    const std::string& json = properties.GetSpecializedValueStoreProperties();
    if (json.empty()) {
      return specialized_properties;
    }

    rapidjson::Document document;
    document.Parse(json);
    if (document.HasParseError() || !document.IsObject()) {
      throw std::invalid_argument("file is corrupt: invalid specialized value store properties");
    }

    const auto compression_prefix_member = document.FindMember(COMPRESSION_PREFIX_PROPERTY);
    if (compression_prefix_member != document.MemberEnd()) {
      if (!compression_prefix_member->value.IsString()) {
        throw std::invalid_argument("file is corrupt: invalid compression prefix property");
      }
      specialized_properties.compression_prefix = FromHex(compression_prefix_member->value.GetString());
    }

    specialized_properties.compression_dictionary_size =
        keyvi::util::SerializationUtils::GetOptionalSizeFromValueOrString(document,
                                                                          COMPRESSION_DICTIONARY_SIZE_PROPERTY, 0);
    if (specialized_properties.compression_dictionary_size > properties.GetSize()) {
      throw std::invalid_argument("file is corrupt: invalid compression dictionary size");
    }
    return specialized_properties;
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

/** Reads the compression dictionary stored in the value store of a dictionary file, empty if none. */
inline std::string ReadCompressionDictionary(const std::string& file_name, const ValueStoreProperties& properties) {
  std::string dictionary(
      SpecializedValueStoreProperties::FromValueStoreProperties(properties).compression_dictionary_size, '\0');
  if (dictionary.empty()) {
    return dictionary;
  }
  std::ifstream in_stream(file_name, std::ios::binary);
  in_stream.seekg(static_cast<std::streamoff>(properties.GetOffset() + properties.GetSize() - dictionary.size()));
  in_stream.read(dictionary.data(), static_cast<std::streamsize>(dictionary.size()));
  if (static_cast<size_t>(in_stream.gcount()) != dictionary.size()) {
    throw std::invalid_argument("file is corrupt(truncated): " + file_name);
  }
  return dictionary;
}

class JsonValueStoreBase {
 public:
  using value_t = std::string;
  static const std::string no_value;
  static const bool inner_weight = false;

  JsonValueStoreBase() = default;
  ~JsonValueStoreBase() = default;

  JsonValueStoreBase& operator=(JsonValueStoreBase const&) = delete;
  JsonValueStoreBase(const JsonValueStoreBase& that) = delete;
  JsonValueStoreBase& operator=(JsonValueStoreBase&&) = delete;
  JsonValueStoreBase(JsonValueStoreBase&&) = delete;

  [[nodiscard]] static uint32_t GetWeightValue(const value_t& /* value */) { return 0; }

  static uint32_t GetMergeWeight(uint64_t /* fsa_value */) { return 0; }

  static uint64_t AddValue(const value_t& /* value */, bool* /* no_minimization */) { return 0; }

  static value_store_t GetValueStoreType() { return value_store_t::JSON_V2; }

 protected:
  size_t number_of_values_ = 0;
  size_t number_of_unique_values_ = 0;
  size_t values_buffer_size_ = 0;

  // the compression stored in the value store properties, when merging the one of all input files (they must use the
  // same one)
  std::string compression_;
  // bytes left out at the start of every value, see SpecializedValueStoreProperties
  std::string compression_prefix_;
  // stored at the end of the payload, after the values
  std::string compression_dictionary_;
  bool compression_set_ = false;

  /**
   * Register the compression of an input file for merging, throws if it differs from
   * the compression of the files registered before.
   */
  void CheckCompression(const std::string& file_name, const ValueStoreProperties& properties) {
    // files without a compression property are uncompressed
    const std::string compression = properties.GetCompression().empty() ? "raw" : properties.GetCompression();

    if (!compression_set_) {
      compression_ = compression;
      compression_prefix_ = SpecializedValueStoreProperties::FromValueStoreProperties(properties).compression_prefix;
      compression_dictionary_ = ReadCompressionDictionary(file_name, properties);
      compression_set_ = true;
      return;
    }

    // the prefix is given by the compression, see JsonValueStoreReader
    if (compression != compression_) {
      throw std::invalid_argument("Dictionaries must use the same compression, " + file_name + " uses " + compression +
                                  ", expected " + compression_);
    }

    if (ReadCompressionDictionary(file_name, properties) != compression_dictionary_) {
      throw std::invalid_argument("Dictionaries must use the same compression dictionary, " + file_name +
                                  " uses a different one");
    }
  }

  /**
   * Writes the value store properties, followed by the values and the compression dictionary
   * (see WriteCompressionDictionary), both written by the caller.
   */
  void WriteHeader(std::ostream& stream) const {
    const SpecializedValueStoreProperties specialized_properties{
        .compression_prefix = compression_prefix_, .compression_dictionary_size = compression_dictionary_.size()};
    const ValueStoreProperties properties(0, compression_dictionary_.size() + values_buffer_size_, number_of_values_,
                                          number_of_unique_values_, compression_, specialized_properties.ToJson());

    properties.WriteAsJsonV2(stream);
    TRACE("Wrote JSON header, stream at %d", stream.tellp());
  }

  /** Writes the compression dictionary, after the values */
  void WriteCompressionDictionary(std::ostream& stream) const {
    stream.write(compression_dictionary_.data(), static_cast<std::streamsize>(compression_dictionary_.size()));
  }
};

class JsonValueStoreMinimizationBase : public JsonValueStoreBase {
 public:
  explicit JsonValueStoreMinimizationBase(const keyvi::util::parameters_t& parameters)
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
      : hash_(keyvi::util::mapGetMemory(parameters, MEMORY_LIMIT_KEY, DEFAULT_MEMORY_LIMIT_VALUE_STORE)) {
    temporary_directory_ = keyvi::util::mapGetTemporaryPath(parameters);

    temporary_directory_ /= boost::filesystem::unique_path("dictionary-fsa-json_value_store_v2-%%%%-%%%%-%%%%-%%%%");
    boost::filesystem::create_directory(temporary_directory_);
    // use memory limit as an indicator for the external memory chunksize
    const size_t external_memory_chunk_size =
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
        keyvi::util::mapGetMemory(parameters, MEMORY_LIMIT_KEY, DEFAULT_MEMORY_LIMIT_VALUE_STORE);

    TRACE("External Memory chunk size: %d", external_memory_chunk_size);

    values_extern_ =
        std::make_unique<MemoryMapManager>(external_memory_chunk_size, temporary_directory_, "json_values_filebuffer");
  }

  ~JsonValueStoreMinimizationBase() { boost::filesystem::remove_all(temporary_directory_); }

  JsonValueStoreMinimizationBase& operator=(JsonValueStoreMinimizationBase const&) = delete;
  JsonValueStoreMinimizationBase(const JsonValueStoreMinimizationBase& that) = delete;
  JsonValueStoreMinimizationBase& operator=(JsonValueStoreMinimizationBase&&) = delete;
  JsonValueStoreMinimizationBase(JsonValueStoreMinimizationBase&&) = delete;

  /**
   * Close the value store, so no more updates;
   */
  void CloseFeeding() {
    values_extern_->Persist();
    // free up memory from hashtable
    hash_.Clear();
  }

 protected:
  boost::filesystem::path temporary_directory_;
  std::unique_ptr<MemoryMapManager> values_extern_;
  LeastRecentlyUsedGenerationsCache<RawPointer<>> hash_;
};

/**
 * Value store where the value is a json object.
 */
class JsonValueStore final : public JsonValueStoreMinimizationBase {
 public:
  explicit JsonValueStore(const keyvi::util::parameters_t& parameters = keyvi::util::parameters_t())
      : JsonValueStoreMinimizationBase(parameters) {
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
    minimize_ = keyvi::util::mapGetBool(parameters, MINIMIZATION_KEY, true);
    const auto float_mode = keyvi::util::mapGet<std::string>(parameters, SINGLE_PRECISION_FLOAT_KEY, {});
    // NOLINTEND(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)

    if (float_mode == "single") {
      single_precision_float_ = true;
    }

    CreateCompressor(parameters);
    compresses_ = compressor_->GetCompressionAlgorithm() != compression::CompressionAlgorithm::NO_COMPRESSION;
  }

  /**
   * Simple implementation of a value store for json values:
   * every value is encoded as msgpack and compressed with the single configured compressor.
   *
   * The compression is stored once in the value store properties, values are stored without
   * the compression code prefix.
   */
  uint64_t AddValue(const value_t& value, bool* no_minimization) {
    msgpack_buffer_.clear();
    keyvi::util::JsonStringToMsgPack(value, &msgpack_buffer_, single_precision_float_);

    bool uncompressed = true;
    const char* data = msgpack_buffer_.data();
    size_t size = msgpack_buffer_.size();

    // compression makes short values larger: compress longer values only and keep the compressed value if smaller
    if (compresses_ && size > ALWAYS_UNCOMPRESSED_MAX_SIZE) {
      compressor_->Compress(&string_buffer_, data, size);
      if (string_buffer_.size() < size) {
        uncompressed = false;
        data = string_buffer_.data();
        size = string_buffer_.size();
      }
    }

    ++number_of_values_;

    if (!minimize_) {
      TRACE("Minimization is turned off.");
      *no_minimization = true;
      return CreateNewValue(data, size, uncompressed);
    }

    const RawPointerForCompareFlagged<MemoryMapManager> stp(data, size, uncompressed, values_extern_.get());
    const RawPointer<> existing = hash_.Get(stp);

    if (!existing.IsEmpty()) {
      // found the same value again, minimize
      TRACE("Minimized value");
      return existing.GetOffset();
    }  // else persist string value

    *no_minimization = true;
    TRACE("New unique value");
    ++number_of_unique_values_;

    const uint64_t offset = CreateNewValue(data, size, uncompressed);

    TRACE("add value to hash at %d, length %d", offset, size);
    hash_.Add(RawPointer<>(offset, stp.GetHashcode(), size));

    return offset;
  }

  void Write(std::ostream& stream) {
    WriteHeader(stream);
    values_extern_->Write(stream, values_buffer_size_);
    WriteCompressionDictionary(stream);
  }

  [[nodiscard]] uint64_t GetFileVersionMin() const {
    return std::max(FILE_VERSION_MIN, compressor_->GetFileVersionMin());
  }

 private:
  // the one and only compressor used for all values
  std::unique_ptr<compression::CompressionStrategy> compressor_;
  bool single_precision_float_ = false;
  bool minimize_ = true;
  // false for an uncompressed ("raw") store
  bool compresses_ = false;

  compression::buffer_t string_buffer_;
  msgpack::sbuffer msgpack_buffer_;

  /**
   * Creates the compressor by its user facing name (e.g. "zlib", "zstd"), the name is stored in the value store
   * properties, see CompressionAlgorithmFromName.
   */
  void CreateCompressor(const keyvi::util::parameters_t& parameters) {
    // NOLINTBEGIN(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
    const auto name = keyvi::util::mapGet<std::string>(parameters, COMPRESSION_KEY, {});
    // NOLINTEND(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)

    if (boost::algorithm::to_lower_copy(name) == compression::ZstdDictCompressionStrategy::NAME) {
      // binary, not converted
      const auto dictionary = parameters.find(COMPRESSION_DICTIONARY_KEY);
      if (dictionary == parameters.end() || dictionary->second.empty()) {
        throw std::invalid_argument(std::string("compression ") + compression::ZstdDictCompressionStrategy::NAME +
                                    " requires the parameter " + COMPRESSION_DICTIONARY_KEY);
      }
      compression_dictionary_ = dictionary->second;
      compressor_ = std::make_unique<compression::ZstdDictCompressionStrategy>(compression_dictionary_);
      compression_ = compressor_->name();
      compression_prefix_ = compressor_->GetFramePrefix();
      return;
    }

    compressor_.reset(compression::compression_strategy(name));
    compression_ = compressor_->name();

    // the compression is stored once for all values, so the format's own framing is not needed:
    // zlib: header and checksum, zstd: magic number (stored as compression prefix)
    if (compression_ == ZLIB_COMPRESSION_NAME) {
      compressor_ = std::make_unique<compression::ZlibDeflateCompressionStrategy>();
    } else if (compression_ == ZSTD_COMPRESSION_NAME) {
      compressor_ = std::make_unique<compression::ZstdMagiclessCompressionStrategy>();
    }
    compression_prefix_ = compressor_->GetFramePrefix();
  }

  uint64_t CreateNewValue(const char* data, const size_t size, const bool uncompressed) {
    const auto offset = static_cast<uint64_t>(values_buffer_size_);
    size_t length = 0;

    keyvi::util::encodeFlaggedVarInt(size, uncompressed, values_extern_.get(), &length);
    values_buffer_size_ += length;
    values_extern_->Append(data, size);
    values_buffer_size_ += size;

    return offset;
  }
};

/**
 * Merger for JsonValueStore, all inputs must be of type JSON_V2 and use the same compression.
 */
class JsonValueStoreMerge final : public JsonValueStoreMinimizationBase {
 public:
  explicit JsonValueStoreMerge(const keyvi::util::parameters_t& parameters = keyvi::util::parameters_t())
      : JsonValueStoreMinimizationBase(parameters) {}
  explicit JsonValueStoreMerge(const std::vector<std::string>& inputFiles,
                               const keyvi::util::parameters_t& parameters = keyvi::util::parameters_t())
      : JsonValueStoreMinimizationBase(parameters) {
    for (const auto& file_name : inputFiles) {
      const DictionaryProperties dictionary_properties = DictionaryProperties::FromFile(file_name);
      CheckCompression(file_name, dictionary_properties.GetValueStoreProperties());
      file_version_min_ = std::max(file_version_min_, dictionary_properties.GetVersion());
    }
  }

  uint64_t AddValueMerge(const char* payload, uint64_t fsa_value, bool* no_minimization) {
    ++number_of_values_;
    size_t buffer_size = 0;
    bool uncompressed = false;

    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const char* full_buf = payload + fsa_value;
    const char* buf_ptr = keyvi::util::decodeFlaggedVarIntString(full_buf, &buffer_size, &uncompressed);

    const RawPointerForCompareFlagged<MemoryMapManager> stp(buf_ptr, buffer_size, uncompressed, values_extern_.get());
    const RawPointer<> existing = hash_.Get(stp);

    if (!existing.IsEmpty()) {
      // found the same value again, minimize
      TRACE("Minimized value");
      return existing.GetOffset();
    }  // else persist string value

    *no_minimization = true;
    TRACE("New unique value");
    ++number_of_unique_values_;

    const auto offset = static_cast<uint64_t>(values_buffer_size_);
    const size_t full_buf_size = (buf_ptr - full_buf) + buffer_size;

    values_extern_->Append(full_buf, full_buf_size);
    values_buffer_size_ += full_buf_size;

    hash_.Add(RawPointer<>(offset, stp.GetHashcode(), buffer_size));

    return offset;
  }

  void Write(std::ostream& stream) {
    WriteHeader(stream);
    values_extern_->Write(stream, values_buffer_size_);
    WriteCompressionDictionary(stream);
  }

  [[nodiscard]] uint64_t GetFileVersionMin() const { return file_version_min_; }

 private:
  uint64_t file_version_min_ = FILE_VERSION_MIN;
};

class JsonValueStoreAppendMerge final : public JsonValueStoreBase {
 public:
  explicit JsonValueStoreAppendMerge(const keyvi::util::parameters_t& /* parameters */ = keyvi::util::parameters_t()) {}

  explicit JsonValueStoreAppendMerge(const std::vector<std::string>& inputFiles,
                                     const keyvi::util::parameters_t& /* parameters */ = keyvi::util::parameters_t())
      : input_files_(inputFiles) {
    for (const auto& file_name : inputFiles) {
      properties_.push_back(DictionaryProperties::FromFile(file_name));
      CheckCompression(file_name, properties_.back().GetValueStoreProperties());

      offsets_.push_back(values_buffer_size_);
      number_of_values_ += properties_.back().GetValueStoreProperties().GetNumberOfValues();
      number_of_unique_values_ += properties_.back().GetValueStoreProperties().GetNumberOfUniqueValues();
      // the compression dictionary (the same for all inputs) is stored once
      values_buffer_size_ += properties_.back().GetValueStoreProperties().GetSize() - compression_dictionary_.size();
      file_version_min_ = std::max(file_version_min_, properties_.back().GetVersion());
    }
  }

  [[nodiscard]] uint64_t AddValueAppendMerge(size_t fileIndex, uint64_t oldIndex) const {
    return offsets_[fileIndex] + oldIndex;
  }

  void CloseFeeding() {}

  void Write(std::ostream& stream) {
    WriteHeader(stream);

    for (size_t i = 0; i < input_files_.size(); ++i) {
      // the values without the compression dictionary
      CopyValueStorePayload(input_files_[i], properties_[i].GetValueStoreProperties(), &stream,
                            compression_dictionary_.size());
    }
    WriteCompressionDictionary(stream);
  }

  [[nodiscard]] uint64_t GetFileVersionMin() const { return file_version_min_; }

 private:
  std::vector<std::string> input_files_;
  std::vector<DictionaryProperties> properties_;
  std::vector<size_t> offsets_;
  uint64_t file_version_min_ = FILE_VERSION_MIN;
};

class JsonValueStoreReader final : public IValueStoreReader {
 public:
  using IValueStoreReader::IValueStoreReader;

  JsonValueStoreReader(boost::interprocess::file_mapping* file_mapping, const ValueStoreProperties& properties,
                       loading_strategy_types loading_strategy = loading_strategy_types::lazy)
      : IValueStoreReader(file_mapping, properties),
        compression_algorithm_(CompressionAlgorithmFromName(properties.GetCompression())) {
    TRACE("JsonValueStoreReader construct");

    const SpecializedValueStoreProperties specialized_properties =
        SpecializedValueStoreProperties::FromValueStoreProperties(properties);
    compression_prefix_ = specialized_properties.compression_prefix;

    const bool uses_dictionary = compression_algorithm_ == compression::CompressionAlgorithm::ZSTD_DICT_COMPRESSION;
    if (!uses_dictionary) {
      decompressor_ = compression::decompressor_by_code(compression_algorithm_);
    }

    // the prefix is given by the compression: the zstd1 magic number for zstd and zstd_dict, none for the others
    std::string expected_prefix;
    if (compression_algorithm_ == compression::CompressionAlgorithm::ZSTD_MAGICLESS) {
      expected_prefix = compression::ZstdMagiclessCompressionStrategy::FramePrefix();
    } else if (uses_dictionary) {
      expected_prefix = compression::ZstdDictCompressionStrategy::FramePrefix();
    }
    if (compression_prefix_ != expected_prefix) {
      throw std::invalid_argument("unsupported compression prefix for compression " + properties.GetCompression());
    }

    const boost::interprocess::map_options_t map_options =
        internal::MemoryMapFlags::ValuesGetMemoryMapOptions(loading_strategy);

    strings_region_ = std::make_unique<boost::interprocess::mapped_region>(
        *file_mapping, boost::interprocess::read_only,
        static_cast<boost::interprocess::offset_t>(properties.GetOffset()), properties.GetSize(), nullptr, map_options);

    const auto advise = internal::MemoryMapFlags::ValuesGetMemoryMapAdvices(loading_strategy);

    strings_region_->advise(advise);

    strings_ = static_cast<const char*>(strings_region_->get_address());

    // the compression dictionary is stored at the end of the payload, after the values
    if (uses_dictionary) {
      const size_t dictionary_size = specialized_properties.compression_dictionary_size;
      if (dictionary_size == 0) {
        throw std::invalid_argument("file is corrupt: compression dictionary missing");
      }
      dictionary_decompressor_ = std::make_unique<compression::ZstdDictCompressionStrategy>(
          // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
          std::string(strings_ + properties.GetSize() - dictionary_size, dictionary_size));
    }
  }

  [[nodiscard]] value_store_t GetValueStoreType() const override { return value_store_t::JSON_V2; }

  [[nodiscard]] attributes_t GetValueAsAttributeVector(uint64_t fsa_value) const override {
    attributes_t attributes(new attributes_raw_t());

    (*attributes)["value"] = GetRawValueAsString(fsa_value);
    return attributes;
  }

  /**
   * Returns the value in the same format as JsonValueStore: prefixed with the compression code,
   * so that it can be decoded without knowing the value store (e.g. by Match).
   *
   * Raw values are passed around (e.g. serialized matches), for zstd a standard zstd value is returned,
   * which can be decoded by older versions, too.
   */
  [[nodiscard]] std::string GetRawValueAsString(uint64_t fsa_value) const override {
    size_t value_size = 0;
    bool uncompressed = false;
    const char* value_ptr = keyvi::util::decodeFlaggedVarIntString(
        strings_ + fsa_value, &value_size, &uncompressed);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)

    // the compression dictionary is not part of the raw value, decompress
    if (!uncompressed && dictionary_decompressor_) {
      return static_cast<char>(compression::CompressionAlgorithm::NO_COMPRESSION) + Decompress(value_ptr, value_size);
    }

    std::string raw_value;
    if (uncompressed) {
      raw_value.reserve(value_size + 1);
      raw_value.push_back(static_cast<char>(compression::CompressionAlgorithm::NO_COMPRESSION));
    } else if (compression_algorithm_ == compression::CompressionAlgorithm::ZSTD_MAGICLESS) {
      // complete the zstd frame with the prefix
      raw_value.reserve(value_size + compression_prefix_.size() + 1);
      raw_value.push_back(static_cast<char>(compression::CompressionAlgorithm::ZSTD_COMPRESSION));
      raw_value.append(compression_prefix_);
    } else {
      raw_value.reserve(value_size + 1);
      raw_value.push_back(static_cast<char>(compression_algorithm_));
    }
    raw_value.append(value_ptr, value_size);
    return raw_value;
  }

  [[nodiscard]] std::string GetMsgPackedValueAsString(
      uint64_t fsa_value, const compression::CompressionAlgorithm compression_algorithm =
                              compression::CompressionAlgorithm::NO_COMPRESSION) const override {
    size_t value_size = 0;
    bool uncompressed = false;
    const char* value_ptr = keyvi::util::decodeFlaggedVarIntString(
        strings_ + fsa_value, &value_size, &uncompressed);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)

    // stored uncompressed: compress directly from the mapped value, no need for an intermediate copy
    if (uncompressed) {
      if (compression_algorithm == compression::CompressionAlgorithm::NO_COMPRESSION) {
        return {value_ptr, value_size};
      }
      return compression::cached_compression_strategy_by_code(compression_algorithm)->Compress(value_ptr, value_size);
    }

    if (compression_algorithm == compression_algorithm_) {
      return {value_ptr, value_size};
    }

    // a complete zstd frame: prepend the prefix, no need to recompress
    if (compression_algorithm == compression::CompressionAlgorithm::ZSTD_COMPRESSION &&
        compression_algorithm_ == compression::CompressionAlgorithm::ZSTD_MAGICLESS) {
      std::string frame;
      frame.reserve(compression_prefix_.size() + value_size);
      frame.append(compression_prefix_).append(value_ptr, value_size);
      return frame;
    }

    // not const: allows to move (or elide) it on return
    std::string msgpacked_value = Decompress(value_ptr, value_size);

    if (compression_algorithm == compression::CompressionAlgorithm::NO_COMPRESSION) {
      return msgpacked_value;
    }

    // recompress
    return compression::cached_compression_strategy_by_code(compression_algorithm)->Compress(msgpacked_value);
  }

  [[nodiscard]] std::string GetValueAsString(uint64_t fsa_value) const override {
    TRACE("JsonValueStoreReader GetValueAsString");
    size_t value_size = 0;
    bool uncompressed = false;
    const char* value_ptr = keyvi::util::decodeFlaggedVarIntString(
        strings_ + fsa_value, &value_size, &uncompressed);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)

    if (uncompressed) {
      return keyvi::util::MsgpackToJson(value_ptr, value_size);
    }

    const std::string msgpacked_value = Decompress(value_ptr, value_size);
    return keyvi::util::MsgpackToJson(msgpacked_value.data(), msgpacked_value.size());
  }

 private:
  std::unique_ptr<boost::interprocess::mapped_region> strings_region_;
  const char* strings_ = nullptr;
  // all values use the same compression, stored in the value store properties
  compression::CompressionAlgorithm compression_algorithm_;
  compression::decompress_func_t decompressor_ = nullptr;
  // the decompressor for zstd_dict, holds the compression dictionary
  std::unique_ptr<compression::CompressionStrategy> dictionary_decompressor_;
  // bytes left out at the start of every value (the zstd magic number), see SpecializedValueStoreProperties
  std::string compression_prefix_;

  [[nodiscard]] std::string Decompress(const char* value_ptr, const size_t value_size) const {
    if (dictionary_decompressor_) {
      return dictionary_decompressor_->Decompress(value_ptr, value_size);
    }
    return decompressor_(value_ptr, value_size);
  }

  [[nodiscard]] const char* GetValueStorePayload() const override { return strings_; }
};

}  // namespace keyvi::dictionary::fsa::internal::v2

namespace keyvi::dictionary::fsa::internal {

template <>
struct ValueStoreComponents<value_store_t::JSON_V2> {
  using value_store_writer_t = v2::JsonValueStore;
  using value_store_reader_t = v2::JsonValueStoreReader;
  using value_store_merger_t = v2::JsonValueStoreMerge;
  using value_store_append_merger_t = v2::JsonValueStoreAppendMerge;
};

}  // namespace keyvi::dictionary::fsa::internal

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_STORE_H_
