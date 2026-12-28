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

#ifndef KEYVI_COMPRESSION_ZSTD_DICT_COMPRESSION_STRATEGY_H_
#define KEYVI_COMPRESSION_ZSTD_DICT_COMPRESSION_STRATEGY_H_

// ZSTD_createDDict_byReference is part of the experimental API, the section of zstd.h is included separately, even if
// zstd.h has been included before
#ifndef ZSTD_STATIC_LINKING_ONLY
#define ZSTD_STATIC_LINKING_ONLY
#endif
#include <zstd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

#include "keyvi/compression/compression_algorithm.h"
#include "keyvi/compression/compression_strategy.h"
#include "keyvi/compression/zstd_magicless_compression_strategy.h"

namespace keyvi::compression {

#ifndef ZSTD_DEFAULT_CLEVEL
constexpr int DEFAULT_ZSTD_COMPRESSION_LEVEL = 3;
#else
constexpr int DEFAULT_ZSTD_COMPRESSION_LEVEL = ZSTD_DEFAULT_CLEVEL;
#endif

/**
 * zstd dictionary compression, frames without the 4 byte magic number and the 4 byte dictionary id: meant for value
 * stores that store the dictionary and the magic number (as compression prefix) once instead of per value.
 *
 * The compression dictionary is created on first use, a reader only creates the decompression dictionary.
 */
struct ZstdDictCompressionStrategy final : public CompressionStrategy {
  static constexpr const char* NAME = "zstd_dict";

  /** for compression and decompression, keeps the dictionary to create the compression dictionary */
  explicit ZstdDictCompressionStrategy(std::string dictionary)
      : dictionary_(std::move(dictionary)),
        ddict_(CreateDecompressionDictionary(dictionary_.data(), dictionary_.size())) {}

  /**
   * for decompression only (readers), references the dictionary (e.g. memory mapped), which must outlive the strategy
   */
  ZstdDictCompressionStrategy(const char* dictionary, const size_t size)
      : ddict_(CreateDecompressionDictionary(dictionary, size)) {}

  // the decompression dictionary references the dictionary
  ZstdDictCompressionStrategy(const ZstdDictCompressionStrategy&) = delete;
  ZstdDictCompressionStrategy& operator=(const ZstdDictCompressionStrategy&) = delete;
  ZstdDictCompressionStrategy(ZstdDictCompressionStrategy&&) = delete;
  ZstdDictCompressionStrategy& operator=(ZstdDictCompressionStrategy&&) = delete;
  ~ZstdDictCompressionStrategy() override = default;

  void DoCompress(buffer_t* buffer, size_t offset, const char* raw, size_t raw_size) override {
    if (!cctx_) {
      if (dictionary_.empty()) {
        throw std::logic_error("zstd dict compression strategy created for decompression only");
      }
      InitializeCompression();
    }

    size_t output_length = ZSTD_compressBound(raw_size);
    buffer->resize(output_length + offset);

    // a standard frame without dictionary id, the magic number is removed afterwards
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    char* frame = buffer->data() + offset;
    output_length = ZSTD_compress2(cctx_.get(), frame, output_length, raw, raw_size);
    if (ZSTD_isError(output_length) != 0U) {  // GCOVR_EXCL_BR_LINE
      // GCOVR_EXCL_START
      throw std::runtime_error(std::string("zstd dict compression failed: ") + ZSTD_getErrorName(output_length));
      // GCOVR_EXCL_STOP
    }
    buffer->resize(offset + ZstdMagiclessFrame::RemovePrefix(frame, output_length, "zstd dict"));
  }

  std::string Decompress(const char* data, const size_t size) const override {
    return ZstdMagiclessFrame::Decompress(
        data, size, [this](const char* frame, const size_t frame_size) { return DecompressFrame(frame, frame_size); });
  }

  [[nodiscard]] CompressionAlgorithm GetCompressionAlgorithm() const override { return ZSTD_DICT_COMPRESSION; }

  [[nodiscard]] std::string name() const override { return NAME; }

  [[nodiscard]] uint64_t GetFileVersionMin() const override { return 4; }

  static std::string FramePrefix() { return ZstdMagiclessFrame::Prefix(); }

  [[nodiscard]] std::string GetFramePrefix() const override { return FramePrefix(); }

 private:
  std::string dictionary_;
  std::unique_ptr<ZSTD_DDict, decltype(&ZSTD_freeDDict)> ddict_;
  std::unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> cctx_{nullptr, &ZSTD_freeCCtx};
  std::unique_ptr<ZSTD_CDict, decltype(&ZSTD_freeCDict)> cdict_{nullptr, &ZSTD_freeCDict};

  static std::unique_ptr<ZSTD_DDict, decltype(&ZSTD_freeDDict)> CreateDecompressionDictionary(const char* dictionary,
                                                                                              const size_t size) {
    // references the dictionary instead of copying it, only the decoding tables are allocated
    std::unique_ptr<ZSTD_DDict, decltype(&ZSTD_freeDDict)> ddict(ZSTD_createDDict_byReference(dictionary, size),
                                                                 &ZSTD_freeDDict);
    if (!ddict) {                                              // GCOVR_EXCL_BR_LINE
      throw std::invalid_argument("invalid zstd dictionary");  // GCOVR_EXCL_LINE
    }
    return ddict;
  }

  std::string DecompressFrame(const char* frame, const size_t size) const {
    // unsigned long long: the sentinel values do not fit into size_t on 32 bit platforms
    const unsigned long long content_size = ZSTD_getFrameContentSize(frame, size);  // NOLINT(runtime/int)
    if (content_size == ZSTD_CONTENTSIZE_UNKNOWN || content_size == ZSTD_CONTENTSIZE_ERROR) {
      throw std::runtime_error("zstd dict decompression failed: unable to determine content size");
    }

    std::string uncompressed;
    uncompressed.resize(content_size);
    const size_t result = ZSTD_decompress_usingDDict(GetDecompressionContext(), uncompressed.data(),
                                                     uncompressed.size(), frame, size, ddict_.get());
    if (ZSTD_isError(result) != 0U) {
      throw std::runtime_error(std::string("zstd dict decompression failed: ") + ZSTD_getErrorName(result));
    }
    if (result != uncompressed.size()) {                                          // GCOVR_EXCL_BR_LINE
      throw std::runtime_error("zstd dict decompression failed: size mismatch");  // GCOVR_EXCL_LINE
    }
    return uncompressed;
  }

  /** creates the compression context, the parameters stick for all values */
  void InitializeCompression() {
    cctx_.reset(ZSTD_createCCtx());
    cdict_.reset(ZSTD_createCDict(dictionary_.data(), dictionary_.size(), DEFAULT_ZSTD_COMPRESSION_LEVEL));
    if (!cctx_ || !cdict_ ||                                                              // GCOVR_EXCL_BR_LINE
        ZSTD_isError(ZSTD_CCtx_refCDict(cctx_.get(), cdict_.get())) != 0U ||              // GCOVR_EXCL_BR_LINE
        ZSTD_isError(ZSTD_CCtx_setParameter(cctx_.get(), ZSTD_c_dictIDFlag, 0)) != 0U) {  // GCOVR_EXCL_BR_LINE
      cctx_.reset();                                                                      // GCOVR_EXCL_LINE
      throw std::runtime_error("failed to initialize zstd dictionary compression");       // GCOVR_EXCL_LINE
    }
  }

  /** decompression context per thread, readers are shared between threads, the DDict is read-only */
  static ZSTD_DCtx* GetDecompressionContext() {
    thread_local const std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> dctx(ZSTD_createDCtx(), &ZSTD_freeDCtx);
    if (!dctx) {                                                            // GCOVR_EXCL_BR_LINE
      throw std::runtime_error("failed to initialize zstd decompression");  // GCOVR_EXCL_LINE
    }
    return dctx.get();
  }
};

}  // namespace keyvi::compression

#endif  // KEYVI_COMPRESSION_ZSTD_DICT_COMPRESSION_STRATEGY_H_
