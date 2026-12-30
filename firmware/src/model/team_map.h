#pragma once
// Up to MAX_TEAMS picked teams: the ordered list, and per-team state keyed by Team. Portable: fixed arrays, no heap;
// both are cheap value types (the trackers holding a TeamMap are copied by the mock and evening snapshots).
#include <initializer_list>

#include "../gen/catalog_gen.h"

constexpr int MAX_TEAMS = 6;

// Team as a bit (the featured mask). Team::None has none.
static_assert(TEAM_COUNT <= 64, "teamBit needs a wider mask");
constexpr uint64_t teamBit(Team t) { return (int)t < TEAM_COUNT ? (uint64_t)1 << (int)t : 0; }

inline bool isTeam(Team t) { return (int)t < TEAM_COUNT; }
inline bool isLeague(Team t, League l) { return isTeam(t) && catalog(t).league == l; }
inline bool isHockey(Team t) { return isTeam(t) && catalog(t).league != League::Nfl; }

// The picked teams in display priority, without repeats.
struct TeamList {
  Team t[MAX_TEAMS];
  int n = 0;

  TeamList() {
    for (Team &x : t) x = Team::None;
  }
  TeamList(const Team *list, int count) : TeamList() {
    for (int i = 0; i < count; i++) add(list[i]);
  }
  TeamList(std::initializer_list<Team> list) : TeamList(list.begin(), (int)list.size()) {}

  // Unknown teams, repeats and everything past MAX_TEAMS are left out.
  void add(Team x) {
    if (isTeam(x) && n < MAX_TEAMS && !has(x)) t[n++] = x;
  }
  int indexOf(Team x) const {
    for (int i = 0; i < n; i++)
      if (t[i] == x) return i;
    return -1;
  }
  bool has(Team x) const { return indexOf(x) >= 0; }
  const Team *begin() const { return t; }
  const Team *end() const { return t + n; }
  bool operator==(const TeamList &o) const {
    if (n != o.n) return false;
    for (int i = 0; i < n; i++)
      if (t[i] != o.t[i]) return false;
    return true;
  }
  bool operator!=(const TeamList &o) const { return !(*this == o); }
};

template <typename T>
class TeamMap {
 public:
  T *find(Team t) {
    for (int i = 0; i < n_; i++)
      if (team_[i] == t) return &v_[i];
    return nullptr;
  }
  const T *find(Team t) const { return const_cast<TeamMap *>(this)->find(t); }

  // The team's entry, added with a default T when it has none. With MAX_TEAMS other teams stored, the last one gives
  // way; keepOnly on every list change keeps that from happening.
  T &get(Team t) {
    if (T *v = find(t)) return *v;
    const int i = n_ < MAX_TEAMS ? n_++ : MAX_TEAMS - 1;
    team_[i] = t;
    v_[i] = T();
    return v_[i];
  }

  // Drops every team that is not in the list.
  void keepOnly(const Team *list, int n) {
    int out = 0;
    for (int i = 0; i < n_; i++) {
      bool keep = false;
      for (int j = 0; j < n && !keep; j++) keep = list[j] == team_[i];
      if (!keep) continue;
      if (out != i) {
        team_[out] = team_[i];
        v_[out] = v_[i];
      }
      out++;
    }
    n_ = out;
  }
  void clear() { n_ = 0; }
  int size() const { return n_; }

 private:
  Team team_[MAX_TEAMS] = {};
  T v_[MAX_TEAMS] = {};
  int n_ = 0;
};
