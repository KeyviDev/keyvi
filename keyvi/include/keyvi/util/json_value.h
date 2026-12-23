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
 * json_value.h
 *
 *  Created on: Dec 8, 2015
 *      Author: hendrik
 */

#ifndef KEYVI_UTIL_JSON_VALUE_H_
#define KEYVI_UTIL_JSON_VALUE_H_

#include <cstddef>
#include <functional>
#include <string>

#include "keyvi/compression/compression_algorithm.h"
#include "keyvi/compression/compression_selector.h"
#include "keyvi/compression/compression_strategy.h"
#include "keyvi/compression/snappy_compression_strategy.h"
#include "keyvi/util/msgpack_util.h"
#include "msgpack.hpp"
#include "msgpack/v3/unpack.hpp"
#include "rapidjson/document.h"
#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace util {

inline std::string MsgpackToJson(const char* data, const size_t size) {
  msgpack::object_handle doc;
  msgpack::unpack(doc, data, size);

  rapidjson::StringBuffer buffer;
  rapidjson::Writer<rapidjson::StringBuffer, rapidjson::UTF8<>, rapidjson::UTF8<>, rapidjson::CrtAllocator,
                    rapidjson::kWriteNanAndInfFlag>
      writer(buffer);
  MsgPackDump(&writer, doc.get());
  return buffer.GetString();
}

/** Decompresses (if needed) and decodes a json value stored in a JsonValueStore. */
inline std::string DecodeJsonValue(const char* data, const size_t size) {
  const auto algorithm = static_cast<compression::CompressionAlgorithm>(
      data[0]);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)

  if (algorithm == compression::CompressionAlgorithm::NO_COMPRESSION) {
    return MsgpackToJson(data + 1, size - 1);  // NOLINT(cppcoreguidelines-pro-bounds-pointer-arithmetic)
  }

  const std::string decompressed = compression::decompress(data, size);
  return MsgpackToJson(decompressed.data(), decompressed.size());
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
inline void EncodeJsonValue(const std::function<void(compression::buffer_t*, const char*, size_t)>& long_compress,
                            const std::function<void(compression::buffer_t*, const char*, size_t)>& short_compress,
                            msgpack::sbuffer* msgpack_buffer, compression::buffer_t* buffer,
                            const std::string& raw_value, bool single_precision_float = false,
                            size_t compression_threshold = 32) {
  msgpack_buffer->clear();

  JsonStringToMsgPack(raw_value, msgpack_buffer, single_precision_float);
  // compression
  if (msgpack_buffer->size() > compression_threshold) {
    long_compress(buffer, msgpack_buffer->data(), msgpack_buffer->size());
  } else {
    short_compress(buffer, msgpack_buffer->data(), msgpack_buffer->size());
  }
}

/**
 * Encodes @p raw_value with msgpack and compresses it, if it is longer than
 * the specified threshold.
 *
 * @note This is a default implementation that uses snappy for string longer
 *       than 32 characters.
 */
inline std::string EncodeJsonValue(const std::string& raw_value, bool single_precision_float = false,
                                   size_t compression_threshold = 32) {
  msgpack::sbuffer msgpack_buffer;
  compression::buffer_t buffer;

  compression::SnappyCompressionStrategy snappy_compressor;
  compression::RawCompressionStrategy raw_compressor;

  EncodeJsonValue([&snappy_compressor](compression::buffer_t* out, const char* data,
                                       size_t data_size) { snappy_compressor.CompressWithCode(out, data, data_size); },
                  [&raw_compressor](compression::buffer_t* out, const char* data, size_t data_size) {
                    raw_compressor.CompressWithCode(out, data, data_size);
                  },
                  &msgpack_buffer, &buffer, raw_value, single_precision_float, compression_threshold);
  return std::string(reinterpret_cast<char*>(buffer.data()), buffer.size());
}

} /* namespace util */
} /* namespace keyvi */

#endif  // KEYVI_UTIL_JSON_VALUE_H_
