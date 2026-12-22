// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Closures that were made by the same function each have their own values. Both are of the same type, so it is not
// known which of them a call is about: at most it costs what all of them do together.
//
// CHECK: ex::constant_and_big O(big)
// CHECK: ex::big_and_constant O(big)
// CHECK: ex::two_sizes O(a + b)
// CHECK: ex::two_containers O(count(v)*n + count(w)*n)
// CHECK: ex::two_named O(count(v)*n + count(w)*n)
//
// (a + b) * log(a + b), in which the logarithm of the sum is at most the sum of the logarithms
//
// CHECK: ex::sorts O(count(a)*log(count(a)) + count(a)*log(count(b)) + count(b)*log(count(a)) + count(b)*log(count(b)))
//
// also if they get there in another way
//
// CHECK: ex::moved O(big)
// CHECK: ex::by_reference O(big)
// CHECK: ex::either O(big)
// CHECK: ex::captured O(big)
// CHECK: ex::wrapped O(big)
// CHECK: ex::through_two_calls O(big)
//
// If it is not known for all of them what they were made with, it is not known for any: the cost is that of the largest
// `k` that make() was called with, and not that of the constant.
//
// CHECK: ex::parameter_and_constant O(make::k)
// CHECK: ex::forwarded_and_constant O(make::k)
// CHECK: ex::constant_and_parameter O(make::k)
// CHECK: ex::made_elsewhere O(make::k)
// CHECK: ex::made_elsewhere_first O(make::k)
// CHECK: ex::member O(make::k)
// CHECK: ex::element O(make::k)
// CHECK: ex::through_pointer O(make::k)
// CHECK: ex::both_in_object O(make::k)
// CHECK: ex::object_and_constant O(make::k)
// CHECK: ex::global_and_constant O(make::k)
// CHECK: ex::replaced O(make::k)
//
// a closure that is called by an object comes back to the function that made it, which does know its own variables
//
// CHECK: ex::through_object O(big)
//
// controls: twice the same one, and one at a time
//
// CHECK: ex::same_twice O(big)
// CHECK: ex::one_by_one O(a + b)

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace ex {
auto make(int k) {
    return [k] {
        for (int i = 0; i < k; ++i) {
        }
    };
}
auto make_scan(std::vector<int> const &values) {
    return [&values](int n) {
        int result = 0;
        for (int i = 0; i < n; ++i) {
            for (int x : values) {
                result += x;
            }
        }
        return result;
    };
}
auto make_sort(std::vector<int> &values) {
    return [&values] { std::sort(values.begin(), values.end()); };
}
template <class A, class B> void both(A a, B b) {
    a();
    b();
}
template <class A, class B> int both_with(A a, B b, int n) { return a(n) + b(n); }

void constant_and_big(int big) { both(make(3), make(big)); }
void big_and_constant(int big) { both(make(big), make(3)); }
void two_sizes(int a, int b) { both(make(a), make(b)); }
int two_containers(std::vector<int> const &v, std::vector<int> const &w, int n) {
    return both_with(make_scan(v), make_scan(w), n);
}
int two_named(std::vector<int> const &v, std::vector<int> const &w, int n) {
    auto const first = make_scan(v);
    auto const second = make_scan(w);
    return both_with(first, second, n);
}
void sorts(std::vector<int> &a, std::vector<int> &b) { both(make_sort(a), make_sort(b)); }
void same_twice(int big) { both(make(big), make(big)); }
void one_by_one(int a, int b) {
    make(a)();
    make(b)();
}

void moved(int big) {
    auto job = make(big);
    both(std::move(job), make(3));
}
void by_reference(int big) {
    auto job = make(big);
    auto &same = job;
    both(make(3), same);
}
void either(int big, bool is_big) { both(is_big ? make(big) : make(3), make(1)); }
void captured(int big) {
    auto job = make(big);
    auto run = [job] { both(job, make(3)); };
    run();
}
template <class F> auto wrap(F f) {
    return [f] { f(); };
}
void wrapped(int big) { both(wrap(make(big)), wrap(make(3))); }
template <class F> void run_once(F f) { f(); }
template <class F> void run_indirectly(F f) { run_once(f); }
void through_two_calls(int big) { run_indirectly(make(big)); }

template <class F> void with_constant(F f) { both(f, make(3)); }
void parameter_and_constant(int big) { with_constant(make(big)); }
template <class F> void forward_with_constant(F &&f) { both(std::forward<F>(f), make(3)); }
void forwarded_and_constant(int big) { forward_with_constant(make(big)); }
template <class F> void with_big(F f, int big) { both(f, make(big)); }
void constant_and_parameter(int big) { with_big(make(3), big); }
auto make_more(int k) { return make(k); }
void made_elsewhere(int big) { both(make(3), make_more(big)); }
void made_elsewhere_first(int big) { both(make_more(big), make(3)); }

using Job = decltype(make(1));
struct Jobs {
    Job first;
    Job second;
};
void member(int big) {
    Jobs jobs{make(big), make(big)};
    both(jobs.first, make(3));
}
void element(int big) {
    Job jobs[] = {make(big), make(3)};
    both(jobs[0], make(3));
}
void through_pointer(int big) {
    auto job = make(big);
    auto *pointer = &job;
    both(*pointer, make(3));
}
void run_jobs(Jobs jobs) { both(jobs.first, jobs.second); }
void both_in_object(int big) { run_jobs(Jobs{make(3), make(big)}); }
template <class F> void run_first_and(Jobs jobs, F f) {
    jobs.first();
    f();
}
void object_and_constant(int big) { run_first_and(Jobs{make(big), make(big)}, make(3)); }
std::optional<Job> global_job;
template <class F> void run_global_and(F f) {
    (*global_job)();
    f();
}
void global_and_constant() { run_global_and(make(3)); }
template <class F> void replace_and_run(std::optional<F> job, F f, int big) {
    job.emplace(make(big));
    (*job)();
    f();
}
void replaced(int big) { replace_and_run(std::optional{make(1)}, make(3), big); }

template <class F> struct Runner {
    F job;
    void run() { job(); }
};
void run_by_object(int k) {
    auto job = [k] {
        for (int i = 0; i < k; ++i) {
        }
    };
    Runner<decltype(job)> runner{job};
    runner.run();
}
void through_object(int big) { run_by_object(big); }
} // namespace ex
