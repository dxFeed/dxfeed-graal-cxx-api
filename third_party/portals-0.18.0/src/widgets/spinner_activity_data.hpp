// Copyright (c) 2026 Ben Gordon.
// SPDX-License-Identifier: MIT
// Adapted from cli-kit 2b892172d279584452d2340d90168ed527df89b2/spinners.json.
// Full permission notice: vendor/cli-kit/LICENSE.txt.
#pragma once

#include <portals/spinner.hpp>
#include <span>

namespace portals::detail {
struct ActivitySequence {
  std::string_view name;
  SchedulerTime interval;
  std::string_view frames;
  std::span<const std::uint32_t> holds;
};

inline constexpr std::array<std::uint32_t, 7> ACTIVITY_HOLDS_0{1, 1, 1, 2, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 7> ACTIVITY_HOLDS_1{1, 1, 1, 2, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_2{1, 1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 6> ACTIVITY_HOLDS_3{2, 2, 2, 2, 4, 4};
inline constexpr std::array<std::uint32_t, 13> ACTIVITY_HOLDS_4{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 4};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_5{3, 1, 1, 3};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_6{2, 1, 1, 1, 3};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_7{6, 1, 1, 2, 6};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_8{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 2> ACTIVITY_HOLDS_9{1, 1};
inline constexpr std::array<std::uint32_t, 18> ACTIVITY_HOLDS_10{2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2};
inline constexpr std::array<std::uint32_t, 10> ACTIVITY_HOLDS_11{1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 32> ACTIVITY_HOLDS_12{1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 6, 12,
                                                                 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 6, 12};
inline constexpr std::array<std::uint32_t, 8> ACTIVITY_HOLDS_13{1, 1, 1, 1, 1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_14{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_15{1, 1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 10> ACTIVITY_HOLDS_16{3, 1, 1, 1, 1, 1, 1, 1, 1, 9};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_17{5, 2, 2, 2, 9};
inline constexpr std::array<std::uint32_t, 6> ACTIVITY_HOLDS_18{1, 1, 1, 1, 5, 1};
inline constexpr std::array<std::uint32_t, 7> ACTIVITY_HOLDS_19{1, 1, 1, 2, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_20{3, 3, 3, 11};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_21{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 15> ACTIVITY_HOLDS_22{3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 3};
inline constexpr std::array<std::uint32_t, 12> ACTIVITY_HOLDS_23{1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 4};
inline constexpr std::array<std::uint32_t, 2> ACTIVITY_HOLDS_24{1, 1};
inline constexpr std::array<std::uint32_t, 8> ACTIVITY_HOLDS_25{2, 2, 2, 2, 2, 2, 2, 2};
inline constexpr std::array<std::uint32_t, 5> ACTIVITY_HOLDS_26{2, 2, 2, 3, 1};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_27{2, 2, 2, 2};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_28{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_29{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 4> ACTIVITY_HOLDS_30{1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 6> ACTIVITY_HOLDS_31{1, 1, 1, 1, 2, 2};
inline constexpr std::array<std::uint32_t, 8> ACTIVITY_HOLDS_32{1, 1, 1, 1, 1, 1, 1, 1};
inline constexpr std::array<std::uint32_t, 1> ACTIVITY_HOLDS_33{1};

inline constexpr std::array<ActivitySequence, 34> ACTIVITY_SEQUENCES{{
  {"thinking", 200, "◌\n○\n◎\n◉\n◎\n○\n◌", ACTIVITY_HOLDS_0},
  {"searching", 100, "●···\n·●··\n··●·\n···●\n··●·\n·●··\n●···", ACTIVITY_HOLDS_1},
  {"reading", 200, "▬╍╍╍\n╍▬╍╍\n╍╍▬╍\n╍╍╍▬\n╍╍╍╍", ACTIVITY_HOLDS_2},
  {"writing", 100, "█   \n▪█  \n▪▪█ \n▪▪▪█\n▪▪▪ \n▪▪▪█", ACTIVITY_HOLDS_3},
  {"installing", 100, "▁▁▁▁\n▔▁▁▁\n▀▁▁▁\n▄▁▁▁\n▄▔▁▁\n▄▀▁▁\n▄▄▁▁\n▄▄▔▁\n▄▄▀▁\n▄▄▄▁\n▄▄▄▔\n▄▄▄▀\n▄▄▄▄", ACTIVITY_HOLDS_4},
  {"compiling", 100, "▌  ▐\n▐  ▌\n ▌▐ \n ▐▌ ", ACTIVITY_HOLDS_5},
  {"runningTests", 200, "○○○○\n○●○○\n○●○●\n●●○●\n●●●●", ACTIVITY_HOLDS_6},
  {"retrying", 100, "●··▕\n·●·▕\n··●▕\n··●▐\n··●▕", ACTIVITY_HOLDS_7},
  {"thinkingDeeper", 400, "◐\n◓\n◑\n◒", ACTIVITY_HOLDS_8},
  {"waitingForYou", 500, "◉\n○", ACTIVITY_HOLDS_9},
  {"deploying", 100, "▁▁▁\n▂▁▁\n▃▁▁\n▄▁▁\n▅▂▁\n▆▃▁\n▇▄▁\n█▅▂\n▀▆▃\n▔▇▄\n █▅\n▁▀▆\n▁▔▇\n▁ █\n▁▁▀\n▁▁▔\n▁▁ \n▁▁▁",
   ACTIVITY_HOLDS_10},
  {"planning", 100, "⠋\n⠙\n⠹\n⠸\n⠼\n⠴\n⠦\n⠧\n⠇\n⠏", ACTIVITY_HOLDS_11},
  {"randomSelection", 100,
   "○○○●\n○○●○\n○●○○\n○○●○\n○○○●\n○○●○\n●○○○\n○●○○\n○○○●\n○●○○\n○○○●\n○○●○\n●○○○\n○●○○\n○○●○\n··●·\n●○○○\n○○●○\n○○○●\n○"
   "○●○\n○●○○\n●○○○\n○○○●\n○●○○\n○○●○\n○●○○\n●○○○\n○●○○\n●○○○\n○○●○\n●○○○\n●···",
   ACTIVITY_HOLDS_12},
  {"streaming", 100, "▁▃▅▇\n▃▅▇█\n▅▇█▇\n▇█▇▅\n█▇▅▃\n▇▅▃▁\n▅▃▁▃\n▃▁▃▅", ACTIVITY_HOLDS_13},
  {"spinningUp", 100, "|\n/\n-\n\\", ACTIVITY_HOLDS_14},
  {"undoing", 100, "···◀\n··◀◀\n·◀◀·\n◀◀··\n◀···", ACTIVITY_HOLDS_15},
  {"handingOff", 100, "◉···\n◉›··\n◉·›·\n◉··›\n◉··●\n◉›·●\n◉·›●\n◉·●●\n◉›●●\n◉●●●", ACTIVITY_HOLDS_16},
  {"compacting", 100, "░░░░\n▒░░ \n▒▒  \n▓░  \n█   ", ACTIVITY_HOLDS_17},
  {"reviewing", 200, "····\n✔···\n✔✔··\n✔✔✘·\n✔✔✘✔\n····", ACTIVITY_HOLDS_18},
  {"connecting", 100, "●──○\n○•─○\n○─•○\n○──●\n○─•○\n○•─○\n●──○", ACTIVITY_HOLDS_19},
  {"findingTheBug", 100, "████\n██··\n·█··\n·▐··", ACTIVITY_HOLDS_20},
  {"rateLimited", 500, "◷\n◶\n◵\n◴", ACTIVITY_HOLDS_21},
  {"delegating", 100, " ●  \n•●• \n●●● \n○●● \n●○● \n●●○ \n○●● \n●○● \n●●○ \n○●● \n●○● \n●●○ \n●●● \n•●• \n ●  ",
   ACTIVITY_HOLDS_22},
  {"callingTools", 100, "▁▁▁▁\n▂▁▂▁\n▃▂▄▂\n▄▃▅▂\n▅▄▇▃\n▆▄█▄\n▇▅█▄\n█▆█▅\n█▇█▅\n█▇█▆\n███▇\n████", ACTIVITY_HOLDS_23},
  {"askingToRun", 500, "y/n▌\ny/n ", ACTIVITY_HOLDS_24},
  {"clicking", 100, "▶   \n ▶  \n  ▶ \n   ▶\n   ◉\n   ○\n   ◉\n    ", ACTIVITY_HOLDS_25},
  {"remembering", 100, "●  □\n ● □\n  ●□\n   ■\n   □", ACTIVITY_HOLDS_26},
  {"fixingConflicts", 200, "<<<<\n====\n>>>>\n    ", ACTIVITY_HOLDS_27},
  {"sleeping", 500, "z   \nzZ  \nzZz \n    ", ACTIVITY_HOLDS_28},
  {"spending", 500, "$   \n$$  \n$$$ \n$$$$", ACTIVITY_HOLDS_29},
  {"goingInCircles", 200, "→\n↓\n←\n↑", ACTIVITY_HOLDS_30},
  {"doubleChecking", 200, "○\n◔\n◑\n◕\n●\n✔", ACTIVITY_HOLDS_31},
  {"listening", 100, "▁▃▁ \n▂▅▂ \n▃▇▃ \n▅█▅ \n▃▇▃ \n▂▅▂ \n▁▃▁ \n▁▂▁ ", ACTIVITY_HOLDS_32},
  {"done", 1000, "✔", ACTIVITY_HOLDS_33},
}};
} // namespace portals::detail
