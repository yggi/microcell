// The cells bench on the computer (tools/cells_bench/run.sh): the board's code, its clock std::chrono's. The shares are
// of this computer's core, a reference for the board's numbers, not a measure of them.
#include <chrono>
#include <memory>
#include <thread>

#include "src/bench.h"

int main() {
  using namespace cells_bench;
  auto clock = [] {
    return static_cast<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
  };
  static Result results[COUNT];
  Summary sum;
  std::puts(HEAD);
  char l[256];
  for (int i = 0; i < COUNT; ++i) {
    results[i] = measure(ALL[i], clock, [] {});
    line(l, sizeof(l), results[i], "heap");
    std::puts(l);
    sum.add(results[i]);
  }
  sum.text(l, sizeof(l), "heap");
  std::puts(l);
  static PieceResult pieces[PIECE_COUNT];
  PieceSummary ps;
  std::puts(PIECE_HEAD);
  for (int i = 0; i < PIECE_COUNT; ++i) {
    pieces[i] = measurePiece(PIECES[i], clock, [] {});
    pieceLine(l, sizeof(l), pieces[i]);
    std::puts(l);
    ps.add(pieces[i]);
  }
  ps.text(l, sizeof(l));
  std::puts(l);
  // live: core 0 a thread laying every millisecond, core 1 this one, 2 s a piece
  static LiveResult played[PIECE_COUNT];
  LiveSummary ls;
  std::puts(LIVE_HEAD);
  for (int i = 0; i < PIECE_COUNT; ++i) {
    auto live = std::make_unique<Live>();
    if (live->begin(PIECES[i], &played[i])) {
      std::thread core0([&] {
        while (!live->done()) {
          live->lay(clock);
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      });
      live->play(2, clock, [](int64_t us) { std::this_thread::sleep_for(std::chrono::microseconds(us)); }, &played[i]);
      core0.join();
      live->finish(&played[i]);
    }
    liveLine(l, sizeof(l), played[i]);
    std::puts(l);
    ls.add(played[i]);
  }
  ls.text(l, sizeof(l));
  std::puts(l);
  return sum.played > 0 && ps.refused == 0 && ls.played > 0 && ls.late == 0 ? 0 : 1;
}
