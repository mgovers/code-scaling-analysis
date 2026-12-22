// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// A virtual call costs what its overriders cost. If there are none here, they are in another source file. An overrider
// that is only declared here is not known either.
//
// CHECK: ex::pure O(n*unknown(ex::Shape::area))
// CHECK: ex::not_pure O(unknown(ex::Shape::name))
// CHECK: ex::one_declared O(m + unknown(ex::Second::run))
// CHECK: ex::by_destructor O(unknown(ex::SecondBase::~SecondBase))
// CHECK: ex::by_only_destructor O(unknown(ex::Shape::~Shape))
// CHECK: ex::by_destructors O(count(v)*unknown(ex::Shape::~Shape))
//
// The class of the object is known here, but not what its function costs.
// CHECK: ex::declared_by_value O(unknown(ex::Remote::name)) incomplete
// CHECK: ex::declared_in_base O(unknown(ex::Remote::name)) incomplete
// CHECK: ex::declared_in_final O(unknown(ex::RemoteLast::name)) incomplete
//
// Controls: these calls are to one function, which is visible. The overrider of `Named::name` is linear, so that a call
// that takes it into account although it cannot run is not constant.
// CHECK: ex::by_value O(1) complete
// CHECK: ex::qualified O(1) complete
// CHECK: ex::final_class O(1) complete
// CHECK: ex::overrider_in_base O(count(values)) complete
// CHECK: ex::overrider_of_parameter O(m) complete
// CHECK: ex::known O(m) complete
// CHECK: ex::known_destructor O(1) complete

#include <vector>

namespace ex {
struct Shape {
    virtual ~Shape() = default;
    virtual double area() const = 0;
    virtual int name() const { return 0; }
};
double pure(Shape const &shape, int n) {
    double sum = 0;
    for (int i = 0; i < n; ++i) {
        sum += shape.area();
    }
    return sum;
}
int not_pure(Shape const &shape) { return shape.name(); }

struct Job {
    virtual void run(int n) = 0;
};
struct First : Job {
    void run(int n) override {
        for (int i = 0; i < n; ++i) {
        }
    }
};
struct Second : Job {
    void run(int n) override;
};
void one_declared(Job &job, int m) { job.run(m); }

struct FirstBase {
    virtual ~FirstBase() = default;
};
struct SecondBase : FirstBase {
    ~SecondBase() override;
};
void by_destructor(FirstBase *object) { delete object; }

struct Named {
    virtual int name() const { return 1; }
};
struct Slow : Named {
    int name() const override {
        int sum = 0;
        for (int x : values) {
            sum += x;
        }
        return sum;
    }
    std::vector<int> values;
};
int by_value() {
    Named named;
    return named.name();
}
int qualified(Named const &named) { return named.Named::name(); }
struct Last final : Named {
    int name() const override { return 2; }
};
int final_class(Last const &last) { return last.name(); }
struct Task {
    virtual void run(int n) = 0;
};
struct OnlyTask : Task {
    void run(int n) override {
        for (int i = 0; i < n; ++i) {
        }
    }
};
void known(Task &task, int m) { task.run(m); }

void by_only_destructor(Shape *shape) { delete shape; }
void by_destructors(std::vector<Shape *> const &v) {
    for (auto *shape : v) {
        delete shape;
    }
}
struct Remote : Named {
    int name() const override;
};
struct RemoteLast final : Named {
    int name() const override;
};
int declared_by_value() {
    Remote remote;
    return remote.name();
}
int declared_in_base() {
    Remote remote;
    return static_cast<Named const &>(remote).name();
}
int declared_in_final(RemoteLast const &last) { return static_cast<Named const &>(last).name(); }
int overrider_in_base() {
    Slow slow;
    return static_cast<Named const &>(slow).name();
}
void overrider_of_parameter(int m) {
    OnlyTask task;
    static_cast<Task &>(task).run(m);
}
struct Closing {
    virtual ~Closing() = default;
};
struct ClosingPlain final : Closing {};
void known_destructor(ClosingPlain *object) { delete object; }
} // namespace ex
