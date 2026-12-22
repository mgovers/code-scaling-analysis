// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input for the command line test: how many different loops, calls and recursions of unknown cost there are.
struct Node {
    Node *next;
    int x;
};

// clang-format off
int on_one_line(Node *a, Node *b) { int s = 0; while (a) { s += a->x; a = a->next; } while (b) { s += b->x; b = b->next; } return s; } // 2
// clang-format on

template <class T> int length(T *a) {
    int s = 0;
    for (; a; a = a->next)
        ++s;
    return s;
}
struct Other {
    Other *next;
};
int instances(Node *a, Other *b) { return length(a) + length(b); } // 1
int two_paths(Node *a) { return length(a) + length(a->next); }     // 1

#define WALK(list)                                                                                                     \
    while (list)                                                                                                       \
        list = list->next;
#define WALK_BOTH(a, b) WALK(a) WALK(b)
void in_a_macro(Node *a, Node *b) { WALK_BOTH(a, b) } // 2

struct Table {
    using Handler = void (*)(int);
    Handler (*handlers[128])(int);
};
void calls_in_one_expression(Table &table) { table.handlers['('](1)(2); } // 2

struct Tree {
    Tree *left;
    int size() const { return left ? left->size() + 1 : 1; }
};
struct List {
    List *next;
    int size() const { return next ? next->size() + 1 : 1; }
};
int recursions(Tree const &tree, List const &list) { return tree.size() + list.size(); } // 2
