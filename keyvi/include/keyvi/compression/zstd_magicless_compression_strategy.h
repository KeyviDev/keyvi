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

#ifndef KEYVI_COMPRESSION_ZSTD_MAGICLESS_COMPRESSION_STRATEGY_H_
#define KEYVI_COMPRESSION_ZSTD_MAGICLESS_COMPRESSION_STRATEGY_H_

// only the stable zstd API is used, no ZSTD_STATIC_LINKING_ONLY
#include <zstd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>

#include "keyvi/compression/compression_algorithm.h"
#include "keyvi/compression/compression_strategy.h"
#include "keyvi/compression/zstd_compression_strategy.h"

namespace keyvi::compression {

/**
 * Frames without the 4 byte magic number, shared by the zstd strategies that store the magic number once (as
 * compression prefix) instead of per value.
 */
struct ZstdMagiclessFrame {
  /**
   * The magic number of the zstd1 frame format (0xFD2FB528, little endian), the bytes left out of every frame.
   *
   * Intentionally a constant and not ZSTD_MAGICNUMBER: compression verifies that the frames written by the linked
   * zstd library start with it and fails otherwise, a different frame format must be introduced explicitly.
   */
  static std::string Prefix() { return {"\x28\xb5\x2f\xfd", 4}; }

  static constexpr size_t PREFIX_SIZE = 4;

  /** maximum size of the frame buffer kept per thread for decompression */
  static constexpr size_t MAX_RETAINED_FRAME_BUFFER_SIZE = size_t{1024} * 1024;

  /**
   * Removes the magic number from the frame of the given length, returns the length without it.
   *
   * name: the name of the compression for the error message
   */
  static size_t RemovePrefix(char* frame, const size_t length, const char* name) {
    if (length < PREFIX_SIZE || std::memcmp(frame, Prefix().data(), PREFIX_SIZE) != 0) {  // GCOVR_EXCL_BR_LINE
      // GCOVR_EXCL_START
      throw std::runtime_error(std::string(name) + " compression failed: unexpected frame format");
      // GCOVR_EXCL_STOP
    }
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    std::memmove(frame, frame + PREFIX_SIZE, length - PREFIX_SIZE);
    return length - PREFIX_SIZE;
  }

  /** Puts the magic number back and decompresses the frame with decompress_frame(frame, size). */
  template <typename DecompressFrame>
  static std::string Decompress(const char* data, const size_t size, const DecompressFrame& decompress_frame) {
    // reassemble the frame in a buffer per thread: copying the compressed data is cheap compared to the
    // decompression and faster than streaming prefix and data as 2 chunks
    thread_local std::string frame;

    // keep the buffer for typical values, but do not keep large buffers per thread (also on error)
    // NOLINTNEXTLINE(cppcoreguidelines-special-member-functions,hicpp-special-member-functions)
    struct ReleaseLargeBuffer {
      std::string* buffer;
      ~ReleaseLargeBuffer() {
        if (buffer->capacity() > MAX_RETAINED_FRAME_BUFFER_SIZE) {
          std::string().swap(*buffer);
        }
      }
    } const release_large_buffer{&frame};

    frame.assign(Prefix()).append(data, size);
    return decompress_frame(frame.data(), frame.size());
  }
};

/**
 * zstd without the 4 byte magic number at the start of every frame.
 *
 * Has no name of its own: selected by compression_strategy("zstd", true) for values stored without framing. To
 * decompress with a standard zstd decoder, prepend the magic number (0x28 0xb5 0x2f 0xfd).
 */
struct ZstdMagiclessCompressionStrategy final : public CompressionStrategy {
  explicit ZstdMagiclessCompressionStrategy(int compression_level = ZSTD_DEFAULT_CLEVEL)
      : compression_level_(compression_level), cctx_(ZSTD_createCCtx()) {
    if (cctx_ == nullptr) {    // GCOVR_EXCL_BR_LINE
      throw std::bad_alloc();  // GCOVR_EXCL_LINE
    }
  }

  ~ZstdMagiclessCompressionStrategy() override { ZSTD_freeCCtx(cctx_); }

  ZstdMagiclessCompressionStrategy(const ZstdMagiclessCompressionStrategy&) = delete;
  ZstdMagiclessCompressionStrategy& operator=(const ZstdMagiclessCompressionStrategy&) = delete;
  ZstdMagiclessCompressionStrategy(ZstdMagiclessCompressionStrategy&&) = delete;
  ZstdMagiclessCompressionStrategy& operator=(ZstdMagiclessCompressionStrategy&&) = delete;

  std::string Decompress(const char* data, const size_t size) const override { return DoDecompress(data, size); }

  static std::string DoDecompress(const char* data, const size_t size) {
    return ZstdMagiclessFrame::Decompress(data, size, &ZstdCompressionStrategy::DoDecompress);
  }

  [[nodiscard]] CompressionAlgorithm GetCompressionAlgorithm() const override { return ZSTD_MAGICLESS; }

  [[nodiscard]] std::string name() const override { return "zstd"; }

  [[nodiscard]] uint64_t GetFileVersionMin() const override { return 4; }

  static std::string FramePrefix() { return ZstdMagiclessFrame::Prefix(); }

  [[nodiscard]] std::string GetFramePrefix() const override { return FramePrefix(); }

  void DoCompress(buffer_t* buffer, size_t offset, const char* raw, size_t raw_size) override {
    size_t output_length = ZSTD_compressBound(raw_size);
    buffer->resize(output_length + offset);

    // a standard frame (ZSTD_compressCCtx is faster than ZSTD_compress2 for small values), the magic number is
    // removed afterwards
    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    char* frame = buffer->data() + offset;
    output_length = ZSTD_compressCCtx(cctx_, frame, output_length, raw, raw_size, compression_level_);
    if (ZSTD_isError(output_length) != 0U) {  // GCOVR_EXCL_BR_LINE
      // GCOVR_EXCL_START
      throw std::runtime_error(std::string("zstd magicless compression failed: ") + ZSTD_getErrorName(output_length));
      // GCOVR_EXCL_STOP
    }
    buffer->resize(offset + ZstdMagiclessFrame::RemovePrefix(frame, output_length, "zstd magicless"));
  }

 private:
  int compression_level_;
  ZSTD_CCtx* cctx_;
};

}  // namespace keyvi::compression

#endif  // KEYVI_COMPRESSION_ZSTD_MAGICLESS_COMPRESSION_STRATEGY_H_
