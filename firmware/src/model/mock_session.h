#pragma once
// R7: "m live" restores. A mock board runs on the live PhaseTracker and Director, so the mock's states (and its
// frozen ts) would otherwise leak into the real view: e.g. a real final, then a mock "in", then the real final again
// would count as a final first seen this boot (fresh, new postSince). MockSession snapshots both on entering mock
// mode and puts them back on leaving it. Portable: both are fixed-size value types, no heap.
#include "director.h"
#include "phase.h"

class MockSession {
 public:
  enum class Edge : unsigned char { None, Entered, Left };

  // Call every loop with the board's mock flag BEFORE tracker.update / director.tick. Entered: p and d were saved
  // (the mock then runs on them). Left: p and d are restored to the saved state (call queue.clearMock() too).
  Edge update(bool mock, PhaseTracker &p, Director &d) {
    if (mock == inMock_) return Edge::None;
    inMock_ = mock;
    if (mock) {
      savedTracker_ = p;
      savedDirector_ = d;
      return Edge::Entered;
    }
    p = savedTracker_;
    d = savedDirector_;
    d.dropAlertCard();
    return Edge::Left;
  }
  bool inMock() const { return inMock_; }

 private:
  bool inMock_ = false;
  PhaseTracker savedTracker_;
  Director savedDirector_;
};
