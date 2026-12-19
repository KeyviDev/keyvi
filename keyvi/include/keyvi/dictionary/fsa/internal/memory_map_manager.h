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
 * memory_map_manager.h
 *
 *  Created on: May 8, 2014
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_MEMORY_MAP_MANAGER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_MEMORY_MAP_MANAGER_H_

#include <algorithm>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include <boost/filesystem.hpp>
#include <boost/interprocess/file_mapping.hpp>
#include <boost/interprocess/mapped_region.hpp>

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

/**
 * Exception class, mostly for IO problems (out of space, file handles exhausted)
 */

class memory_map_manager_exception final : public std::runtime_error {
  using std::runtime_error::runtime_error;
};

/***
 * A wrapper around boost memory mapping for writing the buffer in external memory.
 * Chunks the memory across multiple files.
 */
class MemoryMapManager final {
 public:
  MemoryMapManager(const size_t chunk_size, const boost::filesystem::path directory,
                   const boost::filesystem::path filename_pattern)
      : chunk_size_(chunk_size), directory_(directory), filename_pattern_(filename_pattern) {}
  ~MemoryMapManager() = default;

  /* Using GetAdress to read multiple bytes is unsafe as it might be a buffer overflow
   *
   * This API is to check first whether GetAdress is safe to use.
   */
  bool GetAddressQuickTestOk(size_t offset, size_t length) const {
    size_t chunk_offset = offset % chunk_size_;
    return (length <= (chunk_size_ - chunk_offset));
  }

  void* GetAddress(size_t offset) {
    size_t chunk_number = offset / chunk_size_;
    size_t chunk_offset = offset % chunk_size_;

    void* chunk_address = GetChunk(chunk_number);

    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    return static_cast<char*>(chunk_address) + chunk_offset;
  }

  /* Get a buffer as copy.
   *
   * This API is to be used when GetAdress is not safe to use.
   */
  void GetBuffer(const size_t offset, void* buffer, const size_t buffer_length) {
    size_t chunk_number = offset / chunk_size_;
    size_t chunk_offset = offset % chunk_size_;

    size_t first_chunk_size = std::min(buffer_length, chunk_size_ - chunk_offset);
    size_t second_chunk_size = buffer_length - first_chunk_size;

    void* chunk_address = GetChunk(chunk_number);

    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    std::memcpy(buffer, static_cast<char*>(chunk_address) + chunk_offset, first_chunk_size);

    if (second_chunk_size > 0) {
      void* chunk_address_part2 = GetChunk(chunk_number + 1);
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      std::memcpy(static_cast<char*>(buffer) + first_chunk_size, static_cast<const char*>(chunk_address_part2),
                  second_chunk_size);
    }
  }

  /**
   * Append to the buffer at the current tail.
   *
   * @param buffer the buffer to append
   * @param buffer_length the buffer length to append
   */
  void Append(const void* buffer, const size_t buffer_length) {
    size_t remaining = buffer_length;
    size_t buffer_offset = 0;

    TRACE("append %ld %ld", buffer_offset, remaining);

    while (remaining > 0) {
      TRACE("next chunk remaining: %ld", remaining);

      size_t chunk_number = tail_ / chunk_size_;
      size_t chunk_offset = tail_ % chunk_size_;
      TRACE("chunk number: %ld offset %ld", chunk_number, chunk_offset);

      void* chunk_address = GetChunk(chunk_number);
      size_t copy_size = std::min(remaining, chunk_size_ - chunk_offset);
      TRACE("copy size: %ld", copy_size);

      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      std::memcpy(static_cast<char*>(chunk_address) + chunk_offset, static_cast<const char*>(buffer) + buffer_offset,
                  copy_size);

      remaining -= copy_size;
      tail_ += copy_size;
      buffer_offset += copy_size;
    }
  }

  void push_back(const char c) {
    size_t chunk_number = tail_ / chunk_size_;
    size_t chunk_offset = tail_ % chunk_size_;

    char* chunk_address = static_cast<char*>(GetChunk(chunk_number));
    chunk_address[chunk_offset] = c;
    ++tail_;
  }

  /**
   * Compare the buffer with the data at the given offset, the data can span any number of chunks.
   *
   * @param offset the offset of the data
   * @param buffer the buffer to compare with
   * @param buffer_length the length of the buffer
   * @return true if equal
   */
  bool Compare(const size_t offset, const void* buffer, const size_t buffer_length) {
    size_t compare_offset = offset;
    size_t buffer_offset = 0;

    while (buffer_offset < buffer_length) {
      const size_t chunk_number = compare_offset / chunk_size_;
      const size_t chunk_offset = compare_offset % chunk_size_;
      const size_t compare_size = std::min(buffer_length - buffer_offset, chunk_size_ - chunk_offset);

      // NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
      if (std::memcmp(static_cast<const char*>(GetChunk(chunk_number)) + chunk_offset,
                      static_cast<const char*>(buffer) + buffer_offset, compare_size) != 0) {
        return false;
      }
      // NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

      buffer_offset += compare_size;
      compare_offset += compare_size;
    }
    return true;
  }

  void Write(std::ostream& stream, const size_t end) const {
    if (persisted_) {
      for (size_t i = 0; i < number_of_chunks_; i++) {
        std::ifstream data_stream(GetFilenameForChunk(i).native().c_str(), std::ios::binary);

        if (!data_stream) {
          throw memory_map_manager_exception("failed to open data stream");
        }

        stream << data_stream.rdbuf();

        if (!data_stream) {
          throw memory_map_manager_exception("failed to write into output stream");
        }
      }
    } else if (number_of_chunks_ == 0) {
      return;
    } else {
      size_t remaining = end;
      int chunk = 0;

      while (remaining > 0) {
        size_t bytes_in_chunk = std::min(chunk_size_, remaining);
        TRACE("write chunk %d, with size: %ld, remaining: %ld", chunk, bytes_in_chunk, remaining);

        const char* ptr = static_cast<const char*>(mappings_[chunk].get_address());
        stream.write(ptr, bytes_in_chunk);

        remaining -= bytes_in_chunk;
        ++chunk;
      }
    }
  }

  size_t GetSize() const { return tail_; }

  /**
   * Frees up all mmap's, should be called after everything has been written.
   */
  void Persist() {
    persisted_ = true;
    for (auto& m : mappings_) {
      m.flush();
    }

    // unmap before truncating, windows does not allow resizing a file with an open mapping
    mappings_.clear();

    // truncate last file according to the written buffers
    if (number_of_chunks_ > 0) {
      boost::system::error_code error_code;
      boost::filesystem::resize_file(GetFilenameForChunk(number_of_chunks_ - 1),
                                     static_cast<uintmax_t>(tail_ - ((number_of_chunks_ - 1) * chunk_size_)),
                                     error_code);
      if (error_code) {
        throw memory_map_manager_exception("failed to resize chunk: " + error_code.message());
      }
    }
  }

  size_t GetChunkSize() const { return chunk_size_; }

  size_t GetNumberOfChunks() const { return number_of_chunks_; }

 private:
  size_t chunk_size_;
  std::vector<boost::interprocess::mapped_region> mappings_;
  boost::filesystem::path directory_;
  boost::filesystem::path filename_pattern_;
  size_t tail_ = 0;
  bool persisted_ = false;
  size_t number_of_chunks_ = 0;

  boost::filesystem::path GetFilenameForChunk(int i) const {
    boost::filesystem::path filename(directory_);
    filename /= filename_pattern_;
    filename += "_";
    filename += std::to_string(i);
    return filename;
  }

  void* GetChunk(const size_t chunk_number) {
    while (chunk_number >= number_of_chunks_) {
      CreateMapping();
    }

    return mappings_[chunk_number].get_address();
  }

  void CreateMapping() {
    TRACE("create new mapping %d", number_of_chunks_ + 1);
    boost::filesystem::path filename = GetFilenameForChunk(number_of_chunks_);

    std::ofstream chunk(filename.string().c_str(),
                        std::ios_base::in | std::ios_base::out | std::ios_base::trunc | std::ios_base::binary);

    if (!chunk) {
      throw memory_map_manager_exception("failed to create chunk (open)");
    }

    // Set the size
    chunk.seekp(chunk_size_ - 1, std::ios_base::beg);
    chunk.put(0);
    chunk.close();

    if (!chunk) {
      throw memory_map_manager_exception("failed to create chunk (setting size)");
    }

    boost::interprocess::file_mapping const mapping(filename.string().c_str(), boost::interprocess::read_write);

    boost::interprocess::mapped_region mapped_region(
        boost::interprocess::mapped_region(mapping, boost::interprocess::read_write));

    // prevent pre-fetching pages by the OS which does not make sense as values usually fit into few pages
    mapped_region.advise(boost::interprocess::mapped_region::advice_types::advice_random);

    mappings_.push_back(std::move(mapped_region));
    ++number_of_chunks_;
  }
};

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_MEMORY_MAP_MANAGER_H_
