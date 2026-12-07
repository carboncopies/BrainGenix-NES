//=================================================================//
// This file is part of the BrainGenix-NES Neuron Emulation System //
//=================================================================//

/*
    Description: This file provides thread safe STL container templates.
    Additional Notes: None
    Date Created: 2026-06-06
*/

#pragma once

// Standard Libraries (BG convention: use <> instead of "")
#include <memory>
#include <shared_mutex>
#include <vector>

namespace BG {
namespace NES {

// Thread-safe registry of objects addressed by a permanent index (their ID).
//
// Objects are held by std::shared_ptr. remove() drops the registry's
// reference, so the object is freed only when the last user lets go of it:
// a request thread that took a reference with get() keeps the object valid
// until it finishes, even if the object is removed meanwhile. read() returns
// a plain pointer for code that already holds such a reference (or runs on a
// thread the object owner joins before removal).
template <typename T>
class ConcurrentUniquePtrRegistry {
private:
    std::vector<std::shared_ptr<T>> vec;
    mutable std::shared_mutex smtx;

public:
    // 1. Read: Returns a non-const raw pointer so contents can be modified.
    // The pointer stays valid only while someone holds a reference (see get()).
    T* read(size_t index) const {
        std::shared_lock<std::shared_mutex> lock(smtx);
        if (index >= vec.size()) {
            return nullptr; 
        }
        return vec[index].get(); // Returns T* (can be nullptr)
    }

    // 1b. Get: Returns a shared reference that keeps the object alive while held.
    std::shared_ptr<T> get(size_t index) const {
        std::shared_lock<std::shared_mutex> lock(smtx);
        if (index >= vec.size()) {
            return nullptr;
        }
        return vec[index];
    }

    // 2. Extend: Appends a new item and returns its assigned ID (index)
    size_t append(std::unique_ptr<T> item) {
        std::unique_lock<std::shared_mutex> lock(smtx);
        vec.push_back(std::shared_ptr<T>(std::move(item)));
        return vec.size() - 1; // The index acts as a permanent ID
    }

    // 3. Mark Deleted: Drops the registry's reference and sets the slot to null.
    // Does not shrink the vector, preserving all other element indices.
    // The object is freed here unless someone still holds a reference from get().
    void remove(size_t index) {
        std::shared_ptr<T> released;
        {
            std::unique_lock<std::shared_mutex> lock(smtx);
            if (index < vec.size()) {
                released.swap(vec[index]);
            }
        }
        // released goes out of scope here, outside the lock, so a large
        // object is not destroyed while other threads wait on the registry.
    }

    size_t size() const {
        std::shared_lock<std::shared_mutex> lock(smtx);
        return vec.size();
    }
};

}; // Close Namespace NES
}; // Close Namespace BG
