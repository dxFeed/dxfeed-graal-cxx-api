// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/dialog.hpp>

namespace portals {
class Menu;
class MenuBar;
} // namespace portals

namespace portals::ui::detail {
struct SceneActivity;
}

namespace portals::detail {
struct DialogHostRecord;
struct MessageRecord;
struct TooltipStore;

// One callback-free batch owns these observations; only a successful passive commit advances its witnesses.
struct PassiveDialogGeometry {
  Node<OverlayHost> host;
  Node<Widget> layer;
  Node<Widget> anchor;
  DialogPlacement placement{DialogPlacement::BELOW_START};
  const TooltipStore *store{};
  NodeGeometry hostGeometry;
  NodeGeometry anchorGeometry;
  bool anchorVisible{};
  std::optional<CellPoint> pointer;
  std::uint64_t anchorInputRevision{};
  std::uint64_t geometryRevision{};
  std::uint64_t inputGeneration{};
  std::uint64_t focusGeneration{};
};

struct DialogRecord {
  Node<Dialog> root;
  Node<Widget> panel;
  Node<Widget> body;
  Node<Button> close;
  Node<Widget> anchor;
  Node<Widget> initialFocus;
  Node<Menu> popupMenu; ///< Optional logical popup plane; ordinary dialogs retain their existing policy.
  Node<MenuBar> menuBar; ///< Optional body owner; only its own top activation admits header input.
  DialogOptions options;
  std::uint64_t activationRevision{};
  std::uint64_t normalizedInputGeneration{};
  std::weak_ptr<DialogHostRecord> host;
  std::weak_ptr<MessageRecord> message;
  std::shared_ptr<std::function<std::expected<void, TreeError>(DialogDismissReason)>> dismissed;
  bool passive{}; ///< Passive tooltip layers never participate in physical hit testing.
  bool ready{};
  bool open{};
  bool keepDisabledPicture{};
  bool retired{};
};

struct DialogHostRecord {
  Node<OverlayHost> root;
  Node<Widget> body;
  Node<Button> close;
  std::vector<std::shared_ptr<DialogRecord>> layers = std::vector<std::shared_ptr<DialogRecord>>(0);
  std::size_t maximum{};
  bool operating{};
  bool staging{};
  bool ready{};
  bool retired{};
  std::weak_ptr<ui::detail::SceneActivity> choiceOwner;
};
} // namespace portals::detail
