// treiber.hpp — the classic lock-free stack: a singly-linked list whose head
// is ONE atomic pointer, arbitrated with compare-and-swap.
//
// Interview topics covered:
//  * compare_exchange_weak vs compare_exchange_strong: weak is ALLOWED to
//    fail spuriously (head unchanged, still false) — harmless inside a retry
//    loop, and often the cheaper instruction sequence (it maps naturally to
//    load-linked/store-conditional). Strong never fails spuriously.
//  * THE ABA PROBLEM: CAS compares a pointer VALUE, not history. A thread
//    reads head == A; meanwhile another thread pops A, pops B, and pushes a
//    node that reuses A's address. The list is now completely different, but
//    head == A again — so the stalled thread's CAS(head, A, ...) SUCCEEDS on
//    state it never validated. A -> B -> A is invisible to CAS.
//  * fixes for ABA (prose in the chapter, §6.14): tagged pointers (stamp a
//    counter into the low bits of the head pointer so A->B->A changes the
//    tag), hazard pointers / epoch-based reclamation (never reuse an address
//    while any thread might still hold it), or never reuse addresses at all.
//
// This teaching version takes the third road: pop() UNLINKS a node but never
// frees it — dead nodes are parked on a `recycled_` list and freed by the
// destructor. Because no address is ever reused while the stack is running,
// a stalled CAS can never be fooled by A -> B -> A, and a doomed reader can
// never read freed memory. The price: memory grows with the total number of
// pushes ever made. Production stacks DO reuse memory — that is exactly why
// they need tagged pointers / hazard pointers / epochs (the chapter's prose).
#pragma once

#include <atomic>
#include <utility>

namespace conc {

template<class T>
class treiber_stack {
    struct node {
        T value;
        node* next;           // link in the stack (read by pop's CAS; never written after publish)
        node* recycled_next;  // link in the reclamation list (written only after unlinking)
    };

    std::atomic<node*> head_{nullptr};
    std::atomic<node*> recycled_{nullptr};   // dead nodes, deferred-reclamation list

public:
    // A user-declared (even deleted) copy ctor suppresses the implicit
    // default ctor — declare it explicitly (as std::mutex does).
    treiber_stack() = default;

    treiber_stack(const treiber_stack&) = delete;
    treiber_stack& operator=(const treiber_stack&) = delete;

    // No concurrent operations allowed while draining.
    ~treiber_stack() {
        node* n = head_.exchange(nullptr, std::memory_order_relaxed);
        while (n != nullptr) {
            node* next = n->next;
            delete n;
            n = next;
        }
        node* r = recycled_.exchange(nullptr, std::memory_order_relaxed);
        while (r != nullptr) {
            node* next = r->recycled_next;
            delete r;
            r = next;
        }
    }

    void push(T v) {
        node* n = new node{std::move(v), nullptr, nullptr};
        // `expected` is a SEPARATE variable from the node pointer: on a
        // failed CAS it is reloaded with the current head, and the node must
        // be re-linked against it before retrying. (Alias them to one
        // variable and the retry CASes the head to itself — a silent no-op.)
        node* expected = head_.load(std::memory_order_relaxed);
        n->next = expected;
        // compare_exchange_WEAK: may fail spuriously — inside this retry loop
        // that is harmless, and on success the node is published with RELEASE.
        while (!head_.compare_exchange_weak(expected, n,
                                            std::memory_order_release,   // publish the node
                                            std::memory_order_relaxed)) {
            n->next = expected;              // head moved: re-link, retry
        }
    }

    bool try_pop(T& out) {
        node* old_head = head_.load(std::memory_order_relaxed);
        for (;;) {
            if (old_head == nullptr) return false;            // empty
            // On failure, `old_head` is updated to the current head — retry.
            // On success, the node is unlinked with ACQUIRE (pull its field).
            if (head_.compare_exchange_weak(old_head, old_head->next,
                                            std::memory_order_acquire,
                                            std::memory_order_relaxed))
                break;
        }
        out = std::move(old_head->value);
        // Deferred reclamation: park the dead node instead of deleting it.
        // Its address must not be reused while another thread might still be
        // mid-CAS against it — that window is exactly where ABA lives.
        node* recycled = recycled_.load(std::memory_order_relaxed);
        do {
            old_head->recycled_next = recycled;
        } while (!recycled_.compare_exchange_weak(recycled, old_head,
                                                  std::memory_order_release,
                                                  std::memory_order_relaxed));
        return true;
    }

    bool empty() const noexcept {
        return head_.load(std::memory_order_relaxed) == nullptr;
    }
};

} // namespace conc