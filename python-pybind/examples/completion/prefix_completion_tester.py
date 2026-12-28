from __future__ import annotations

from keyvi.dictionary import Dictionary

query = ""

d = Dictionary("prefix-completion.kv")


def get_lookup_key(query):
    return query


while query != "exit":
    query = str(input("Query:"))
    for m in d.complete_prefix(get_lookup_key(query.strip()), 10):
        print("{} ({})".format(m.matched_string, m["weight"]))
