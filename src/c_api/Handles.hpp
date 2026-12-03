// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include "../../include/dxfeed_graal_cpp_api/detail/Conf.hpp"
#include "Barrier.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

DXFCPP_BEGIN_NAMESPACE

namespace c_api {

/// The type of a handle, kept in its top byte.
enum class HandleType : std::uint8_t {
    BUILDER = 1,
    ENDPOINT = 2,
    PUBLISHER = 3,
    FEED = 4,
    SUBSCRIPTION = 5,
};

static_assert(sizeof(std::uintptr_t) >= sizeof(std::uint64_t), "a handle holds a type and a 56-bit id");

/**
 * @return A new id of a handle: one counter for the handles of all types, so ids are never reused and a handle of one
 * type is never a valid handle of another one.
 */
inline std::uint64_t nextHandleId() noexcept {
    static constinit std::atomic<std::uint64_t> lastId{0};

    return lastId.fetch_add(1, std::memory_order_relaxed) + 1;
}

/**
 * The objects behind the handles of one type of the C API.
 *
 * A handle is not a pointer: it is the type in the top byte and the id in the others. A handle that is freed, unknown or
 * of another type is not found. The registry is never destroyed, so a call during the exit of the process finds it
 * alive.
 *
 * @tparam Handle The type of the handle in the C API (a pointer to an incomplete struct).
 * @tparam Object The type of the object behind the handle.
 * @tparam type The type of the handle.
 */
template <typename Handle, typename Object, HandleType type> class HandleRegistry final {
    static constexpr unsigned TYPE_SHIFT = 56;
    static constexpr std::uint64_t ID_MASK = (std::uint64_t{1} << TYPE_SHIFT) - 1;

    mutable std::mutex mutex_{};
    std::unordered_map<std::uint64_t, std::shared_ptr<Object>> objects_{};

    HandleRegistry() = default;

    static std::uint64_t idOf(Handle handle) noexcept {
        const auto value = static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(handle));

        if ((value >> TYPE_SHIFT) != static_cast<std::uint64_t>(type)) {
            return 0;
        }

        return value & ID_MASK;
    }

  public:
    HandleRegistry(const HandleRegistry &) = delete;
    HandleRegistry &operator=(const HandleRegistry &) = delete;

    /// @return The registry, created on the first call and never destroyed.
    static HandleRegistry &getInstance() {
        static auto *instance = new HandleRegistry();

        return *instance;
    }

    /**
     * Registers an object.
     *
     * @param object The object.
     * @return Its new handle.
     */
    Handle add(std::shared_ptr<Object> object) {
        const auto id = nextHandleId();

        {
            std::lock_guard lock(mutex_);

            objects_.emplace(id, std::move(object));
        }

        return reinterpret_cast<Handle>(
            static_cast<std::uintptr_t>((static_cast<std::uint64_t>(type) << TYPE_SHIFT) | (id & ID_MASK)));
    }

    /**
     * @param handle A handle.
     * @return The object of the handle, or `nullptr` if the handle is freed, unknown or of another type.
     */
    std::shared_ptr<Object> find(Handle handle) const {
        const auto id = idOf(handle);

        if (id == 0) {
            return {};
        }

        std::lock_guard lock(mutex_);

        if (const auto found = objects_.find(id); found != objects_.end()) {
            return found->second;
        }

        return {};
    }

    /**
     * Unregisters a handle. The object is released by the caller, outside the lock of the registry.
     *
     * @param handle A handle.
     * @return The object of the handle, or `nullptr` if the handle is freed, unknown or of another type.
     */
    std::shared_ptr<Object> remove(Handle handle) {
        const auto id = idOf(handle);

        if (id == 0) {
            return {};
        }

        std::lock_guard lock(mutex_);

        if (const auto found = objects_.find(id); found != objects_.end()) {
            auto object = std::move(found->second);

            objects_.erase(found);

            return object;
        }

        return {};
    }

    /**
     * @param handle A handle argument.
     * @param name The name of the parameter, for the message.
     * @param kind What the handle should be, for the message, for example `an endpoint`.
     * @return The object of the handle.
     * @throws CApiError with DXFC_EC_INVALID_ARGUMENT if the handle is null, freed, unknown or of another type.
     */
    std::shared_ptr<Object> require(Handle handle, std::string_view name, std::string_view kind) const {
        requireNotNull(handle, name);

        auto object = find(handle);

        if (!object) {
            throw CApiError(DXFC_EC_INVALID_ARGUMENT, std::string{name} + " is not a valid handle of " +
                                                          std::string{kind} + " (freed, unknown or of another type)");
        }

        return object;
    }
};

} // namespace c_api

DXFCPP_END_NAMESPACE
