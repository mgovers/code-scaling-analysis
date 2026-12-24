// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Input to compare two versions of the tool with src/compare/compare_tools.py, which reads the option below. It has
// much code that was not written for this tool. There are no expected results: the headers differ between systems.
//
// OPTION: path-filter=/include/

#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <bitset>
#include <charconv>
#include <chrono>
#include <complex>
#include <condition_variable>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <forward_list>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <print>
#include <queue>
#include <random>
#include <ranges>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <stack>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <valarray>
#include <variant>
#include <vector>

// all members of some templates: otherwise, only those that something uses have a result
template class std::deque<int>;
template class std::forward_list<int>;
template class std::list<int>;
template class std::map<int, std::string>;
template class std::set<int>;
template class std::unordered_map<int, std::string>;
template class std::valarray<int>;
template class std::vector<std::string>;

void algorithms(std::vector<int> &numbers, std::vector<std::string> &names) {
    std::sort(numbers.begin(), numbers.end());
    std::stable_sort(names.begin(), names.end());
    std::nth_element(numbers.begin(), numbers.begin(), numbers.end());
    std::next_permutation(numbers.begin(), numbers.end());
    std::rotate(names.begin(), names.begin(), names.end());
    std::inplace_merge(numbers.begin(), numbers.begin(), numbers.end());
    std::make_heap(numbers.begin(), numbers.end());
    std::sort_heap(numbers.begin(), numbers.end());
    std::ranges::sort(names);
    std::ranges::unique(numbers);
}
