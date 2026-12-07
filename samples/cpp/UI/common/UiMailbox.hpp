// Copyright (c) 2026 Devexperts LLC.
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

namespace dxfeed::ui {

/**
 * Hands the data of dxFeed callbacks over to the UI thread. It does not depend on any GUI or dxFeed type, so a sample
 * of another kind (for example, a terminal one) can reuse it together with its data store.
 *
 * Feed callbacks change the data from dxFeed-managed threads; the render loop takes a detached copy when anything has
 * changed. Updates are coalesced into the latest state instead of being queued, so feed callbacks do not depend on the
 * event loop of the window. Every subscription change starts a new generation: updates of an already closed model that
 * arrive late carry the old generation and are dropped.
 *
 * @tparam Data The guarded state. It is only touched under the lock of the mailbox.
 */
template <typename Data> class UiMailbox final {
    mutable std::mutex mutex_{};
    Data data_;
    std::uint64_t generation_{};
    bool dirty_{true};

    public:
    /// Creates a mailbox that owns the given initial state; the first take returns a view.
    explicit UiMailbox(Data data) : data_(std::move(data)) {
    }

    UiMailbox(const UiMailbox &) = delete;
    UiMailbox &operator=(const UiMailbox &) = delete;

    /**
     * Starts a new generation and lets the function change the state (usually to clear what belongs to the previous
     * subscription).
     *
     * @param change Called as `change(Data &)` under the lock.
     * @return The generation token that the listener of the new subscription must pass to apply().
     */
    template <typename Change> std::uint64_t reset(Change &&change) {
        const std::lock_guard lock{mutex_};

        ++generation_;
        std::forward<Change>(change)(data_);
        dirty_ = true;

        return generation_;
    }

    /**
     * Changes the state when the generation is still the current one.
     *
     * @param generation The token returned by reset() when the listener was created.
     * @param change Called as `change(Data &)` under the lock.
     * @return false when the generation is stale and the update was dropped.
     */
    template <typename Change> bool apply(std::uint64_t generation, Change &&change) {
        const std::lock_guard lock{mutex_};

        if (generation != generation_) {
            return false;
        }

        std::forward<Change>(change)(data_);
        dirty_ = true;

        return true;
    }

    /**
     * Changes the state regardless of the generation (data that does not belong to one subscription, for example a
     * status line).
     *
     * @param change Called as `change(Data &)` under the lock. It returns bool: false means that nothing was changed
     * and the view stays valid.
     */
    template <typename Change> void modify(Change &&change) {
        const std::lock_guard lock{mutex_};

        if (std::forward<Change>(change)(data_)) {
            dirty_ = true;
        }
    }

    /**
     * Takes a detached view when the state has changed since the previous call; this clears the dirty flag.
     *
     * @param project Called as `project(const Data &)` under the lock; its result is the view.
     * @return The view, or std::nullopt when the UI already has the current state.
     */
    template <typename Project>
    [[nodiscard]] auto takeIfDirty(Project &&project) -> std::optional<std::invoke_result_t<Project, const Data &>> {
        const std::lock_guard lock{mutex_};

        if (!dirty_) {
            return std::nullopt;
        }

        dirty_ = false;

        return std::forward<Project>(project)(data_);
    }
};

} // namespace dxfeed::ui
