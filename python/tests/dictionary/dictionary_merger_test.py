# Usage: py.test tests
from __future__ import annotations

import collections
import json
import os
import shutil
import sys
import tempfile
from os import path

import pytest
from keyvi.compiler import (
    CompletionDictionaryMerger,
    IntDictionaryMerger,
    JsonDictionaryCompiler,
    JsonDictionaryMerger,
    KeyOnlyDictionaryMerger,
    StringDictionaryMerger,
)
from keyvi.dictionary import Dictionary

from keyvi import loading_strategy_types

root = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(root, "../"))

key_values_1 = {"a": {"a": 2}, "bzzzz": {"b": 2}, "bbb": {"b": 2}, "b": {"b": 2}}

key_values_2 = {
    "a": {"ab": 23},
    "c": {"c": 2},
    "i": {"c": 2},
    "ia": {"c": 2},
    "d": {"d": 2},
}

key_values_3 = {
    "e": {"e": 2},
    "d": {"dddd": 1233},
    "e1": {"e": 2},
    "e2": {"e": 22},
    "e3": {"e": 21},
    "e4": {"e": 2},
    "f": {"f": 2},
}


def generate_keyvi(key_values, filename):
    dictionary_compiler = JsonDictionaryCompiler({"memory_limit_mb": "10"})
    for key, value in key_values.items():
        dictionary_compiler.add(key, json.dumps(value))

    dictionary_compiler.compile()
    dictionary_compiler.write_to_file(filename)


@pytest.mark.parametrize(
    "merger",
    [
        JsonDictionaryMerger({"memory_limit_mb": "10"}),
        JsonDictionaryMerger({"memory_limit_mb": "10", "merge_mode": "append"}),
    ],
)
def test_merge(merger):
    tmp_dir = tempfile.mkdtemp()
    try:
        file_1 = path.join(tmp_dir, "test_merger_1.kv")
        file_2 = path.join(tmp_dir, "test_merger_2.kv")
        file_3 = path.join(tmp_dir, "test_merger_3.kv")
        merge_file = path.join(tmp_dir, "merge.kv")

        generate_keyvi(key_values_1, file_1)
        generate_keyvi(key_values_2, file_2)
        generate_keyvi(key_values_3, file_3)

        merger.add(file_1)
        merger.add(file_2)
        merger.add(file_3)
        merger.merge(merge_file)

        merged_dictionary = Dictionary(merge_file, loading_strategy_types.populate_lazy)

        key_values = {}
        key_values.update(key_values_1)
        key_values.update(key_values_2)
        key_values.update(key_values_3)

        key_values_ordered = collections.OrderedDict(sorted(key_values.items()))

        for (base_key, base_value), (keyvi_key, keyvi_value) in zip(
            key_values_ordered.items(), merged_dictionary.items()
        ):
            assert base_key == keyvi_key
            assert base_value == keyvi_value

    finally:
        shutil.rmtree(tmp_dir)


@pytest.mark.parametrize(
    "merger_class",
    [
        CompletionDictionaryMerger,
        IntDictionaryMerger,
        JsonDictionaryMerger,
        KeyOnlyDictionaryMerger,
        StringDictionaryMerger,
    ],
)
def test_merge_error(merger_class, tmp_path):
    # an error during the merge raises an exception, here the output can not be written
    merger = merger_class()
    with pytest.raises(ValueError, match="Failed to open stream"):
        merger.merge(str(tmp_path / "missing" / "merged.kv"))
