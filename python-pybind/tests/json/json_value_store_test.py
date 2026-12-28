# Usage: py.test tests
from __future__ import annotations

import json

import keyvi.compiler
import pytest
from keyvi.compiler import (
    JsonDictionaryCompiler,
    JsonDictionaryMerger,
    SecondaryKeyJsonDictionaryCompiler,
)
from keyvi.dictionary import Dictionary, SecondaryKeyDictionary
from test_tools import tmp_dictionary

VALUES = {
    "a": {"x": 1},
    "b": [1, 2, 3],
    "c": "some string",
    "d": {"text": "y" * 200, "f": 1.5},
}


def json_compiler(params, data=VALUES):
    c = JsonDictionaryCompiler(params)
    for key, value in data.items():
        c.add(key, json.dumps(value))
    return c


def compile_to(filename, params, data=VALUES):
    c = json_compiler(params, data)
    c.compile()
    c.write_to_file(str(filename))
    return str(filename)


def value_store_type(d):
    return d.statistics()["General"]["value_store_type"]


def reference_value_store_type(version):
    """the value store type of a dictionary compiled with the given value_store_version"""
    with tmp_dictionary(
        json_compiler({"value_store_version": version}), f"reference_v{version}.kv"
    ) as d:
        return value_store_type(d)


def test_value_store_versions_differ():
    assert reference_value_store_type("1") != reference_value_store_type("2")


@pytest.mark.parametrize(
    ("params", "expected_version"),
    [
        ({}, "1"),
        ({"value_store_version": "1"}, "1"),
        ({"value_store_version": "2"}, "2"),
    ],
)
def test_value_store_version(params, expected_version):
    with tmp_dictionary(json_compiler(params), "value_store_version.kv") as d:
        assert value_store_type(d) == reference_value_store_type(expected_version)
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

    d = SecondaryKeyDictionary(filename)
    assert value_store_type(d) == reference_value_store_type("2")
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

    d = SecondaryKeyDictionary(filename)
    assert value_store_type(d) == reference_value_store_type("2")
    assert d.statistics()["Value Store"]["__compression"] == "zstd_dict"
    for i, (key, value) in enumerate(values.items()):
        assert d.get(key, {"user_id": str(i % 3)}).value == value
    # another secondary key value does not match
    assert d.get("key0", {"user_id": "1"}) is None


@pytest.mark.parametrize("version", ["1", "2"])
def test_merger_format_from_inputs(tmp_path, version):
    params = {"value_store_version": version}
    file_1 = compile_to(tmp_path / "1.kv", params, {"a": 1, "b": 2})
    file_2 = compile_to(tmp_path / "2.kv", params, {"b": 3, "c": 4})

    merger = JsonDictionaryMerger()
    merger.add(file_1)
    merger.add(file_2)
    merged_file = str(tmp_path / "merged.kv")
    merger.merge(merged_file)

    d = Dictionary(merged_file)
    assert value_store_type(d) == reference_value_store_type(version)
    assert [d[k].value for k in "abc"] == [1, 3, 4]


def check_zstd_dict(dictionary):
    params = {
        "value_store_version": "2",
        "compression": "zstd_dict",
        "compression_dictionary": dictionary,
    }
    # reading does not need the compression dictionary, it is stored in the dictionary
    with tmp_dictionary(json_compiler(params), "zstd_dict.kv") as d:
        assert value_store_type(d) == reference_value_store_type("2")
        for key, value in VALUES.items():
            assert d[key].value == value
        value_store = d.statistics()["Value Store"]
        assert value_store["__compression"] == "zstd_dict"
        assert "specialized_value_store_properties" not in value_store


def test_zstd_dict():
    # any content is a valid zstd dictionary (raw content), a trained one compresses better
    check_zstd_dict(json.dumps(VALUES) * 10)


def test_zstd_dict_binary():
    check_zstd_dict(bytes(range(256)) * 20)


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


def product(i):
    colors = ["red", "blue", "black", "white", "green", "grey"]
    categories = ["shoes", "boots", "jackets", "shirts", "bags"]
    return {
        "name": f"product {i * 7919 % 1000}",
        "category": categories[i % len(categories)],
        "color": colors[i * 3 % len(colors)],
        "price": i % 300 + 0.5,
    }


def train(params, values, **kwargs):
    trainer = keyvi.compiler.JsonZstdDictionaryTrainer(params, **kwargs)
    for value in values:
        trainer.add(json.dumps(value))
    return trainer


requires_trainer = pytest.mark.skipif(
    not hasattr(keyvi.compiler, "JsonZstdDictionaryTrainer"),
    reason="the JSON zstd dictionary trainer is only supported by the pybind11 bindings",
)


@requires_trainer
def test_json_zstd_dictionary_trainer(tmp_path):
    params = {"value_store_version": "2", "floating_point_precision": "single"}
    trainer = train(params, (product(i) for i in range(3000)), max_samples=1000)
    assert trainer.number_of_values == 3000
    assert trainer.number_of_samples == 1000
    dictionary = trainer.train(4096)
    assert isinstance(dictionary, bytes)
    assert 0 < len(dictionary) <= 4096

    data = {f"key{i}": product(i) for i in range(10000, 12000)}
    zstd = compile_to(tmp_path / "zstd.kv", {**params, "compression": "zstd"}, data)
    zstd_dict = compile_to(
        tmp_path / "zstd_dict.kv",
        {**params, "compression": "zstd_dict", "compression_dictionary": dictionary},
        data,
    )
    d = Dictionary(zstd_dict)
    for key, value in data.items():
        assert d[key].value == value
    assert d.statistics()["Value Store"]["__compression"] == "zstd_dict"
    assert (
        d.statistics()["Value Store"]["size"]
        < Dictionary(zstd).statistics()["Value Store"]["size"]
    )


@requires_trainer
def test_json_zstd_dictionary_trainer_parameters():
    values = [product(i) for i in range(2000)]
    # values are converted like in the compiler
    assert (
        train({"floating_point_precision": "single"}, values).train()
        != train({}, values).train()
    )
    # reproducible, the seed chooses the samples
    assert (
        train({}, values, max_samples=500).train()
        == train({}, values, max_samples=500).train()
    )
    assert (
        train({}, values, max_samples=500).train()
        != train({}, values, max_samples=500, seed=1).train()
    )


@requires_trainer
def test_json_zstd_dictionary_trainer_errors():
    with pytest.raises(RuntimeError, match="not enough samples"):
        train({}, [1, 2, 3]).train()
    with pytest.raises(ValueError, match="max_samples"):
        keyvi.compiler.JsonZstdDictionaryTrainer({}, 0)
