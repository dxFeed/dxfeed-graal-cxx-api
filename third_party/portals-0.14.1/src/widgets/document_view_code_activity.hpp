// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <memory>
#include <portals/document_view.hpp>
#include <portals/managed.hpp>

namespace portals::detail {
struct DocumentViewState;

/** @brief Attach optional worker syntax presentation to an existing readable DocumentView.
 * @param scene Existing managed UI owner and executor lifetime.
 * @param node Existing document node; its ordinary content activity remains independent.
 * @param lifetime Weak scene lifetime, never captured by a worker.
 * @param state Weak UI state; workers retain only immutable finite frames and source values.
 * The optional policy may still be absent while a setter stages admission;
 * service observes the policy only after the caller commits its UI transaction.
 * @return Admitted light UI activity or an attributed metadata/connection failure.
 * Full artifacts live only in BackgroundWorkerStorage. Cancellation retires light
 * leases/subscriptions and requests stop without joining or destroying heavy payloads on UI.
 */
std::expected<std::shared_ptr<ui::detail::SceneActivity>, ManagedError>
attachDocumentCodeActivity(ManagedScene &scene, Node<DocumentView> node, std::weak_ptr<const void> lifetime,
                           std::weak_ptr<DocumentViewState> state);
} // namespace portals::detail
