Compiler
========

Compilers are used to create keyvi dictionaries from key-value pairs.
Different compiler types support different value types.

.. code-block:: python

   from keyvi.compiler import JsonDictionaryCompiler

   compiler = JsonDictionaryCompiler({"memory_limit_mb": "256"})
   compiler.add("key1", '{"value": 1}')
   compiler.add("key2", '{"value": 2}')
   compiler.compile()
   compiler.write_to_file("data.kv")


Parameters
----------

All compilers and mergers accept a ``params`` dictionary. Values are passed as strings.

Common compiler parameters:

.. list-table::
   :header-rows: 1
   :widths: 30 10 15 45

   * - Parameter
     - Type
     - Default
     - Description
   * - ``memory_limit``
     - int
     - 1 GB
     - Memory limit in bytes. Also accepts ``memory_limit_kb``, ``memory_limit_mb``, ``memory_limit_gb``.
   * - ``temporary_path``
     - str
     - system temp dir
     - Directory for temporary files during compilation.
   * - ``minimization``
     - bool
     - true
     - Enable FSA minimization. Disabling produces larger output but compiles faster.
   * - ``parallel_sort_threshold``
     - int
     - 10000
     - Use parallel sort when key count exceeds this threshold. Set to 0 to disable.

Additional parameters for ``JsonDictionaryCompiler`` and ``FloatVectorDictionaryCompiler``:

.. list-table::
   :header-rows: 1
   :widths: 30 10 15 45

   * - Parameter
     - Type
     - Default
     - Description
   * - ``compression``
     - str
     - none
     - Compression type: ``'zlib'``, ``'snappy'``, ``'zstd'``, or empty for none. JSON with
       ``value_store_version`` ``'2'`` also supports ``'zstd_dict'``, see `Compression dictionaries`_.
   * - ``compression_threshold``
     - int
     - 32
     - Minimum value size in bytes to apply compression. Not used by ``value_store_version`` ``'2'``.
   * - ``value_store_version``
     - str
     - 1
     - JSON only. Format of the values: ``'1'`` or ``'2'``. Version ``'2'`` is smaller and requires a newer
       keyvi version to read. It compresses every value larger than 16 bytes and stores a value uncompressed if
       compression does not make it smaller.
   * - ``compression_dictionary``
     - bytes
     - none
     - JSON with ``value_store_version`` ``'2'`` and compression ``'zstd_dict'`` only. The zstd dictionary, it is
       stored in the dictionary file. See `Compression dictionaries`_.
   * - ``floating_point_precision``
     - str
     - double
     - JSON only. Set to ``'single'`` for 32-bit floats.
   * - ``vector_size``
     - int
     - 10
     - FloatVector only. Number of dimensions per vector.

Merger-specific parameters:

.. list-table::
   :header-rows: 1
   :widths: 30 10 15 45

   * - Parameter
     - Type
     - Default
     - Description
   * - ``merge_mode``
     - str
     - standard
     - Set to ``'append'`` for append mode.

Compression dictionaries
------------------------

JSON values are often small and similar to each other, e.g. product data with the same keys. Compressed one by one,
small values hardly get smaller. With compression ``'zstd_dict'`` (``value_store_version`` ``'2'``), values are
compressed with a zstd dictionary that is trained on samples of the values, which works well even for small values.

Train the dictionary with ``JsonZstdDictionaryTrainer``, then pass it as ``compression_dictionary`` to the compiler.
Pass the same ``params`` to the trainer as to the compiler: the trainer converts values like the compiler does
(e.g. ``floating_point_precision``) and ignores the parameters that do not apply.

.. code-block:: python

   import json

   from keyvi.compiler import JsonDictionaryCompiler, JsonZstdDictionaryTrainer

   params = {"value_store_version": "2", "floating_point_precision": "single"}

   trainer = JsonZstdDictionaryTrainer(params)
   for value in values:
       trainer.add(json.dumps(value))
   compression_dictionary = trainer.train()

   compiler = JsonDictionaryCompiler(
       {**params, "compression": "zstd_dict", "compression_dictionary": compression_dictionary}
   )
   for key, value in data:
       compiler.add(key, json.dumps(value))
   compiler.compile()
   compiler.write_to_file("data.kv")

Any number of values can be added to the trainer, it keeps a random sample of at most ``max_samples`` values
(default: 5000). A few thousand values are usually enough, more samples hardly improve the dictionary. Training
requires at least 15 values and 1 KB of data. The dictionary is at most ``dictionary_size`` bytes (default: 16 KB)
and is stored once in the dictionary file.

Dictionaries can only be merged if they use the same compression dictionary.

.. autoclass:: keyvi.compiler.JsonZstdDictionaryTrainer
   :members:

Compilers
---------

.. autoclass:: keyvi.compiler.JsonDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.StringDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.IntDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.CompletionDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.FloatVectorDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.KeyOnlyDictionaryCompiler
   :members:


Secondary Key Compilers
-----------------------

.. autoclass:: keyvi.compiler.SecondaryKeyJsonDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.SecondaryKeyStringDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.SecondaryKeyIntDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.SecondaryKeyCompletionDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.SecondaryKeyFloatVectorDictionaryCompiler
   :members:

.. autoclass:: keyvi.compiler.SecondaryKeyKeyOnlyDictionaryCompiler
   :members:


Mergers
-------

Mergers combine multiple keyvi dictionaries into one.

.. autoclass:: keyvi.compiler.JsonDictionaryMerger
   :members:

.. autoclass:: keyvi.compiler.StringDictionaryMerger
   :members:

.. autoclass:: keyvi.compiler.IntDictionaryMerger
   :members:

.. autoclass:: keyvi.compiler.CompletionDictionaryMerger
   :members:

.. autoclass:: keyvi.compiler.KeyOnlyDictionaryMerger
   :members:


Generator
---------

.. autoclass:: keyvi.compiler.KeyOnlyDictionaryGenerator
   :members:
