#include "list.h"
#include <stdlib.h>
#include <stdio.h>

struct list {
  void** l;
  size_t count;
  size_t capacity;
};

list* list_create() {
  list* l = malloc(sizeof(list));
  if (!l) {
    return NULL;
  }
  l->l = NULL;
  l->count = 0;
  l->capacity = 0;
  return l;
}

void list_free(list* l, bool free_elements) {
  if (l) {
    if (free_elements) {
      for (size_t i = 0; i < l->count; i++) {
        free(l->l[i]);
      }
    }
    free(l->l);
    free(l);
  }
}

size_t list_count(list* l) {
  return l->count;
}

void* list_get(list* l, size_t index) {
  return l->l[index];
}

void list_add(list* l, void* element) {
  if (l->count == l->capacity) {
    l->capacity += 32;
    l->l = realloc(l->l, sizeof(void*) * l->capacity);
    if (!l->l) {
      fprintf(stderr, "Failed to allocate memory for list\n");
      exit(1);
    }
  }
  l->l[l->count++] = element;
}

void list_clear(list* l, bool free_elements) {
  if (free_elements) {
    for (size_t i = 0; i < l->count; i++) {
      free(l->l[i]);
    }
  }
  l->count = 0;
}
