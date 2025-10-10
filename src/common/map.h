#pragma once
#include <stdlib.h>
#include <stdbool.h>

typedef struct map map;

map* map_create();
map* map_create2(size_t initial_capacity);
typedef struct map_kv_pair {
    char* key;
    void* value;
} map_kv_pair;
map* map_create3(map_kv_pair* pairs);
void* map_get(map* m, const char* key);
bool map_set(map* m, const char* key, void* value);
map_kv_pair* map_get2(map* m, const char* key);
bool map_remove(map* m, const char* key);
void map_free(map* m);
void map_clear(map* m, bool free_values);
