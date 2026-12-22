// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// What a loop compares its variable with is its size only if every iteration moves the variable towards that, from a
// start that is not beyond it. The number of iterations of any other loop is not known.
//
// Counting up, in all the ways to write that:
//
// CHECK: ex::other_way_around O(n) complete
// CHECK: ex::by_two O(n) complete
// CHECK: ex::by_step O(n) complete
// CHECK: ex::by_addition O(n) complete
// CHECK: ex::declared_before O(n) complete
// CHECK: ex::used_twice O(n) complete
// CHECK: ex::two_variables O(n) complete
// CHECK: ex::guarded O(n) complete
// CHECK: ex::guarded_after_work O(n) complete
// CHECK: ex::guarded_by_else O(n) complete
// a kept end of a list that does not grow
// CHECK: ex::fills_other O(count(l)) complete
// CHECK: ex::moves_on O(count(lists[...])) complete
// CHECK: ex::moves_on_to_kept_end O(count(lists[...])) complete
// CHECK: ex::grows_one_of_many O(iter@N) incomplete
// CHECK: ex::reads_list O(count(l)) complete
// CHECK: ex::early_exit O(n) complete
// CHECK: ex::on_every_path O(n) complete
// CHECK: ex::in_the_condition O(n) complete
// CHECK: ex::shrinking_bound O(n) complete
// CHECK: ex::passed_on O(n) complete
// CHECK: ex::from_below_zero O(k + n) complete
// CHECK: ex::up_to_zero O(k) complete
// CHECK: ex::constant_from_below_zero O(1) complete
// CHECK: ex::triangle O(n^2) complete
// CHECK: ex::fixed_triangle O(1) complete
//
// Iterators. The position of an element is at most the number of elements.
//
// CHECK: ex::iterator O(count(v)) complete
// CHECK: ex::iterator_from_middle O(count(v)) complete
// CHECK: ex::iterator_to_local_end O(count(v)) complete
// CHECK: ex::iterator_of_map O(count(m)) complete
// CHECK: ex::pointer_range O(count(v)) complete
//
// Not moving towards the bound, or not in every iteration:
//
// CHECK: ex::list O(iter@N) incomplete
// CHECK: ex::list_null O(iter@N) incomplete
// CHECK: ex::list_zero O(iter@N) incomplete
// CHECK: ex::counting_pointer O(iter@N) incomplete
// CHECK: ex::chain O(iter@N) incomplete
// one search in t for each time that p is found
// CHECK: ex::search_for O(count(t)*iter@N) incomplete
// CHECK: ex::search_while O(count(t)*iter@N) incomplete
// CHECK: ex::search_do O(count(t)*iter@N) incomplete
// CHECK: ex::halving O(iter@N) incomplete
// CHECK: ex::doubling O(iter@N) incomplete
// CHECK: ex::in_fractions O(iter@N) incomplete
// CHECK: ex::starting_over O(iter@N) incomplete
// CHECK: ex::changed_by_call O(iter@N) incomplete
// CHECK: ex::changed_by_reference O(iter@N) incomplete
// CHECK: ex::changed_by_visible_call O(iter@N) incomplete
// CHECK: ex::changed_by_earlier_reference O(iter@N) incomplete
// CHECK: ex::changed_by_earlier_pointer O(iter@N) incomplete
// CHECK: ex::changed_by_lambda O(iter@N) incomplete
// CHECK: ex::changed_by_capture O(iter@N) incomplete
// CHECK: ex::sometimes O(iter@N) incomplete
// CHECK: ex::skipped O(iter@N) incomplete
// CHECK: ex::by_unknown_steps O(iter@N) incomplete
// CHECK: ex::by_negative_step O(iter@N) incomplete
// CHECK: ex::past_the_bound O(iter@N) incomplete
// CHECK: ex::beyond_from_start O(iter@N) incomplete
// CHECK: ex::up_to_npos O(iter@N) incomplete
// CHECK: ex::up_to_stop O(iter@N) incomplete
// CHECK: ex::growing_bound O(iter@N) incomplete
// CHECK: ex::growing_container O(iter@N) incomplete
// CHECK: ex::either_condition O(iter@N) incomplete
// CHECK: ex::guard_after_continue O(iter@N) incomplete
// The end of a list stays the end when elements are added, so the loop goes on with those.
// CHECK: ex::grows_to_kept_end O(iter@N) incomplete
// CHECK: ex::grows_to_copied_end O(iter@N) incomplete
// CHECK: ex::grows_backwards O(iter@N) incomplete
// CHECK: ex::grows_by_inserter O(iter@N) incomplete
// CHECK: ex::grows_by_function O(iter@N) incomplete
// CHECK: ex::grows_range O(iter@N) incomplete
// CHECK: ex::Queue::grows_member O(iter@N) incomplete
// CHECK: ex::Queue::grows_by_member O(iter@N) incomplete
// CHECK: ex::Queue::reads_member O(count(items_)) complete
// CHECK: ex::guard_that_continues O(iter@N) incomplete
// CHECK: ex::guard_that_continues_in_while O(iter@N) incomplete
// CHECK: ex::else_guard_that_continues O(iter@N) incomplete
// CHECK: ex::guard_that_jumps O(iter@N) incomplete
// CHECK: ex::guard_that_varies O(iter@N) incomplete
//
// both together pass n + m elements, so neither is the size
// XFAIL: ex::merge O(m + n)

#include <cstddef>
#include <iterator>
#include <list>
#include <map>
#include <string>
#include <vector>

namespace ex {
void other_way_around(int n) {
    for (int i = 0; n > i; ++i) {
    }
}
void by_two(int n) {
    for (int i = 0; i < n; i += 2) {
    }
}
// if step were zero or negative, the loop would not end
void by_step(int n, int step) {
    for (int i = 0; i < n; i += step) {
    }
}
void by_addition(int n) {
    for (int i = 0; i < n; i = i + 1) {
    }
}
void declared_before(int n) {
    int i;
    for (i = 0; i < n; ++i) {
    }
}
void used_twice(int n) {
    int i = 0;
    while (i < n) {
        ++i;
    }
    i = 0;
    while (i < n) {
        ++i;
    }
}
void two_variables(int n) {
    for (int i = 0, j = n; i < n; ++i, --j) {
    }
}
void guarded(int n) {
    for (int i = 0;; ++i) {
        if (i >= n) {
            break;
        }
    }
}
// the `continue` belongs to the loop inside the branch
void guarded_after_work(int n) {
    for (int i = 0;; ++i) {
        if (i >= n) {
            for (int j = 0; j < 3; ++j) {
                if (j == 1) {
                    continue;
                }
            }
            return;
        }
    }
}
void guarded_by_else(int n) {
    int i = 0;
    while (true) {
        ++i;
        if (i < n) {
            continue;
        } else {
            break;
        }
    }
}
void fills_other(std::list<int> const &l, std::list<int> &other) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        other.push_back(*it);
    }
}
// which list it is was decided before the loop
bool moves_on(std::vector<std::list<int>> &lists, int &at) {
    for (int const next : lists[at]) {
        if (next > 0) {
            at = next;
            return true;
        }
    }
    return false;
}
void moves_on_to_kept_end(std::vector<std::list<int>> const &lists, int at) {
    auto const end = lists[at].end();
    for (auto it = lists[at].begin(); it != end; ++it) {
        at = *it;
    }
}
void grows_one_of_many(std::vector<std::list<int>> &lists, int at) {
    for (int const x : lists[at]) {
        lists[at].push_back(x);
    }
}
int length(std::list<int> const &l) { return l.empty() ? 0 : 1; }
int reads_list(std::list<int> &l) {
    int sum = 0;
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        sum += l.front() + length(l);
    }
    return sum;
}
int early_exit(int const *v, int n) {
    for (int i = 0; i < n && v[i] != 0; ++i) {
        if (v[i] < 0) {
            return i;
        }
    }
    return n;
}
void on_every_path(int *v, int n) {
    int i = 0;
    while (i < n) {
        if (v[i] == 0) {
            ++i;
            continue;
        }
        if (v[i] == 1) {
            i += 2;
        } else {
            i += 1;
        }
    }
}
void in_the_condition(int n) {
    int i = 0;
    while (i++ < n) {
    }
}
void shrinking_bound(int n) {
    for (int i = 0; i < n; ++i) {
        --n;
    }
}
int twice(int const &value) { return 2 * value; }
template <class T> int copied(T &&value) { return value + 1; }
void passed_on(int n) {
    for (int i = 0; i < n; ++i) {
        twice(i);
        copied(i);
        [&](auto const &) {}(i);
    }
}
// from -k to n
void from_below_zero(int n, int k) {
    for (int i = -k; i < n; ++i) {
    }
}
void up_to_zero(int k) {
    for (int i = -k; i < 0; ++i) {
    }
}
void constant_from_below_zero() {
    for (int i = -3; i <= 3; ++i) {
    }
}
void triangle(int n) {
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
        }
    }
}

constexpr int size = 4;
void fixed_triangle() {
    for (int i = 0; i != size; ++i) {
        for (int j = i; j != size; ++j) {
        }
    }
}

void iterator(std::vector<int> &v) {
    for (auto it = v.begin(); it != v.end(); ++it) {
        *it = 0;
    }
}
void iterator_from_middle(std::vector<int> &v, int k) {
    for (auto it = v.begin() + k; it < v.end(); it += 2) {
        *it = 0;
    }
}
void iterator_to_local_end(std::vector<int> const &v) {
    auto it = v.cbegin();
    auto const last = v.cend();
    while (it != last) {
        ++it;
    }
}
int iterator_of_map(std::map<int, int> const &m) {
    int sum = 0;
    for (auto it = m.begin(); it != m.end(); ++it) {
        sum += it->second;
    }
    return sum;
}
void pointer_range(std::vector<int> &v) {
    for (int *p = v.data(); p != v.data() + v.size(); ++p) {
        *p = 0;
    }
}

struct Node {
    Node const *next;
};
void list(Node const *head) {
    for (Node const *p = head; p != nullptr; p = p->next) {
    }
}
void list_null(Node const *head) {
    for (Node const *p = head; p != NULL; p = p->next) {
    }
}
void list_zero(Node const *head) {
    for (Node const *p = head; p != 0; p = p->next) {
    }
}
void counting_pointer(int const *p) {
    for (; p != nullptr; ++p) {
    }
}
constexpr int stop = -1;
void chain(int const *next, int i) {
    for (; i != stop; i = next[i]) {
    }
}
void search_for(std::string const &t) {
    for (auto at = t.find(','); at != std::string::npos; at = t.find(',', at + 1)) {
    }
}
int search_while(std::string const &t) {
    int count = 0;
    std::size_t at = 0;
    while ((at = t.find(',', at)) != std::string::npos) {
        ++count;
        ++at;
    }
    return count;
}
void search_do(std::string const &t) {
    std::size_t at = 0;
    do {
        at = t.find(',', at + 1);
    } while (at != std::string::npos);
}
void halving(int n) {
    for (int i = n; i > 1; i /= 2) {
    }
}
void doubling(int n) {
    for (int i = 1; i < n; i *= 2) {
    }
}
void in_fractions(double n, double step) {
    for (double x = 0; x < n; x += step) {
    }
}
void starting_over(int *v, int n) {
    for (int i = 0; i < n; ++i) {
        if (v[i] < 0) {
            v[i] = 0;
            i = 0;
        }
    }
}
void move_back(int &i);
// what move_back costs is filled in as a constant, to see only the loop
// OPTION: bound=unknown(ex::move_back)=1
void changed_by_call(int n) {
    for (int i = 0; i < n; ++i) {
        move_back(i);
    }
}
void changed_by_reference(int n) {
    for (int i = 0; i < n; ++i) {
        int &j = i;
        j = 0;
    }
}
void changed_by_earlier_reference(int n) {
    int i = 0;
    int &j = i;
    for (i = 0; i < n; ++i) {
        j = 0;
    }
}
void changed_by_earlier_pointer(int n) {
    for (int i = 0, *p = &i; i < n; ++i) {
        *p = 0;
    }
}
void changed_by_lambda(int n) {
    int i = 0;
    auto start_over = [&] { i = 0; };
    while (i < n) {
        ++i;
        start_over();
    }
}
void changed_by_capture(int n) {
    int i = 0;
    auto start_over = [&j = i] { j = 0; };
    while (i < n) {
        ++i;
        start_over();
    }
}
template <class T> void reset(T &&value) { value = 0; }
void changed_by_visible_call(int n) {
    for (int i = 0; i < n; ++i) {
        reset(i);
    }
}
void sometimes(int const *v, int n) {
    int i = 0;
    while (i < n) {
        if (v[i] == 0) {
            ++i;
        }
    }
}
void skipped(int const *v, int n) {
    int i = 0;
    while (i < n) {
        if (v[i] == 0) {
            continue;
        }
        ++i;
    }
}
// a step can be zero
void by_unknown_steps(int const *v, int n) {
    for (int i = 0; i < n; i += v[i]) {
    }
}
// down to the smallest number, and then on from the largest
void by_negative_step(unsigned n) {
    for (unsigned i = 0; i < n; i += -1) {
    }
}
// it can step over the bound
void past_the_bound(int n) {
    for (int i = 0; i != n; i += 2) {
    }
}
void beyond_from_start() {
    for (unsigned i = 3; i != 2; ++i) {
    }
}
void up_to_npos() {
    for (std::size_t i = 0; i != std::string::npos; ++i) {
    }
}
void up_to_stop(int i) {
    for (; i != stop; ++i) {
    }
}
void growing_bound(int const *v, int n) {
    for (int i = 0; i < n; ++i) {
        n += v[i];
    }
}
void growing_container(std::vector<int> &todo) {
    for (std::size_t i = 0; i < todo.size(); ++i) {
        if (todo[i] > 0) {
            todo.push_back(todo[i] - 1);
        }
    }
}
void either_condition(int n, bool const &go_on) {
    for (int i = 0; i < n || go_on; ++i) {
    }
}
void guard_after_continue(int n, bool const &wait) {
    for (int i = 0;; ++i) {
        if (wait) {
            continue;
        }
        if (i == n) {
            break;
        }
    }
}
void grows_to_kept_end(std::list<int> &l) {
    auto end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        if (*it > 1) {
            l.push_back(*it / 2);
        }
    }
}
void grows_to_copied_end(std::list<int> &l) {
    auto const end = l.end();
    auto const last = end;
    auto it = l.begin();
    while (it != last) {
        l.emplace_back(*it / 2);
        ++it;
    }
}
void grows_backwards(std::list<int> &l) {
    for (auto it = l.rbegin(), end = l.rend(); it != end; ++it) {
        l.push_front(*it / 2);
    }
}
void grows_by_inserter(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        std::back_inserter(l) = 1;
    }
}
void add_to(std::list<int> &l) { l.push_back(1); }
void grows_by_function(std::list<int> &l) {
    auto const end = l.end();
    for (auto it = l.begin(); it != end; ++it) {
        add_to(l);
    }
}
void grows_range(std::list<int> &l) {
    for (int x : l) {
        if (x > 1) {
            l.push_back(x / 2);
        }
    }
}
class Queue {
  public:
    void grows_member() {
        auto const end = items_.end();
        for (auto it = items_.begin(); it != end; ++it) {
            this->items_.push_back(1);
        }
    }
    void grows_by_member() {
        auto const end = items_.end();
        for (auto it = items_.begin(); it != end; ++it) {
            add();
        }
    }
    void reads_member() {
        auto const end = items_.end();
        for (auto it = items_.begin(); it != end; ++it) {
            last_ = *it;
        }
    }

  private:
    std::list<int> items_;
    int last_ = 0;
    void add() { items_.push_back(1); }
};
void guard_that_continues(int n, bool const &more) {
    for (int i = 0;; ++i) {
        if (i >= n) {
            if (more) {
                continue;
            }
            break;
        }
    }
}
void guard_that_continues_in_while(int n, bool const &more) {
    int i = 0;
    while (true) {
        ++i;
        if (i >= n) {
            if (more) {
                continue;
            }
            return;
        }
    }
}
void else_guard_that_continues(int n, bool const &more) {
    for (int i = 0;; ++i) {
        if (i < n) {
        } else {
            if (more) {
                continue;
            }
            throw 1;
        }
    }
}
void guard_that_jumps(int n, bool const &more) {
    int i = 0;
    while (true) {
        ++i;
        if (i >= n) {
            if (more) {
                goto next;
            }
            break;
        }
    next:;
    }
}
void guard_that_varies(int const *v) {
    for (int i = 0;; ++i) {
        int const last = v[i];
        if (i >= last) {
            break;
        }
    }
}

void merge(int const *a, int n, int const *b, int m) {
    int i = 0;
    int j = 0;
    while (i < n && j < m) {
        if (a[i] < b[j]) {
            ++i;
        } else {
            ++j;
        }
    }
}
} // namespace ex
