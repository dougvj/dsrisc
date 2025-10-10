#include "map.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdint.h>

typedef uint32_t u32;
typedef uint16_t u16;
typedef uint8_t u8;

const char* REMOVE_KEY = "__REMOVE__";

struct map {
    size_t capacity;
    size_t size;
    map_kv_pair* pairs;
};

map* map_create() {
    return map_create2(8); // Default initial capacity
}

map* map_create2(size_t initial_capacity) {
    map* m = (map*)malloc(sizeof(map));
    if (!m) {
      fprintf(stderr, "Failed to allocate memory for map\n");
      exit(1);
    }
    // Make the capacity a power of two for better performance
    if (initial_capacity < 8) {
        initial_capacity = 8;
    } else {
        size_t cap = 1;
        while (cap < initial_capacity) {
            cap *= 2;
        }
        initial_capacity = cap;
    }
    m->capacity = initial_capacity;
    m->size = 0;
    m->pairs = (map_kv_pair*)calloc(m->capacity, sizeof(map_kv_pair));
    if (!m->pairs) {
      fprintf(stderr, "Failed to allocate memory for map pairs\n");
      free(m);
      exit(1);
    }
    return m;
}

map* map_create3(map_kv_pair* pairs) {
    size_t count = 0;
    for (map_kv_pair* p = pairs; p->key != NULL; p++) {
        count++;
    }
    map* m = map_create2(count * 2);
    for (size_t i = 0; i < count; i++) {
        map_set(m, pairs[i].key, pairs[i].value);
    }
    return m;
}


u32 hash_string(const char* str) {
    u32 hash = 0x9e3779b9;
    u32* str_as_words = (u32*)str;
    size_t len = strlen(str);
    // Copy the string into a multiple of 4 bytes
    char new_str[len + 4];
    if (len % 4 != 0) {
        memset(new_str, 0, len + 4);
        memcpy(new_str, str, len);
        str_as_words = (u32*)new_str;
    }
    size_t long_len = (len + 4 - 1) / 4;
    for (size_t i = 0; i < long_len; i++) {
        hash ^= str_as_words[i];
    }
    return hash;
}

map_kv_pair* find_candidate(map* m, const char* key) {
    union {
      u32 hash;
      u16 hash_words[2];
      u8 hash_bytes[4];
    } h;
    h.hash = hash_string(key);
    size_t index = 0;
    if (m->capacity < 256) {
        index = (h.hash_bytes[0] ^ h.hash_bytes[1] ^ h.hash_bytes[2] ^ h.hash_bytes[3]) % m->capacity;
    } else if (m->capacity < 65536) {
        index = (h.hash_words[0] ^ h.hash_words[1]) % m->capacity;
    } else {
        index = h.hash % m->capacity;
    }
    size_t start_index = index;
    map_kv_pair* first_removed = NULL;
    while (m->pairs[index].key != NULL) {
        if (m->pairs[index].key == REMOVE_KEY) {
            if (first_removed == NULL) {
                first_removed = &m->pairs[index];
            }
            continue;
        }
        if (strcmp(m->pairs[index].key, key) == 0) {
            return &m->pairs[index];
        }
        index = (index + 1) % m->capacity;
        if (index == start_index) {
            // We have looped all the way around, the map is full
            return NULL;
        }
    }
    if (first_removed) {
        return first_removed;
    }
    return &m->pairs[index];
}

map_kv_pair* map_get2(map* m, const char* key) {
    map_kv_pair* candidate = find_candidate(m, key);
    if (candidate && candidate->key && candidate->key != REMOVE_KEY) {
        return candidate;
    }
    return NULL;
}

void* map_get(map* m, const char* key) {
  map_kv_pair* candidate = map_get2(m, key);
  if (candidate) {
      return candidate->value;
  }
  return NULL;
}

bool map_set(map* m, const char* key, void* value) {
    if (m->size * 2 >= m->capacity) {
        // Resize and reshape
        size_t new_capacity = m->capacity * 2;
        map_kv_pair* new_pairs = (map_kv_pair*)calloc(new_capacity, sizeof(map_kv_pair));
        if (!new_pairs) {
          fprintf(stderr, "Failed to allocate memory for resized map pairs\n");
          exit(1);
        }
        map_kv_pair* old_pairs = m->pairs;
        size_t old_capacity = m->capacity;
        m->pairs = new_pairs;
        m->capacity = new_capacity;
        m->size = 0;
        for (size_t i = 0; i < old_capacity; i++) {
            if (old_pairs[i].key && old_pairs[i].key != REMOVE_KEY) {
                map_set(m, old_pairs[i].key, old_pairs[i].value);
                free(old_pairs[i].key);
            }
        }
        free(old_pairs);
    }
    map_kv_pair* candidate = find_candidate(m, key);
    if (!candidate) {
        fprintf(stderr, "Failed to find candidate slot for key '%s'\n", key);
        return false;
    }
    if (candidate->key == NULL || candidate->key == REMOVE_KEY) {
        candidate->key = strdup(key);
        if (!candidate->key) {
          fprintf(stderr, "Failed to allocate memory for key '%s'\n", key);
          return false;
        }
        candidate->value = value;
        m->size++;
        return true;
    } else {
        // Update existing key
        candidate->value = value;
        return true;
    }
}

bool map_remove(map* m, const char* key) {
    map_kv_pair* candidate = map_get2(m, key);
    if (candidate) {
        // TODO only set REMOVE_KEY if the next slot is occupied
        free(candidate->key);
        candidate->key = REMOVE_KEY;
        candidate->value = NULL;
        m->size--;
        return true;
    }
    return false;
}

void map_free(map* m) {
    if (m) {
        for (size_t i = 0; i < m->capacity; i++) {
            if (m->pairs[i].key && m->pairs[i].key != REMOVE_KEY) {
                free(m->pairs[i].key);
            }
        }
        free(m->pairs);
        free(m);
    }
}

void map_clear(map* m, bool free_values) {
    if (m) {
        for (size_t i = 0; i < m->capacity; i++) {
            if (m->pairs[i].key && m->pairs[i].key != REMOVE_KEY) {
                free(m->pairs[i].key);
                if (free_values && m->pairs[i].value) {
                    free(m->pairs[i].value);
                }
                m->pairs[i].key = NULL;
                m->pairs[i].value = NULL;
            } else if (m->pairs[i].key == REMOVE_KEY) {
                m->pairs[i].key = NULL;
                m->pairs[i].value = NULL;
            }
        }
        m->size = 0;
    }
}
