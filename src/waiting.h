// Messages that have to wait: for room in the shared memory (plugin), or for the page (player).
// Nothing that decides whether music plays is ever dropped. Of the messages that replace each
// other, such as pause and resume, only the last one stays, so the list can't grow.
#pragma once
#include <stddef.h>
#include <utility>
#include <vector>

template <class T> class Waiting {
    struct One { T what; int kind; };
    std::vector<One> all;
public:
    static constexpr int PRESS = 0;     // a press of a button: each counts, but only so many
    static constexpr size_t MOST = 16;
    void add(T what, int kind) { // kind: messages of the same kind replace each other
        size_t presses = 0;
        for (size_t i = 0; i < all.size(); i++) {
            if (kind != PRESS && all[i].kind == kind) { all.erase(all.begin() + i); break; }
            presses += all[i].kind == PRESS;
        }
        if (kind == PRESS && presses >= MOST) return;
        all.push_back({std::move(what), kind});
    }
    bool has(int kind) const { for (const One &o : all) if (o.kind == kind) return true; return false; }
    bool empty() const { return all.empty(); }
    size_t size() const { return all.size(); }
    void clear() { all.clear(); }
    const T &first() const { return all.front().what; }
    void pop() { all.erase(all.begin()); }
};
