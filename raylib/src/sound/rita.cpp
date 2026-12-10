#include "sound/rita.hpp"

#include <algorithm>
#include <cmath>

namespace su57 {
namespace {

constexpr double DEFAULT_SECONDS = 0.6;
constexpr double GAP = 0.06;        // separacion entre piezas concatenadas
constexpr std::size_t MAX_QUEUE = 3;

double cooldown_for(Prio p) {
    switch (p) {
    case Prio::Critical: return 1.5;
    case Prio::Warning:  return 3.0;
    case Prio::Caution:  return 4.0;
    default:             return 8.0;
    }
}

const char* dir_id(int dir) {
    if (dir == 1) return "dir_right";
    if (dir == -1) return "dir_left";
    if (dir == 2) return "dir_front";
    if (dir == -2) return "dir_rear";
    return nullptr;
}

const char* elev_id(int elev) {
    if (elev > 0) return "dir_high";
    if (elev < 0) return "dir_low";
    return nullptr;
}

}  // namespace

void Rita::set_duration(const std::string& id, double seconds) {
    if (seconds > 0.02) durations_[id] = seconds;
}

void Rita::reset() {
    queue_.clear();
    next_allowed_.clear();
    now_ = 0.0;
    busy_left_ = 0.0;
    current_prio_ = Prio::Info;
}

double Rita::duration_of(const std::string& id) const {
    const auto it = durations_.find(id);
    return it == durations_.end() ? DEFAULT_SECONDS : it->second;
}

bool Rita::ready(const std::string& id) const {
    const auto it = next_allowed_.find(id);
    return it == next_allowed_.end() || now_ >= it->second;
}

void Rita::arm(const Entry& e) {
    const double until = now_ + cooldown_for(e.prio);
    for (const RitaClip& c : e.clips) next_allowed_[c.id] = until;
}

bool Rita::push(Entry e) {
    // Un aviso ya encolado no se repite: el piloto no necesita oir dos veces
    // lo mismo porque la condicion siga presente.
    for (const Entry& q : queue_)
        if (!q.clips.empty() && !e.clips.empty() &&
            q.clips.front().id == e.clips.front().id)
            return false;

    if (queue_.size() >= MAX_QUEUE) {
        // Lo critico entra igual: se descarta el final de la cola, que es lo
        // menos importante.
        if (e.prio >= Prio::Critical || e.prio > queue_.back().prio)
            queue_.pop_back();
        else
            return false;
    }
    queue_.push_back(std::move(e));
    return true;
}

RitaUtterance Rita::take(bool flush) {
    Entry e = std::move(queue_.front());
    queue_.pop_front();
    busy_left_ = e.total;
    current_prio_ = e.prio;
    arm(e);
    RitaUtterance u;
    u.clips = std::move(e.clips);
    u.prio = e.prio;
    u.flush = flush;
    return u;
}

void Rita::say(const std::string& id, Prio p) {
    if (!ready(id)) return;
    Entry e;
    e.prio = p;
    e.clips.push_back({id, duration_of(id)});
    e.total = e.clips.front().seconds;
    push(std::move(e));
}

void Rita::threat(const std::string& id, Prio p, int dir, int elev) {
    if (!ready(id)) return;
    Entry e;
    e.prio = p;
    e.clips.push_back({id, duration_of(id)});

    const char* d = dir_id(dir);
    const char* v = elev_id(elev);
    if (d && ready(d)) e.clips.push_back({d, duration_of(d)});
    if (v && ready(v)) e.clips.push_back({v, duration_of(v)});

    e.total = GAP * static_cast<double>(e.clips.size() - 1);
    for (const RitaClip& c : e.clips) e.total += c.seconds;
    push(std::move(e));
}

std::vector<RitaUtterance> Rita::update(double dt, bool voice_busy) {
    now_ += std::max(0.0, dt);
    if (busy_left_ > 0.0) busy_left_ = std::max(0.0, busy_left_ - dt);

    if (!queue_.empty() && voice_busy && queue_.front().prio > current_prio_)
        return {take(true)};

    if (!queue_.empty() && !voice_busy && busy_left_ <= 0.0)
        return {take(false)};

    return {};
}

}  // namespace su57
