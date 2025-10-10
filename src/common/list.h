#pragma once

#include <stdlib.h>
#include <stdbool.h>

typedef struct list list;

list* list_create();
void list_free(list* lst, bool free_elements);
size_t list_count(list* lst);
void* list_get(list* lst, size_t index);
void list_add(list* lst, void* element);
void list_clear(list* lst, bool free_elements);
