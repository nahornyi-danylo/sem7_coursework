#include "list.h"

void list_insert_after(List *list, ListNode *ptr, ListNode *item) {
    if (!ptr) {
        item->next = NULL;
        item->prev = NULL;
        list->head = item;
        list->tail = item;
        list->size = 1;
        return;
    }
    item->next = ptr->next;
    item->prev = ptr;
    if (ptr->next) ptr->next->prev = item;
    ptr->next = item;
    if (ptr == list->tail) list->tail = item;
    list->size++;
}

void list_insert_before(List *list, ListNode *ptr, ListNode *item) {
    if (!ptr) {
        item->next = NULL;
        item->prev = NULL;
        list->head = item;
        list->tail = item;
        list->size = 1;
        return;
    }
    item->next = ptr;
    item->prev = ptr->prev;
    if (ptr->prev) ptr->prev->next = item;
    ptr->prev = item;
    if (ptr == list->head) list->head = item;
    list->size++;
}

void list_delete_node(List *list, ListNode *ptr) {
    if (list->head == ptr) list->head = ptr->next;
    if (list->tail == ptr) list->tail = ptr->prev;
    if (ptr->prev) ptr->prev->next = ptr->next;
    if (ptr->next) ptr->next->prev = ptr->prev;
    ptr->next = NULL;
    ptr->prev = NULL;
    list->size--;
}
 
