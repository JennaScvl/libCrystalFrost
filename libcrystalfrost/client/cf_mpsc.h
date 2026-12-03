/*
 * libcrystalfrost - cf::MpscList: a lock-free multi-producer, single-consumer
 * hand-off list.
 *
 * Why: Unity's main thread must never wait on a lock the library's threads can
 * hold. Producers (any thread) push with a compare-and-swap onto an atomic
 * intrusive singly linked list; the one consumer takes the whole list with a
 * single atomic exchange and reverses it into arrival (FIFO) order. Neither
 * side ever waits for the other: a producer's CAS only retries when another
 * producer (or the consumer's take) changed the head in between, and the
 * consumer's take is one exchange (wait-free).
 *
 * The consumer never removes single nodes, so the head can't be popped and
 * re-pushed under a producer (no ABA problem).
 *
 * Nodes are allocated by the producer and freed by the consumer.
 *
 * This library is derived from the Firestorm viewer and is licensed under
 * the GNU Lesser General Public License, version 2.1.
 */
#pragma once

#include <atomic>
#include <cstddef>
#include <utility>

namespace cf
{
    template <class T>
    class MpscList
    {
    public:
        MpscList() = default;
        MpscList(const MpscList&) = delete;
        MpscList& operator=(const MpscList&) = delete;

        ~MpscList()
        {
            freeNodes(mHead.exchange(nullptr, std::memory_order_acquire));
        }

        void push(T&& value)
        {
            Node* node = new Node{ std::move(value), nullptr };
            mSize.fetch_add(1, std::memory_order_relaxed);
            node->next = mHead.load(std::memory_order_relaxed);
            while (!mHead.compare_exchange_weak(node->next, node, std::memory_order_release, std::memory_order_relaxed))
            {
            }
        }

        template <class F>
        void drain(F&& f)
        {
            Node* node = mHead.exchange(nullptr, std::memory_order_acquire);
            if (!node)
            {
                return;
            }
            Node* fifo = nullptr;
            size_t count = 0;
            while (node)
            {
                Node* next = node->next;
                node->next = fifo;
                fifo = node;
                node = next;
                ++count;
            }
            mSize.fetch_sub(count, std::memory_order_relaxed);

            struct Remaining
            {
                Node* node;
                ~Remaining() { freeNodes(node); }
            } remaining{ fifo };
            while (remaining.node)
            {
                Node* current = remaining.node;
                f(current->value);
                remaining.node = current->next;
                delete current;
            }
        }

        bool empty() const
        {
            return mHead.load(std::memory_order_relaxed) == nullptr;
        }

        size_t sizeApprox() const
        {
            return mSize.load(std::memory_order_relaxed);
        }

    private:
        struct Node
        {
            T     value;
            Node* next;
        };

        static void freeNodes(Node* node)
        {
            while (node)
            {
                Node* next = node->next;
                delete node;
                node = next;
            }
        }

        std::atomic<Node*>  mHead{ nullptr };
        std::atomic<size_t> mSize{ 0 };
    };
}
