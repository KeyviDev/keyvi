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
 * zstd_compression_strategy.h
 *
 *  Created on: September 10, 2016
 *      Author: Hendrik Muhs<hendrik.muhs@gmail.com>
 */

#ifndef KEYVI_COMPRESSION_ZSTD_COMPRESSION_STRATEGY_H_
#define KEYVI_COMPRESSION_ZSTD_COMPRESSION_STRATEGY_H_

// only the stable zstd API is used, no ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>

#include "keyvi/dictionary/fsa/internal/constants.h"

#ifndef ZSTD_DEFAULT_CLEVEL

/*-=====  Pre-defined compression levels  =====-*/
#define ZSTD_DEFAULT_CLEVEL 3
#define ZSTD_MAX_CLEVEL 22
#endif

#include "keyvi/compression/compression_algorithm.h"
#include "keyvi/compression/compression_strategy.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace compression {

/** A compression strategy that wraps zstd. */
struct ZstdCompressionStrategy final : public CompressionStrategy {
  explicit ZstdCompressionStrategy(int compression_level = ZSTD_DEFAULT_CLEVEL)
      : compression_level_(compression_level), cctx_(ZSTD_createCCtx()) {
    if (cctx_ == nullptr) {    // GCOVR_EXCL_BR_LINE
      throw std::bad_alloc();  // GCOVR_EXCL_LINE
    }
  }

  ~ZstdCompressionStrategy() override { ZSTD_freeCCtx(cctx_); }

  ZstdCompressionStrategy(const ZstdCompressionStrategy&) = delete;
  ZstdCompressionStrategy& operator=(const ZstdCompressionStrategy&) = delete;
  ZstdCompressionStrategy(ZstdCompressionStrategy&&) = delete;
  ZstdCompressionStrategy& operator=(ZstdCompressionStrategy&&) = delete;

  void DoCompress(buffer_t* buffer, size_t offset, const char* raw, size_t raw_size) override {
    size_t output_length = ZSTD_compressBound(raw_size);
    buffer->resize(output_length + offset);

    // same output as ZSTD_compress, but reuses the compression context instead of creating one per call
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    output_length = ZSTD_compressCCtx(cctx_, buffer->data() + offset, output_length, raw, raw_size, compression_level_);
    if (ZSTD_isError(output_length) != 0U) {  // GCOVR_EXCL_BR_LINE
      // GCOVR_EXCL_START
      throw std::runtime_error(std::string("zstd compression failed: ") + ZSTD_getErrorName(output_length));
      // GCOVR_EXCL_STOP
    }
    buffer->resize(output_length + offset);
  }

  std::string Decompress(const char* data, const size_t size) const override { return DoDecompress(data, size); }

  static std::string DoDecompress(const char* data, const size_t size) {
    const unsigned long long content_size = ZSTD_getFrameContentSize(data, size);  // NOLINT(runtime/int)
    if (content_size == ZSTD_CONTENTSIZE_UNKNOWN || content_size == ZSTD_CONTENTSIZE_ERROR) {
      throw std::runtime_error("zstd decompression failed: unable to determine content size");
    }

    std::string uncompressed;
    uncompressed.resize(content_size);

    // reuses the decompression context, ZSTD_decompress would create one per call
    const size_t result =
        ZSTD_decompressDCtx(GetDecompressionContext(), uncompressed.data(), uncompressed.size(), data, size);
    if (ZSTD_isError(result) != 0U) {
      throw std::runtime_error(std::string("zstd decompression failed: ") + ZSTD_getErrorName(result));
    }
    if (result != uncompressed.size()) {                                               // GCOVR_EXCL_BR_LINE
      throw std::runtime_error("zstd decompression failed: unexpected content size");  // GCOVR_EXCL_LINE
    }

    return uncompressed;
  }

  [[nodiscard]] CompressionAlgorithm GetCompressionAlgorithm() const override { return ZSTD_COMPRESSION; }

  [[nodiscard]] std::string name() const override { return "zstd"; }

  [[nodiscard]] uint64_t GetFileVersionMin() const override { return 3; }

 private:
  int compression_level_;
  ZSTD_CCtx* cctx_;

  /** decompression context per thread, readers are shared between threads */
  static ZSTD_DCtx* GetDecompressionContext() {
    thread_local const std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> dctx(ZSTD_createDCtx(), &ZSTD_freeDCtx);
    if (!dctx) {                                                            // GCOVR_EXCL_BR_LINE
      throw std::runtime_error("failed to initialize zstd decompression");  // GCOVR_EXCL_LINE
    }
    return dctx.get();
  }
};

} /* namespace compression */
} /* namespace keyvi */

#endif  // KEYVI_COMPRESSION_ZSTD_COMPRESSION_STRATEGY_H_
