/* keyvi - A key value store.
 *
 * Copyright 2024 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include <pybind11/functional.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "keyvi/dictionary/dictionary_types.h"
#include "keyvi/dictionary/fsa/internal/v2/json_zstd_dictionary_trainer.h"

namespace py = pybind11;
namespace kd = keyvi::dictionary;
using keyvi::dictionary::fsa::internal::v2::JsonZstdDictionaryTrainer;

template <typename Compiler>
inline void py_compile(Compiler* c, std::function<void(const size_t a, const size_t b)> progress_callback) {
  if (progress_callback == nullptr) {
    py::gil_scoped_release release_gil;
    c->Compile();
    return;
  }
  auto progress_compiler_callback = [](size_t a, size_t b, void* user_data) {
    py::gil_scoped_acquire acquire_gil;
    auto py_callback = *reinterpret_cast<std::function<void(const size_t, const size_t)>*>(user_data);
    py_callback(a, b);
  };
  void* user_data = reinterpret_cast<void*>(&progress_callback);
  py::gil_scoped_release release_gil;
  c->Compile(progress_compiler_callback, user_data);
}

void init_keyvi_dictionary_compilers(const py::module_& module) {
#define PARAMS_COMMON                                                                             \
  "\n\nAccepted ``params``:\n\n"                                                                  \
  "- ``memory_limit`` (int): Memory limit in bytes (default: 1 GB). "                             \
  "Also accepts ``memory_limit_kb``, ``memory_limit_mb``, ``memory_limit_gb``.\n"                 \
  "- ``temporary_path`` (str): Directory for temporary files (default: system temp directory).\n" \
  "- ``minimization`` (bool): Enable FSA minimization (default: true).\n"                         \
  "- ``parallel_sort_threshold`` (int): Threshold for parallel sort (default: 10000).\n"
#define PARAMS_COMPRESSION                                                                                      \
  "- ``compression`` (str): Compression type: ``'zlib'``, ``'snappy'``, ``'zstd'``, or none (default: none).\n" \
  "- ``compression_threshold`` (int): Minimum value size in bytes to compress (default: 32).\n"
#define PARAMS_JSON                                                                                           \
  "- ``value_store_version`` (str): Format of the values: ``'1'`` (default) or ``'2'``. Version ``'2'`` is "  \
  "smaller and requires a newer keyvi version to read, it compresses every value (``compression_threshold`` " \
  "does not apply).\n"                                                                                        \
  "- ``compression_dictionary`` (bytes): zstd dictionary for compression ``'zstd_dict'`` "                    \
  "(``value_store_version`` ``'2'`` only), stored in the dictionary, see ``JsonZstdDictionaryTrainer``.\n"    \
  "- ``floating_point_precision`` (str): Set to ``'single'`` for 32-bit floats (default: double precision).\n"
#define PARAMS_MERGER_COMMON                                                                      \
  "\n\nAccepted ``params``:\n\n"                                                                  \
  "- ``memory_limit`` (int): Memory limit in bytes (default: 1 GB). "                             \
  "Also accepts ``memory_limit_kb``, ``memory_limit_mb``, ``memory_limit_gb``.\n"                 \
  "- ``temporary_path`` (str): Directory for temporary files (default: system temp directory).\n" \
  "- ``merge_mode`` (str): Set to ``'append'`` for append mode (default: standard merge).\n"
#define CREATE_COMPILER_COMMON(compiler)                                                                             \
  .def("__enter__", [](compiler& c) { return &c; })                                                                  \
      .def("__exit__",                                                                                               \
           [](compiler& c, void* exc_type, void* exc_value, void* traceback) {                                       \
             py::gil_scoped_release release_gil;                                                                     \
             c.Compile();                                                                                            \
           })                                                                                                        \
      .def("__setitem__", &compiler::Add, "Add a key-value pair using dictionary syntax (compiler[key] = value).")   \
      .def(                                                                                                          \
          "compile",                                                                                                 \
          [](compiler& c, std::function<void(const size_t a, const size_t b)> progress_callback) {                   \
            py_compile(&c, progress_callback);                                                                       \
          },                                                                                                         \
          py::arg("progress_callback") = static_cast<std::function<void(const size_t a, const size_t b)>*>(nullptr), \
          "Compile the dictionary. An optional progress callback receives (current, total) counts.")                 \
      .def(                                                                                                          \
          "Compile", /* DEPRECATED */                                                                                \
          [](compiler& c, std::function<void(const size_t a, const size_t b)> progress_callback) {                   \
            py::module_ warnings = py::module_::import("warnings");                                                  \
            warnings.attr("warn")(                                                                                   \
                "Compile is deprecated and will be removed in a future version. Use compile instead.",               \
                py::module_::import("builtins").attr("DeprecationWarning"), 2);                                      \
            py_compile(&c, progress_callback);                                                                       \
          },                                                                                                         \
          py::arg("progress_callback") = static_cast<std::function<void(const size_t a, const size_t b)>*>(nullptr)) \
      .def("set_manifest", &compiler::SetManifest, py::arg("manifest"),                                              \
           "Set custom metadata to be stored with the dictionary (e.g. version, build date).")                       \
      .def("write_to_file", &compiler::WriteToFile, py::arg("filename"), py::call_guard<py::gil_scoped_release>(),   \
           "Write the compiled dictionary to a file.")                                                               \
      .def("WriteToFile", &compiler::WriteToFile, py::arg("filename"),                                               \
           py::call_guard<py::gil_scoped_release>()) /* DEPRECATED */
#define CREATE_COMPILER(compiler, name, docstring)                                           \
  py::class_<compiler>(module, name, docstring)                                              \
      .def(py::init<>(), "Create a compiler with default parameters.")                       \
      .def(py::init<const keyvi::util::parameters_t&>(), py::arg("params"),                  \
           "Create a compiler with custom parameters.") CREATE_COMPILER_COMMON(compiler)     \
      .def("add", &compiler::Add, py::arg("key"), py::arg("value"), "Add a key-value pair.") \
      .def("Add", &compiler::Add, py::arg("key"), py::arg("value"));
#define CREATE_KEY_ONLY_COMPILER(compiler, name)                                                         \
  py::class_<compiler>(module, name, "Compiler for creating a key-only keyvi dictionary." PARAMS_COMMON) \
      .def(py::init<>(), "Create a compiler with default parameters.")                                   \
      .def(py::init<const keyvi::util::parameters_t&>(), py::arg("params"),                              \
           "Create a compiler with custom parameters.") CREATE_COMPILER_COMMON(compiler)                 \
      .def(                                                                                              \
          "add", [](compiler& c, const std::string& key) { c.Add(key); }, py::arg("key"), "Add a key.")  \
      .def("Add", [](compiler& c, const std::string& key) { c.Add(key); }, py::arg("key"));
#define CREATE_SK_COMPILER(compiler, name, docstring)                                     \
  py::class_<compiler>(module, name, docstring)                                           \
      .def(py::init<const std::vector<std::string>&>(), py::arg("secondary_key_names"),   \
           "Create a compiler with the given secondary key names.")                       \
      .def(py::init<const std::vector<std::string>&, const keyvi::util::parameters_t&>(), \
           py::arg("secondary_key_names"), py::arg("params"),                             \
           "Create a compiler with the given secondary key names and custom parameters.") \
          CREATE_COMPILER_COMMON(compiler)                                                \
      .def("add", &compiler::Add, "Add a key-value pair with secondary keys.");
#define CREATE_MERGER(merger, name, docstring)                                                                         \
  py::class_<merger>(module, name, docstring)                                                                          \
      .def(py::init<>(), "Create a merger with default parameters.")                                                   \
      .def(py::init<const keyvi::util::parameters_t&>(), py::arg("params"), "Create a merger with custom parameters.") \
      .def("__enter__", [](merger& m) { return &m; })                                                                  \
      .def("__exit__",                                                                                                 \
           [](merger& m, void* exc_type, void* exc_value, void* traceback) {                                           \
             py::gil_scoped_release release_gil;                                                                       \
             m.Merge();                                                                                                \
           })                                                                                                          \
      .def("add", &merger::Add, py::arg("filename"), "Add a dictionary file to be merged.")                            \
      .def(                                                                                                            \
          "merge",                                                                                                     \
          [](merger& m) {                                                                                              \
            pybind11::gil_scoped_release release_gil;                                                                  \
            m.Merge();                                                                                                 \
          },                                                                                                           \
          "Merge all added dictionaries. The result can be written with write_to_file.")                               \
      .def(                                                                                                            \
          "merge",                                                                                                     \
          [](merger& m, const std::string& filename) {                                                                 \
            pybind11::gil_scoped_release release_gil;                                                                  \
            m.Merge(filename);                                                                                         \
          },                                                                                                           \
          py::arg("filename"), "Merge all added dictionaries and write the result to the given file.")                 \
      .def("set_manifest", &merger::SetManifest, py::arg("manifest"),                                                  \
           "Set custom metadata to be stored with the merged dictionary (e.g. version, build date).")                  \
      .def("write_to_file", &merger::WriteToFile, py::arg("filename"), py::call_guard<py::gil_scoped_release>(),       \
           "Write the merged dictionary to a file.");
  CREATE_COMPILER(kd::CompletionDictionaryCompiler, "CompletionDictionaryCompiler",
                  "Compiler for creating a completion dictionary with weighted string values." PARAMS_COMMON);
  CREATE_COMPILER(kd::FloatVectorDictionaryCompiler, "FloatVectorDictionaryCompiler",
                  "Compiler for creating a dictionary with float vector values." PARAMS_COMMON PARAMS_COMPRESSION
                  "- ``vector_size`` (int): Number of dimensions per vector (default: 10).\n");
  CREATE_COMPILER(kd::IntDictionaryCompiler, "IntDictionaryCompiler",
                  "Compiler for creating a dictionary with integer values." PARAMS_COMMON);
  CREATE_COMPILER(kd::JsonDictionaryCompiler, "JsonDictionaryCompiler",
                  "Compiler for creating a dictionary with JSON values." PARAMS_COMMON PARAMS_COMPRESSION PARAMS_JSON);
  CREATE_KEY_ONLY_COMPILER(kd::KeyOnlyDictionaryCompiler, "KeyOnlyDictionaryCompiler");
  CREATE_COMPILER(kd::StringDictionaryCompiler, "StringDictionaryCompiler",
                  "Compiler for creating a dictionary with string values." PARAMS_COMMON);
  CREATE_SK_COMPILER(kd::SecondaryKeyCompletionDictionaryCompiler, "SecondaryKeyCompletionDictionaryCompiler",
                     "Compiler for creating a secondary key dictionary with weighted string values." PARAMS_COMMON);
  CREATE_SK_COMPILER(
      kd::SecondaryKeyFloatVectorDictionaryCompiler, "SecondaryKeyFloatVectorDictionaryCompiler",
      "Compiler for creating a secondary key dictionary with float vector values." PARAMS_COMMON PARAMS_COMPRESSION
      "- ``vector_size`` (int): Number of dimensions per vector (default: 10).\n");
  CREATE_SK_COMPILER(kd::SecondaryKeyIntDictionaryCompiler, "SecondaryKeyIntDictionaryCompiler",
                     "Compiler for creating a secondary key dictionary with integer values." PARAMS_COMMON);
  CREATE_SK_COMPILER(
      kd::SecondaryKeyJsonDictionaryCompiler, "SecondaryKeyJsonDictionaryCompiler",
      "Compiler for creating a secondary key dictionary with JSON values." PARAMS_COMMON PARAMS_COMPRESSION
          PARAMS_JSON);
  CREATE_SK_COMPILER(kd::SecondaryKeyKeyOnlyDictionaryCompiler, "SecondaryKeyKeyOnlyDictionaryCompiler",
                     "Compiler for creating a secondary key dictionary with keys only (no values)." PARAMS_COMMON);
  CREATE_SK_COMPILER(kd::SecondaryKeyStringDictionaryCompiler, "SecondaryKeyStringDictionaryCompiler",
                     "Compiler for creating a secondary key dictionary with string values." PARAMS_COMMON);
  CREATE_MERGER(kd::CompletionDictionaryMerger, "CompletionDictionaryMerger",
                "Merger for combining multiple completion dictionaries into one." PARAMS_MERGER_COMMON);
  CREATE_MERGER(kd::IntDictionaryMerger, "IntDictionaryMerger",
                "Merger for combining multiple integer dictionaries into one." PARAMS_MERGER_COMMON);
  CREATE_MERGER(kd::JsonDictionaryMerger, "JsonDictionaryMerger",
                "Merger for combining multiple JSON dictionaries into one. All inputs must have the same format "
                "(``value_store_version``), the merged dictionary has the format of the inputs." PARAMS_MERGER_COMMON);
  CREATE_MERGER(kd::KeyOnlyDictionaryMerger, "KeyOnlyDictionaryMerger",
                "Merger for combining multiple key-only dictionaries into one." PARAMS_MERGER_COMMON);
  CREATE_MERGER(kd::StringDictionaryMerger, "StringDictionaryMerger",
                "Merger for combining multiple string dictionaries into one." PARAMS_MERGER_COMMON);

  py::class_<kd::KeyOnlyDictionaryGenerator>(module, "KeyOnlyDictionaryGenerator",
                                             "Generator for creating a key-only dictionary with pre-sorted keys.")
      .def(py::init<>(), "Create a key-only dictionary generator.")
      .def(
          "add", [](kd::KeyOnlyDictionaryGenerator& g, const std::string& key) { g.Add(key); }, py::arg("key"),
          "Add a key. Keys must be added in sorted order.")
      .def("close_feeding", &kd::KeyOnlyDictionaryGenerator::CloseFeeding, py::call_guard<py::gil_scoped_release>(),
           "Signal that no more keys will be added.")
      .def("write_to_file", &kd::KeyOnlyDictionaryGenerator::WriteToFile, py::arg("filename"),
           py::call_guard<py::gil_scoped_release>(), "Write the dictionary to a file.");

  py::class_<JsonZstdDictionaryTrainer>(
      module, "JsonZstdDictionaryTrainer",
      "Trains a zstd dictionary for the JSON compilers with compression ``'zstd_dict'`` "
      "(parameter ``compression_dictionary``).\n\n"
      "Values are converted to msgpack like the JSON compilers do, ``params`` are the parameters of the compiler "
      "(e.g. ``floating_point_precision``), parameters that do not apply are ignored. Any number of values can be "
      "added, the trainer keeps a random sample of at most ``max_samples`` values, ``seed`` makes it reproducible.")
      .def(py::init<const keyvi::util::parameters_t&, size_t, uint64_t>(), py::arg("params") = py::dict(),
           py::arg("max_samples") = keyvi::compression::ZstdDictionaryTrainer::DEFAULT_MAX_SAMPLES, py::arg("seed") = 0,
           "Create a trainer.")
      .def("add", &JsonZstdDictionaryTrainer::Add, py::arg("value"), "Add a value (JSON string).")
      .def(
          "train",
          [](const JsonZstdDictionaryTrainer& trainer, const size_t dictionary_size) {
            std::string dictionary;
            {
              py::gil_scoped_release release_gil;
              dictionary = trainer.Train(dictionary_size);
            }
            return py::bytes(dictionary);
          },
          py::arg("dictionary_size") = keyvi::compression::ZstdDictionaryTrainer::DEFAULT_DICTIONARY_SIZE,
          "Train the dictionary from the sampled values, returns at most ``dictionary_size`` bytes (less if there "
          "is not enough data). Raises ``RuntimeError`` if the training fails, e.g. with too little data.")
      .def_property_readonly("number_of_values", &JsonZstdDictionaryTrainer::GetNumberOfValues,
                             "The number of values added.")
      .def_property_readonly("number_of_samples", &JsonZstdDictionaryTrainer::GetNumberOfSamples,
                             "The number of values kept for training, at most ``max_samples``.");

#undef CREATE_COMPILER
#undef PARAMS_COMMON
#undef PARAMS_COMPRESSION
#undef PARAMS_MERGER_COMMON
#undef PARAMS_JSON
}
