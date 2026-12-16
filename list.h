#ifndef field_parent_ptr
#include <stddef.h>
#define field_parent_ptr(ptr, type, field) ((type *)((char *)(ptr) - offsetof(type, field)))
#endif

#ifndef LIST_INCLUDE_GUARD
#define LIST_INCLUDE_GUARD

typedef struct _ListNode {
    struct _ListNode *next;
    struct _ListNode *prev;
} ListNode;

// head->next leads toward tail; tail->prev leads toward head.
// A NULL insertion position is valid only for an empty list.
typedef struct {
    ListNode *head;
    ListNode *tail;
    size_t size;
} List;

void list_insert_after(List *list, ListNode *ptr, ListNode *item);
void list_insert_before(List *list, ListNode *ptr, ListNode *item);
void list_delete_node(List *list, ListNode *ptr);

#endif
