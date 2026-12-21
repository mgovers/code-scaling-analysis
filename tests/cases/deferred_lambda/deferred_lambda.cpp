// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Gap G2: loops in a returned or stored lambda that is run by a thread or `std::invoke` are lost (power-grid-model:
// JobDispatch::single_thread_job returns the batch loop, job_dispatch calls it or starts it in std::jthread). The names
// are the same at every level, so the expected symbols do not depend on how arguments are substituted.
//
// every scenario visits every value; the threads of run_in_threads all get the same number of scenarios as the one
// XFAIL: ex::run_in_thread O(count(values)*n_scenarios)
// XFAIL: ex::run_in_threads O(count(values)*n_scenarios)
// XFAIL: ex::run_invoked O(count(values)*n_scenarios)
//
// controls, which work: calling the returned lambda, directly, through a template parameter or through another lambda
// that captured it; creating a closure does not run it
// CHECK: ex::call_returned O(count(values)*n_scenarios)
// CHECK: ex::run_through_template O(count(values)*n_scenarios)
// CHECK: ex::run_wrapped O(count(values)*n_scenarios)
// CHECK: ex::single_thread_job O(1)
// CHECK: ex::lambda_argument O(count(values))

#include <functional>
#include <thread>
#include <utility>
#include <vector>

namespace ex {
auto single_thread_job(std::vector<int> &values) {
    return [&values](int n_scenarios) {
        for (int scenario = 0; scenario < n_scenarios; ++scenario) {
            for (int &value : values) {
                value = scenario;
            }
        }
    };
}

template <class Job> void job_dispatch(Job job, int n_scenarios) { job(n_scenarios); }

void call_returned(std::vector<int> &values, int n_scenarios) { single_thread_job(values)(n_scenarios); }

void run_through_template(std::vector<int> &values, int n_scenarios) {
    auto job = single_thread_job(values);
    job_dispatch(job, n_scenarios);
}

void run_in_thread(std::vector<int> &values, int n_scenarios) {
    std::jthread thread{single_thread_job(values), n_scenarios};
}

void run_in_threads(std::vector<int> &values, int n_scenarios) {
    auto job = single_thread_job(values);
    std::vector<std::jthread> threads;
    threads.emplace_back(job, n_scenarios);
}

void run_invoked(std::vector<int> &values, int n_scenarios) { std::invoke(single_thread_job(values), n_scenarios); }

template <class Run> auto call_with(Run run) {
    return [run_ = std::move(run)](int scenario) { run_(scenario); };
}

void run_wrapped(std::vector<int> &values, int n_scenarios) {
    auto calculate_scenario = call_with([&values](int scenario) {
        for (int &value : values) {
            value = scenario;
        }
    });
    for (int scenario = 0; scenario < n_scenarios; ++scenario) {
        calculate_scenario(scenario);
    }
}

void lambda_argument(std::vector<int> &values) {
    job_dispatch(
        [&values](int scenario) {
            for (int &value : values) {
                value = scenario;
            }
        },
        0);
}
} // namespace ex
