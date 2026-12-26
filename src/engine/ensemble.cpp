#include "ensemble.h"
#include "engine_dsp.h"
#include <math.h>
#include <string.h>

namespace ensemble {
// Every message: 'E', 'N', version, kind. Numbers go as both boards keep them (little endian).
//   HELLO, guest to host: its id, the session it is in (0: none), how many items it has, tableMark()
//   ITEMS, host to guest: session, the host's microseconds, the first item's number, how many; then the items,
//          their times counted from the host's microseconds. None: only to be heard.
//   BYE, either way: the session that ends.
enum : uint8_t { VERSION = 1, HELLO = 1, ITEMS, BYE };
enum : uint8_t { IT_SEQ = 0x20, IT_PARAM = 0x40, IT_BEND };   // the others are Engine::AwayType, IT_SEQ with those of the sequencer
struct Head { char e, n; uint8_t version, kind; };
struct HelloMsg { Head h; uint32_t id, session, have, mark; };
struct ItemsMsg { Head h; uint32_t session, us, first, count; };
struct ByeMsg { Head h; uint32_t session; };
static_assert(sizeof(Item) == 12 && sizeof(HelloMsg) == 20 && sizeof(ItemsMsg) == 20, "as on the wire");
static_assert(sizeof(ItemsMsg) + 100 * sizeof(Item) <= MOST, "two lots of new items fit");

static Head headOf(uint8_t kind) { return {'E', 'N', VERSION, kind}; }
static int kindOf(const uint8_t *m, size_t len) { return len >= sizeof(Head) && m[0] == 'E' && m[1] == 'N' && m[2] == VERSION ? m[3] : 0; }
static size_t bye(uint8_t *to, uint32_t session) {
  const ByeMsg b = {headOf(BYE), session};
  memcpy(to, &b, sizeof b);
  return sizeof b;
}

uint32_t tableMark() {
  uint32_t h = 2166136261u;
  auto add = [&](const void *p, size_t n) { for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 16777619u; };
  for (const ParamInfo &p : PARAM_INFO) { add(p.name, strlen(p.name)); add(&p.lo, sizeof p.lo); add(&p.hi, sizeof p.hi); add(&p.curve, 1); }
  return h;
}

bool shared(int id) {
  switch (id) {
    case P_outSpeaker: case P_outPhones: case P_outBrowser: case P_clockIn: case P_clockOut: case P_linkOn: case P_ensOn: case P_ensCh: case P_songNext:
    case P_cpuLimit: case P_swing: case P_sigBeats: case P_sigUnit: return false;
  }
  return strncmp(PARAM_INFO[id].name, "dsp", 3) != 0;
}

bool canGo(const Engine &e, int ch) {
  const int mode = (int)e.getParam(ch, P_mode);
  if (mode == MODE_SAMPLER || mode == MODE_KIT || mode == MODE_GRANULAR) return false;
  return mode != MODE_WAVETABLE || e.getParam(ch, P_wtTable) < WT_BUILT_IN;
}

// ---- the host ----

void Host::init(Engine &e) { eng = &e; r = &engineBig<Rooms>(); }

void Host::begin(uint32_t s) {
  session = s ? s : 1;
  head = acked = sentTo = lastFrom = 0;
  again = 0;
  known = offered = 0;
  all = false;
  for (auto &strip : r->seen) for (float &x : strip) x = NAN;
  for (float &x : r->bend) x = NAN;
  tempo = 0;
  away = 0;
  eng->setAway(0, 0);
  Engine::Away a;
  while (eng->takeAway(a)) {}
}

void Host::drop() {
  if (!session) return;
  session = 0;
  away = 0;
  eng->setAway(0, 0);
}

void Host::on(bool yes, uint32_t) {
  if (isOn && !yes && session) { last = session; sayBye = true; drop(); }
  isOn = yes;
}

bool Host::hear(const uint8_t *m, size_t len, int64_t now, uint32_t random) {
  if (!isOn) return false;
  const int kind = kindOf(m, len);
  if (kind == BYE && len == sizeof(ByeMsg)) {
    ByeMsg b;
    memcpy(&b, m, sizeof b);
    if (session && b.session == session) drop();
    return false;
  }
  if (kind != HELLO || len != sizeof(HelloMsg)) return false;
  HelloMsg h;
  memcpy(&h, m, sizeof h);
  if (h.mark != tableMark()) { strangeUntil = now + 5000000; return false; }
  if (session && h.id != guestId) return false;             // one guest at a time
  if (!session || (h.session != session && now - begunAt > 1000000)) {   // (a hello from before it knew this session)
    begin(random);
    guestId = h.id;
    begunAt = heardAt = ackAt = now;
    return true;
  }
  heardAt = now;
  if (h.session == session && h.have - acked <= head - acked) {
    if (h.have != acked) ackAt = now;
    acked = h.have;
    if ((int32_t)(sentTo - acked) < 0) sentTo = acked;
    if ((int32_t)(lastFrom - acked) < 0) lastFrom = acked;
  }
  return true;
}

bool Host::put(uint8_t type, uint8_t a, uint8_t b, uint8_t c, float value, int64_t us) {
  if (head - acked >= QUEUE) return false;
  if (head == acked) ackAt = us;
  r->queue[head++ % QUEUE] = {type, a, b, c, value, us};
  return true;
}

// Puts every setting the guest does not have into the list, as far as there is room; true: that was all.
bool Host::settings(int64_t now, uint8_t wanted) {
  bool solo = false;
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) solo |= eng->getParam(ch, P_solo) >= 0.5f;
  const ParamInfo &t = PARAM_INFO[P_tempo];
  for (int s = Engine::STRIPS - 1; s >= 0; s--) {
    const bool strip = s >= Engine::NUM_CHANNELS || wanted >> s & 1;
    if (!strip && s) continue;                 // the first row has the global ones too
    for (int id = 0; id < PARAM_COUNT; id++) {
      const ParamScope scope = PARAM_INFO[id].scope;
      if (scope == PS_GLOBAL ? s != 0 : !strip || (scope == PS_PATCH && s >= Engine::NUM_CHANNELS)) continue;
      if (!shared(id)) continue;
      float v = eng->getParam(s, id);
      if (id == P_tempo) v = (eng->tempoNow() - t.lo) / (t.hi - t.lo);   // a MIDI clock's too
      if (s < Engine::NUM_CHANNELS) {          // a solo of a channel that stays here is a mute there
        if (id == P_mute && solo && eng->getParam(s, P_solo) < 0.5f) v = 1;
        if (id == P_solo) v = 0;
      }
      if (v == r->seen[s][id]) continue;
      if (head - acked >= QUEUE - KEEP) return false;
      put(IT_PARAM, s, id, 0, v, now);
      r->seen[s][id] = v;
    }
  }
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {
    const float b = eng->bend(ch);
    if (!(wanted >> ch & 1) || b == r->bend[ch]) continue;
    if (!put(IT_BEND, ch, 0, 0, b, now)) return false;
    r->bend[ch] = b;
  }
  return true;
}

void Host::work(int64_t now, const Clock &c) {
  if (!session) return;
  if (now - heardAt > GONE_US) { drop(); return; }
  uint8_t wanted = 0;
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) if (eng->getParam(ch, P_ensCh) >= 0.5f && canGo(*eng, ch)) wanted |= 1 << ch;
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) {       // no longer: forget what the guest knows of it
    if (!(known >> ch & 1) || wanted >> ch & 1) continue;
    for (int id = 0; id < PARAM_COUNT; id++) if (PARAM_INFO[id].scope != PS_GLOBAL) r->seen[ch][id] = NAN;
    r->bend[ch] = NAN;
  }
  const bool more = wanted & ~known;
  known = wanted;
  offered &= wanted;
  // The settings go before the notes: a preset picked just before a key belongs to it.
  const uint32_t changes = eng->changes();
  if (more || !all || changes != seenChanges || eng->tempoNow() != tempo || now - lookedAt > 100000) {
    seenChanges = changes;
    tempo = eng->tempoNow();
    lookedAt = now;
    all = settings(now, wanted);
    if (all) for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) if (wanted & ~offered & 1 << ch) { readyAt[ch] = head; offered |= 1 << ch; }
  }
  uint8_t go = 0;
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++)
    if (offered >> ch & 1 && (away >> ch & 1 || (int32_t)(acked - readyAt[ch]) >= 0)) go |= 1 << ch;
  if (go != away) { away = go; eng->setAway(away, (int)(LEAD_MS * c.rate / 1000)); }
  Engine::Away a;
  while (eng->takeAway(a)) {
    const int64_t us = c.us + (int64_t)((double)((int64_t)a.at - c.sample) * 1e6 / c.rate);
    if (!put(a.type | (a.seq ? IT_SEQ : 0), a.ch, a.key, a.vel, a.pitch, us)) { drop(); return; }   // it takes nothing any more
  }
}

size_t Host::send(uint8_t *to, int64_t now) {
  if (sayBye) { sayBye = false; return bye(to, last); }
  if (!session) return 0;
  // Nothing heard of what was sent long ago: from there again.
  if (acked != sentTo && now - ackAt > 60000 && now - sentAt > 20000) { sentTo = lastFrom = acked; ackAt = now; again = 0; resent++; }
  const bool fresh = sentTo != head;
  if (!fresh && !(again && now - sentAt >= 8000) && now - sentAt < 50000) return 0;
  uint32_t from = sentTo, end = head - sentTo > NEW ? sentTo + NEW : head;
  if (fresh || again) {                        // four times in 24 ms: one lost message must not make a note late
    from = lastFrom;
    if (sentTo - from > NEW) from = sentTo - NEW;
  }
  else from = end;
  if (fresh) { lastFrom = sentTo; again = 3; }
  else if (again) again--;
  sentTo = end;
  sentAt = now;
  const ItemsMsg h = {headOf(ITEMS), session, (uint32_t)now, from, end - from};
  memcpy(to, &h, sizeof h);
  size_t n = sizeof h;
  for (uint32_t i = from; i != end; i++, n += sizeof(Item)) {
    const Kept &k = r->queue[i % QUEUE];
    const Item it = {k.type, k.a, k.b, k.c, k.value, (int32_t)(k.us - now)};
    memcpy(to + n, &it, sizeof it);
  }
  return n;
}

// ---- the guest ----

void Guest::init(Engine &e, uint32_t id) { eng = &e; me = id; }

void Guest::on(bool yes) {
  if (isOn && !yes && session) { sayBye = true; leave(); }
  isOn = yes;
}

// Back to this synth's own sound.
void Guest::leave() {
  ended = session;
  session = 0;
  Engine::Away off = {};
  off.type = Engine::AW_ALL_OFF;
  off.ch = 255;
  eng->playAway(off);
  for (int ch = 0; ch < Engine::NUM_CHANNELS; ch++) eng->setBend(ch, 0);
  for (int s = 0; s < Engine::STRIPS; s++)
    for (int id = 0; id < PARAM_COUNT; id++) if (shared(id)) eng->setParam(s, id, own[s][id]);
}

bool Guest::hear(const uint8_t *m, size_t len, const Clock &c) {
  if (!isOn) return false;
  const int kind = kindOf(m, len);
  if (kind == BYE && len == sizeof(ByeMsg)) {
    ByeMsg b;
    memcpy(&b, m, sizeof b);
    if (session && b.session == session) leave();
    return false;
  }
  if (kind != ITEMS || len < sizeof(ItemsMsg)) return false;
  ItemsMsg h;
  memcpy(&h, m, sizeof h);
  if (!h.session || h.count > (len - sizeof h) / sizeof(Item) || len != sizeof h + h.count * sizeof(Item)) return false;
  if (h.session != session) {
    if (h.first || h.session == ended) return false;        // not from its start
    if (!session) {
      if (!own) own = (float(*)[PARAM_COUNT])engineBigAlloc(Engine::STRIPS * sizeof *own);
      for (int s = 0; s < Engine::STRIPS; s++) for (int id = 0; id < PARAM_COUNT; id++) own[s][id] = eng->getParam(s, id);
      eng->seqStop();
    }
    Engine::Away off = {};
    off.type = Engine::AW_ALL_OFF;
    off.ch = 255;
    eng->playAway(off);
    session = h.session;
    next = 0;
    has[0] = has[1] = false;
    windowAt = c.us;
  }
  heardAt = c.us;
  // The clocks: the message that was quickest on its way tells best how far they are apart (of the last 5 to 10 s,
  // because they drift). It is late by that way, a millisecond or two.
  const uint32_t apart = (uint32_t)c.us - h.us;
  if (c.us - windowAt > 5000000) { windowAt = c.us; best[1] = best[0]; has[1] = has[0]; has[0] = false; }
  if (!has[0] || (int32_t)(apart - best[0]) < 0) { best[0] = apart; has[0] = true; }
  offset = has[1] && (int32_t)(best[1] - best[0]) < 0 ? best[1] : best[0];
  const int64_t sent = c.us - (int32_t)((uint32_t)c.us - (h.us + offset));   // the message's moment on this board's clock
  if (h.count) answer = true;
  for (uint32_t i = 0; i < h.count; i++) {
    if (h.first + i != next) continue;         // had it, or one before it is missing
    next++;
    taken++;
    Item it;
    memcpy(&it, m + sizeof h + i * sizeof it, sizeof it);
    if (!isfinite(it.value)) continue;
    if (it.type == IT_PARAM) { if (it.b < PARAM_COUNT && shared(it.b)) eng->setParam(it.a, it.b, it.value); continue; }
    if (it.type == IT_BEND) { eng->setBend(it.a, it.value); continue; }
    Engine::Away a = {};
    a.type = it.type & ~IT_SEQ;
    a.seq = it.type & IT_SEQ;
    a.ch = it.a; a.key = it.b; a.vel = it.c; a.pitch = it.value;
    const int64_t due = sent + it.us, wait = due - c.us;
    const double at = (double)c.sample + (double)wait * c.rate / 1e6;
    a.at = wait > 1000000 || at < 0 ? 0 : (uint64_t)at;
    if (a.seq && wait < 0 && a.type == Engine::AW_ON) late++;
    eng->playAway(a);
  }
  return true;
}

void Guest::work(int64_t now) {
  if (session && now - heardAt > GONE_US) leave();
}

size_t Guest::send(uint8_t *to, int64_t now) {
  if (sayBye) { sayBye = false; return bye(to, ended); }
  if (!isOn || (now - sentAt < (session ? answer ? 5000 : 200000 : 1000000) && sentAt)) return 0;
  answer = false;
  sentAt = now;
  const HelloMsg h = {headOf(HELLO), me, session, session ? next : 0, tableMark()};
  memcpy(to, &h, sizeof h);
  return sizeof h;
}
}
