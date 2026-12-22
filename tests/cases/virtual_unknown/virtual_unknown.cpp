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
//
// controls: these calls are to one function, which is visible
// CHECK: ex::by_value O(1)
// CHECK: ex::qualified O(1)
// CHECK: ex::final_class O(1)
// CHECK: ex::known O(m)

namespace ex {
struct Shape {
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
} // namespace ex
