// SPDX-FileCopyrightText: Martijn Govers <martygovers@hotmail.com>
//
// SPDX-License-Identifier: MPL-2.0

// Which function a virtual call runs depends on its object, never on its arguments. The templates here are not
// instantiated, so that the calls in them are not resolved yet. They are incomplete, like everything that depends on
// template parameters.
//
// The class of the object depends on a template parameter. `Sink::reserve` itself takes n steps and `Sink::flush` is
// constant, but an overrider can be anywhere.
// CHECK: ex::with_number O(m + unknown(ex::Sink::reserve)) incomplete
// CHECK: ex::without_arguments O(unknown(ex::Sink::flush)) incomplete
// CHECK: ex::dependent_value O(unknown(ex::Sink::flush)) incomplete
//
// The object can be a `Node`, of which `merge` takes n steps. That the argument is a `Leaf` does not matter.
// CHECK: ex::with_other_object O(m) incomplete
//
// A member pointer to a virtual function calls the overrider too, and there is none here.
// CHECK: ex::by_member_pointer O(unknown(ex::Shape::name)) incomplete
//
// `sink.Sink<T>::reserve` runs that function, whatever the object is: m steps, also if the class of the object
// overrides it without `virtual`. In the same way, `leaf.Node::merge` is not the constant function of `Leaf`. But
// there, `m` is a `T`, and converting that to an `int` can cost anything. (A local object is not resolved either, see
// qualified_objects.)
//
// CHECK: ex::qualified_in_base O(m) incomplete
// CHECK: ex::qualified O(unknown(merge)) incomplete
//
// Controls: the class of the object is known, and its function is constant. The other one that the call could run is
// linear.
// CHECK: ex::known_in_template O(1) incomplete
// CHECK: ex::known_by_member_pointer O(1) complete
// CHECK: ex::known_operator O(1) complete

namespace ex {
template <typename T> struct Sink {
    virtual void reserve(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    virtual void flush() {}
};
template <typename T> void with_number(Sink<T> *sink, int m) { sink->reserve(m); }
template <typename T> void without_arguments(Sink<T> *sink) { sink->flush(); }
template <typename T> void dependent_value() {
    Sink<T> sink;
    sink.flush();
}
template <typename T> struct NoSink : Sink<T> {
    void reserve(int /* n */) override {}
};
template <typename T> void qualified_in_base(NoSink<T> &sink, int m) { sink.template Sink<T>::reserve(m); }

struct Node {
    virtual void merge(Node const & /* other */, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
    virtual void merge(int /* n */) {} // an overload, so that a call with a `T` is not resolved
    virtual void operator()(Node const & /* other */, int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
struct Leaf final : Node {
    using Node::merge;
    void merge(Node const & /* other */, int /* n */) override {}
    void operator()(Node const & /* other */, int /* n */) override {}
};
template <typename T> void with_other_object(Node &node, Leaf const &leaf, T m) { node.merge(leaf, m); }
template <typename T> void known_in_template(Node const &node, T m) {
    Leaf leaf;
    leaf.merge(node, m);
}
template <typename T> void qualified(Node const &node, T m) {
    Leaf leaf;
    leaf.Node::merge(node, m);
}
void known_operator(Node const &node, int m) {
    Leaf leaf;
    static_cast<Node &>(leaf)(node, m);
}

struct Shape {
    virtual int name() const { return 0; }
};
int by_member_pointer(Shape const &shape) { return (shape.*&Shape::name)(); }

struct Task {
    virtual void run(int n) {
        for (int i = 0; i < n; ++i) {
        }
    }
};
struct NoTask : Task {
    void run(int /* n */) override {}
};
void known_by_member_pointer(int m) {
    NoTask task;
    (task.*&Task::run)(m);
}
} // namespace ex
