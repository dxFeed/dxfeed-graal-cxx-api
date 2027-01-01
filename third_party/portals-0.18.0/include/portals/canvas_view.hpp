// Copyright (c) 2026 ttldtor.
// SPDX-License-Identifier: BSL-1.0
#pragma once

#include <portals/frame_stream.hpp>
#include <portals/layout.hpp>
#include <variant>

namespace portals {
namespace detail {
struct CanvasViewState;
}

/** @brief Options for an aspect-preserving stream view. */
struct CanvasViewOptions {
  bool center{true};                                        ///< Center the fitted image in the arranged view.
  std::function<void(FramePresentationOutcome)> onFinished; ///< Optional UI-only, once-only terminal observer.
  bool allowUpscale{true}; ///< Allow enlargement above one graphics unit per source pixel.
};

/** @brief Owning attachment rejection; the caller retains its consumer on failure. */
using CanvasViewError = std::variant<RasterError, TreeError, SchedulerError>;

/** @brief Ready stream widget; Application owns admission, preparation and flush acknowledgement.
 * Construct through Application::canvasView. Removal retires admission without waiting for workers.
 */
class CanvasView final : public SizedWidget {
public:
  /** @brief Internal construction after host reservation.
   * @param state Non-null UI-only binding shared with the application service.
   * @throws std::invalid_argument If state is null.
   */
  explicit CanvasView(std::shared_ptr<detail::CanvasViewState> state);
  /** @brief Retire admission and callbacks without joining. */
  ~CanvasView() override;
  /** @brief Observe source and terminal presentation state on UI.
   * @return Owning snapshot, independent of the view's subsequent lifetime.
   */
  [[nodiscard]] FrameStreamSnapshot snapshot() const noexcept;
  /** @brief Retire the stream before widget reclamation. */
  void unmount() override;
  /** @brief Measure the offered viewport under the current checked sizing/style policy.
   * @param available Parent's available cell extent.
   * @return Normalized desired extent within effective bounds, or invalid-policy rejection.
   */
  std::expected<CellSize, TreeError> measure(CellSize available) override;
  /** @brief Remember the arranged local size.
   * @param local Parent-relative owning rectangle.
   * @return Success.
   */
  std::expected<void, TreeError> arrange(CellRect local) override;
  /** @brief Emit the latest taken image with an opaque presentation identity.
   * @param context Borrowed frame sink; never retained.
   * @return Success or checked paint rejection.
   */
  std::expected<void, TreeError> paint(PaintContext &context) override;

private:
  std::shared_ptr<detail::CanvasViewState> state_;
  CellSize size_{};
};
} // namespace portals
