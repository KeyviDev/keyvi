# Usage: py.test tests
from __future__ import annotations

import json

import pytest
from keyvi.compiler import (
    JsonDictionaryCompiler,
    JsonDictionaryMerger,
    SecondaryKeyJsonDictionaryCompiler,
)
from keyvi.dictionary import Dictionary, SecondaryKeyDictionary

JSON = 5
JSON_V2 = 8

VALUES = {
    "a": {"x": 1},
    "b": [1, 2, 3],
    "c": "some string",
    "d": {"text": "y" * 200, "f": 1.5},
}


def compile_to(filename, params, data=VALUES):
    c = JsonDictionaryCompiler(params)
    for key, value in data.items():
        c.add(key, json.dumps(value))
    c.compile()
    c.write_to_file(str(filename))
    return str(filename)


def value_store_type(filename):
    return int(Dictionary(filename).statistics()["General"]["value_store_type"])


@pytest.mark.parametrize(
    ("params", "expected_type"),
    [
        ({}, JSON),
        ({"value_store_version": "1"}, JSON),
        ({"value_store_version": "2"}, JSON_V2),
    ],
)
def test_value_store_version(tmp_path, params, expected_type):
    filename = compile_to(tmp_path / "dictionary.kv", params)
    assert value_store_type(filename) == expected_type
    d = Dictionary(filename)
    for key, value in VALUES.items():
        assert d[key].value == value


def test_invalid_params():
    with pytest.raises(ValueError, match="unknown value_store_version: 3"):
        JsonDictionaryCompiler({"value_store_version": "3"})
    with pytest.raises(ValueError, match="unknown value_store_version: 3"):
        SecondaryKeyJsonDictionaryCompiler(["user_id"], {"value_store_version": "3"})


def test_secondary_key_json2(tmp_path):
    c = SecondaryKeyJsonDictionaryCompiler(["user_id"], {"value_store_version": "2"})
    c.add("my_key", {"user_id": "1"}, '{"a" : 2}')
    c.add("my_key", {"user_id": "2"}, '{"a" : 3}')
    c.compile()
    filename = str(tmp_path / "sk.kv")
    c.write_to_file(filename)

    assert value_store_type(filename) == JSON_V2
    d = SecondaryKeyDictionary(filename)
    assert d.get("my_key", {"user_id": "1"}).value == {"a": 2}
    assert d.get("my_key", {"user_id": "2"}).value == {"a": 3}


def test_secondary_key_zstd_dict(tmp_path):
    values = {
        f"key{i}": {"title": f"some product title number {i}", "price": i}
        for i in range(50)
    }
    c = SecondaryKeyJsonDictionaryCompiler(
        ["user_id"],
        {
            "value_store_version": "2",
            "compression": "zstd_dict",
            "compression_dictionary": json.dumps(list(values.values())) * 10,
        },
    )
    for i, (key, value) in enumerate(values.items()):
        c.add(key, {"user_id": str(i % 3)}, json.dumps(value))
    c.compile()
    filename = str(tmp_path / "sk_zstd_dict.kv")
    c.write_to_file(filename)

    assert value_store_type(filename) == JSON_V2
    d = SecondaryKeyDictionary(filename)
    assert d.statistics()["Value Store"]["__compression"] == "zstd_dict"
    for i, (key, value) in enumerate(values.items()):
        assert d.get(key, {"user_id": str(i % 3)}).value == value
    # another secondary key value does not match
    assert d.get("key0", {"user_id": "1"}) is None


@pytest.mark.parametrize(("version", "expected_type"), [("1", JSON), ("2", JSON_V2)])
def test_merger_format_from_inputs(tmp_path, version, expected_type):
    params = {"value_store_version": version}
    file_1 = compile_to(tmp_path / "1.kv", params, {"a": 1, "b": 2})
    file_2 = compile_to(tmp_path / "2.kv", params, {"b": 3, "c": 4})

    merger = JsonDictionaryMerger()
    merger.add(file_1)
    merger.add(file_2)
    merged_file = str(tmp_path / "merged.kv")
    merger.merge(merged_file)

    assert value_store_type(merged_file) == expected_type
    d = Dictionary(merged_file)
    assert [d[k].value for k in "abc"] == [1, 3, 4]


def compile_zstd_dict(tmp_path, dictionary):
    params = {
        "value_store_version": "2",
        "compression": "zstd_dict",
        "compression_dictionary": dictionary,
    }
    filename = compile_to(tmp_path / "zstd_dict.kv", params)

    # reading does not need the compression dictionary, it is stored in the dictionary
    d = Dictionary(filename)
    assert value_store_type(filename) == JSON_V2
    for key, value in VALUES.items():
        assert d[key].value == value
    value_store = d.statistics()["Value Store"]
    assert value_store["__compression"] == "zstd_dict"
    assert "specialized_value_store_properties" not in value_store


def test_zstd_dict(tmp_path):
    # any content is a valid zstd dictionary (raw content), a trained one compresses better
    compile_zstd_dict(tmp_path, json.dumps(VALUES) * 10)


def test_zstd_dict_binary(tmp_path):
    compile_zstd_dict(tmp_path, bytes(range(256)) * 20)


def test_zstd_dict_requires_dictionary():
    with pytest.raises(ValueError, match="compression_dictionary"):
        JsonDictionaryCompiler({"value_store_version": "2", "compression": "zstd_dict"})


def test_merge_different_compression(tmp_path):
    params = {"value_store_version": "2"}
    file_1 = compile_to(tmp_path / "1.kv", {**params, "compression": "zstd"})
    file_2 = compile_to(tmp_path / "2.kv", {**params, "compression": "zlib"})

    merger = JsonDictionaryMerger()
    merger.add(file_1)
    merger.add(file_2)
    with pytest.raises(ValueError, match="same compression"):
        merger.merge(str(tmp_path / "merged.kv"))
