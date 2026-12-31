#pragma once

#include <Glassier/Runtime/View.h>

#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

// A program's own value, outside any view: what the views of several windows show and change, as an @Observable model is in SwiftUI. A view
// whose body reads it runs again when it is written, in every window that has one, whatever thread the window or the write is on.
//
//     struct Counter { Shared<int> count; Element body() { return Text(std::to_string(*count)); } };
//
// A State is one view's, and only its window reads it. What a GeometryReader or a lazy stack describes later than the body does not count as
// the body reading: read it before, and give them the value.
namespace Glassier::Runtime {

namespace Detail {

// The views that read a value, each until its body runs again. Any thread.
class Readers {
public:
    // The view whose body runs on this thread, if one does.
    void Add();
    // Their bodies wait to run, in this thread's transaction, and their hosts are woken.
    void Tell();

private:
    std::mutex mutex_;
    std::vector<std::weak_ptr<StateBoxBase>> boxes_;
};

} // namespace Detail

template <class T>
class Shared {
public:
    //@own: a value of its own; a copy of the Shared is the same value
    explicit Shared(T initial = {}) : core_(std::make_shared<Core>(std::move(initial))) {}

    //@own: the value now, the view that asks told of the next one
    T Get() const {
        core_->readers.Add();
        const std::lock_guard<std::mutex> lock(core_->mutex);
        return core_->value;
    }
    T operator*() const { return Get(); }
    //@own: another value
    void Set(T value) const {
        {
            const std::lock_guard<std::mutex> lock(core_->mutex);
            std::swap(core_->value, value);
        }
        core_->readers.Tell();
    }
    const Shared& operator=(T value) const {
        Set(std::move(value));
        return *this;
    }
    // The value changed in place by `change(T&)`, which must not read or write this Shared.
    //@own: a read and a write in one, with no other between them
    template <class F>
    void Update(F change) const {
        {
            const std::lock_guard<std::mutex> lock(core_->mutex);
            change(core_->value);
        }
        core_->readers.Tell();
    }
    //@own: for a control that takes a Binding
    operator Binding<T>() const {
        return Binding<T>([held = *this] { return held.Get(); }, [held = *this](T value) { held.Set(std::move(value)); });
    }
    //@own: whether it is the same value, not an equal one
    bool operator==(const Shared& other) const { return core_ == other.core_; }

private:
    struct Core {
        explicit Core(T initial) : value(std::move(initial)) {}
        std::mutex mutex;   // of the value
        T value;
        Detail::Readers readers;
    };
    std::shared_ptr<Core> core_;
};

} // namespace Glassier::Runtime
