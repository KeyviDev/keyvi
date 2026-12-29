from __future__ import annotations

from keyvi.dictionary import Dictionary

query = ""

d = Dictionary("your-own.kv")


def get_lookup_key(query):
    return query


while query != "exit":
    query = input("Query:")
    m = d.get(get_lookup_key(query.strip()))
    if m:
        print(f"{m.matched_string} {m.value_as_string()}")
