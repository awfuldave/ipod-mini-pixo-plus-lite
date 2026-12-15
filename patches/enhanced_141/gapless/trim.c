/* Sample-accurate AAC, MP3 and ALAC output for the Mini 2G 1.4.1 playback pipeline.
 * All stock 1.4.1 addresses come from fw_141.h.
 */
#include <stddef.h>
#include <stdint.h>
#include "fw_141.h"
#include "clip_pcm.h"
#include "diag.h"
#include "ring_geometry.h"

#define ENGINE_RUNNING 0x1940
#define ENGINE_CODEC 0x2e54
#define ENGINE_QUEUE 0x2e80
#define ENGINE_FRAMES 0x90cc
#define WIRE_BYTES FW_WIRE_BYTES   /* packed bytes the DSP consumes per slot */

enum {
  MAX_SLOTS = 32,
  AAC_FRAMES = 1024,
  MP3_FRAMES = 1152,
  ALAC_FRAMES = 4096,
  MAX_BLOCK = MP3_FRAMES,
  ALIGN = 128,
  HOLD = AAC_FRAMES + ALIGN,
  MIN_OUT = 512,
  MAX_TAIL = 2 * AAC_FRAMES,
  FIFO_FRAMES = HOLD + MAX_TAIL + MAX_BLOCK + ALIGN + MIN_OUT,
  APPLE_AAC_DELAY = 2112,
  NOTE_VALID = 1, NOTE_RESET = 2, NOTE_TRIM = 4, NOTE_DROP = 8,
  NOTE_RECOVER = 16,
  NOTE_END = 32,
  NOTE_ALAC = 64,
};

struct note {
  volatile uint32_t tag;
  volatile uint32_t flags;
  volatile uint32_t lo, hi;
  volatile uint32_t frames;
  volatile uint32_t hold;
  volatile uint32_t drop;
};

static struct note notes[MAX_SLOTS];

static struct {
  uint32_t enabled, armed, reset_pending, started_cookie, codec;
  uint32_t front, end;
  int32_t position;
  uint32_t uncertain;
  uint32_t tail, tail_known;
  uint32_t pending_drop;
  uint32_t first;
  uint32_t tail_removed;
} producer;

static uint32_t fifo[FIFO_FRAMES];
static uint32_t fifo_len;
static uint32_t output_started;
static volatile uint32_t empty_ring, empty_mask;
static uint32_t empty_ready, empty_queue;
static uint32_t synthetic_output;

static uint8_t *finish_engine;
static uint32_t finish_blocks, finish_frames, finish_drop;
static uint32_t finish_ring, finish_capacity;

static uint32_t irq_save(void) {
  uint32_t saved, masked;
  __asm__ volatile("mrs %0, cpsr\n\torr %1, %0, #0xc0\n\tmsr cpsr_c, %1"
                   : "=&r"(saved), "=&r"(masked) : : "memory", "cc");
  return saved;
}
static void irq_restore(uint32_t saved) {
  __asm__ volatile("msr cpsr_c, %0" : : "r"(saved) : "memory", "cc");
}

static uint32_t rd32(const void *base, uint32_t offset) {
  return *(volatile const uint32_t *)((uintptr_t)base + offset);
}
static uint8_t rd8(const void *base, uint32_t offset) {
  return *(volatile const uint8_t *)((uintptr_t)base + offset);
}
static int sdram(uint32_t address) {
  uint32_t window = address & 0xfc000000u;
  return address && !(address & 3) && (address & 0x03ffffffu) < 0x02000000u &&
         (window == 0 || window == 0x04000000u || window == 0x10000000u ||
          window == 0x14000000u);
}

/* PP5022 has 128 KiB IRAM (0x40000000..0x40020000). */
static int readable_word(uint32_t address) {
  return sdram(address) ||
         (address >= (uint32_t)FW_IRAM_BASE && address < (uint32_t)FW_IRAM_END && !(address & 3));
}

static uint32_t aac_packets(uint32_t decoder) {
  if (!readable_word(decoder + 0x14))
    return 0;
  uint32_t handle = rd32((void *)decoder, 0x14);
  if (!sdram(handle))
    return 0;
  uint32_t parser = rd32((void *)handle, 8);
  if (!sdram(parser))
    return 0;
  return rd32((void *)parser, 0x234);
}

#define AAC_PACKET    0x2cd4
#define AAC_EOF       0x2cf4
#define AAC_SUBMITTED 0x2d10
#define AAC_DONE      0x2d14

static int aac_block_position(uint32_t decoder, int32_t *position) {
  if (!readable_word(decoder) || !readable_word(decoder + AAC_DONE))
    return 0;
  uint32_t done = rd32((void *)decoder, AAC_DONE);
  uint32_t submitted = rd32((void *)decoder, AAC_SUBMITTED);
  if (!done || submitted < done || submitted - done > 4 || rd32((void *)decoder, AAC_EOF))
    return 0;
  int32_t packet = (int32_t)(rd32((void *)decoder, AAC_PACKET) - (submitted - done));
  if (packet < 0 || packet > 0x1ffffe)
    return 0;
  *position = (packet - 1) * AAC_FRAMES;
  return 1;
}

static uint32_t slot_at(const void *queue, unsigned cursor, uint32_t *position_out) {
  if (!sdram((uintptr_t)queue))
    return 0;
  uint32_t ring = rd32(queue, 0x60);
  if (!sdram(ring))
    return 0;
  uint32_t position = rd32((void *)ring, 4 * cursor), slots = rd32((void *)ring, 0x1c);
  uint32_t table = rd32((void *)ring, 0x30);
  if (!slots || slots > MAX_SLOTS || position >= slots || !sdram(table))
    return 0;
  *position_out = position;
  return table + 16 * position;
}

typedef uint32_t (*release_fn)(uint32_t ring, uint32_t owners, uint32_t stage);

static void reap_empty(uint32_t ring) {
  if (ring != empty_ring || !empty_mask)
    return;
  uint32_t slots = rd32((void *)ring, 0x1c), table = rd32((void *)ring, 0x30);
  if (!slots || slots > MAX_SLOTS || !sdram(table))
    return;
  for (uint32_t n = 0; n < slots; ++n) {
    uint32_t position = rd32((void *)ring, 4);
    if (position >= slots || !(empty_mask & (1u << position)))
      break;
    uint32_t slot = table + 16 * position;
    if (rd8((void *)slot, 8) != 9 || rd32((void *)slot, 12) != 1)
      break;
    empty_mask &= ~(1u << position);
    if (((release_fn)FW_RING_RELEASE_FN)(ring, 1, 1)) {
      empty_mask |= 1u << position;
      break;
    }
  }
}

uint32_t gapless_trim_skip_submit(const uint8_t *queue, uint32_t bytes) {
  if (bytes || !empty_ready || empty_queue != (uintptr_t)queue)
    return 0;
  uint32_t saved = irq_save();
  uint32_t position = empty_ready - 1;
  empty_ring = rd32(queue, 0x60);
  empty_mask |= 1u << position;
  empty_ready = 0;
  reap_empty(empty_ring);
  irq_restore(saved);
  return 1;
}

uint32_t gapless_trim_release(uint32_t ring, uint32_t owners, uint32_t stage) {
  if (!empty_mask || ring != empty_ring || owners != 1 || stage != 1)
    return ((release_fn)FW_RING_RELEASE_FN)(ring, owners, stage);
  uint32_t saved = irq_save();
  uint32_t result = ((release_fn)FW_RING_RELEASE_FN)(ring, owners, stage);
  if (!result)
    reap_empty(ring);
  irq_restore(saved);
  return result;
}

static void note_underrun(const void *queue) {
#ifdef GAPLESS_DIAG
  uint32_t engine = rd32(queue, 0x5c), tx = gapless_output_tx(queue);
  if (sdram(engine) && rd32((void *)engine, ENGINE_RUNNING) && sdram(tx) &&
      rd32((void *)tx, 0x14) == rd32((void *)tx, 0x18))
    DIAG_INC(DG_UNDERRUN);
#else
  (void)queue;
#endif
}

static int stereo16(const void *queue) {
  return rd8(queue, 0x94) == 2 && rd8(queue, 0x95) == 16 && !rd8(queue, 0x69);
}

void gapless_alac_decoded(uint32_t buffer, uint32_t actual, uint32_t capacity,
                          const uint8_t *engine) {
  if (!sdram((uintptr_t)engine) || rd8(engine, ENGINE_CODEC) != 11 ||
      capacity != ALAC_FRAMES || !actual || actual > capacity || !sdram(buffer))
    return;
  const void *queue = (const void *)(uintptr_t)rd32(engine, ENGINE_QUEUE);
  if (!sdram((uintptr_t)queue) || !stereo16(queue))
    return;
  uint32_t ring = rd32(queue, 0x60);
  if (!sdram(ring))
    return;
  uint32_t slots = rd32((void *)ring, 0x1c), table = rd32((void *)ring, 0x30);
  if (!slots || slots > MAX_SLOTS || !sdram(table))
    return;
  for (uint32_t i = 0; i < slots; ++i) {
    const void *slot = (const void *)(uintptr_t)(table + 16 * i);
    if (rd32(slot, 0) != buffer || rd8(slot, 8) != 7 || rd32(slot, 4) < capacity * 4)
      continue;
    struct note *note = &notes[i];
    note->flags = NOTE_ALAC;
    note->hi = actual;
    note->frames = capacity;
    note->tag = buffer;
    return;
  }
}

static uint32_t clamp(int64_t value, uint32_t limit) {
  return value <= 0 ? 0 : value >= limit ? limit : (uint32_t)value;
}

uint32_t gapless_trim_slot_count(uint32_t count, const uint8_t *queue, const uint8_t *ring) {
  uint32_t result = 8;
  unsigned codec = rd8(queue, 0xa0);
  if ((codec == 10 || codec == 0) && stereo16(queue) && !rd8(ring, 0x25) && !rd8(ring, 0x26)) {
    uint32_t descriptors = rd32(ring, 0x34), tx = gapless_output_tx(queue);
    uint32_t fifo_cap = sdram(tx) ? rd32((void *)tx, 0x0c) : 0;
    result = count;
    if (result > descriptors)
      result = descriptors;
    if (result > fifo_cap)
      result = fifo_cap;
    if (result > GAPLESS_MAX_SLOTS)
      result = GAPLESS_MAX_SLOTS;
    if (result < 8)
      result = 8 < count ? 8 : count;
  }
  return result;
}

extern volatile uint32_t gapless_handoff_state[];
enum { HANDOFF_RING = 5, HANDOFF_PHASE = 8, HANDOFF_LAST_REQUEST = 10 };

static int samples_plausible(const uint8_t *engine, uint32_t cookie, uint64_t samples) {
  if (samples > 0x003FFFFFFFFFFFFFULL)
    return 0;
  uint32_t rate = rd32(engine, 0x2e40);
  if (rate < 8000u || rate > 96000u)
    return 1;
  uint32_t req_addr = gapless_handoff_state[HANDOFF_LAST_REQUEST];
  if (!sdram(req_addr) || rd32((const void *)(uintptr_t)req_addr, 0x2cc) != cookie)
    return 1;
  uint32_t dur_ms = rd32((const void *)(uintptr_t)req_addr, 0x294);
  uint32_t stop_ms = rd32((const void *)(uintptr_t)req_addr, 0x290);
  uint32_t eff_ms = (stop_ms && (!dur_ms || stop_ms < dur_ms)) ? stop_ms : dur_ms;
  if (eff_ms < 1000u)
    return 1;
  uint64_t actual = samples * 1000ULL;
  uint64_t expected = (uint64_t)eff_ms * (uint64_t)rate;
  uint64_t tol = (expected >> 5) + 2000ULL * (uint64_t)rate;
  uint64_t diff = actual >= expected ? actual - expected : expected - actual;
  return diff <= tol;
}

uint32_t gapless_trim_queued(void) {
  uint32_t ring = gapless_handoff_state[HANDOFF_RING];
  if (!sdram(ring))
    return 0;
  uint32_t slots = rd32((void *)ring, 0x1c), table = rd32((void *)ring, 0x30), queued = 0;
  if (!slots || slots > MAX_SLOTS || !sdram(table))
    return 0;
  for (uint32_t i = 0; i < slots; ++i) {
    uint32_t status = rd8((void *)table, 16 * i + 8);
    queued += status == 5 || status == 6 || status == 8 || status == 9;
  }
  return queued;
}

uint32_t gapless_trim_enough_queued(void) {
  uint32_t frames = rd32((void *)WIRE_BYTES, 0) / 4;
  return frames && frames <= 0x10000 && gapless_trim_queued() != 0;
}

static uint32_t prewake_cookie;

typedef uint32_t (*hdd_spinning_fn)(void);
typedef void (*pm_client_fn)(uint32_t client_id, uint32_t arg);
typedef int32_t (*tply_elapsed_fn)(const void *tply, uint32_t *out_ms);

/* Strictly Queue-5 / CPU-only (FW_PROC_ID == 0x55): updates MediaUI's passive
 * [tmr + 4] period_ms word read by 0x07D0C4 -> 0x0CBA30 on Queue 5 with zero
 * cross-core or RTOS mutex/timer-wheel calls.
 */
static void gapless_set_monitor_period(uint32_t period_ms) {
  if (((*(volatile const uint32_t *)FW_PROC_ID) & 0xffu) != 0x55u)
    return;
  uint32_t ui = rd32((const void *)FW_MEDIA_UI_PTR, 0);
  if (!sdram(ui) || rd32((const void *)ui, 0) != (uint32_t)FW_VTABLE_MEDIA_UI)
    return;
  uintptr_t tmr = (uintptr_t)ui + 0x18a8u;
  if (*(volatile const uint32_t *)(tmr + 0x1cu) != 0x72756e20u) /* 'run ' */
    return;
  if (*(volatile const uint32_t *)(tmr + 4u) != period_ms)
    *(volatile uint32_t *)(tmr + 4u) = period_ms;
}

void gapless_restore_monitor_period(void) {
  gapless_set_monitor_period((uint32_t)GAPLESS_IDLE_POLL_MS);
}

/* Called from gapless_monitor_request (.Lmonitor_publish) on Queue 5 (CPU 0x55)
 * after sleep_eot, Repeat One ([audio+0x233]), queue successor, and NEXT_ITEM checks pass.
 */
void gapless_maybe_prewake(const uint8_t *audio, const uint8_t *req, uint32_t cookie) {
  if (((*(volatile const uint32_t *)FW_PROC_ID) & 0xffu) != 0x55u)
    return;
  if (!cookie || !sdram((uintptr_t)audio) || !sdram((uintptr_t)req)) {
    gapless_set_monitor_period((uint32_t)GAPLESS_IDLE_POLL_MS);
    return;
  }
  uint32_t end_ms = rd32(audio, 0x29a0);
  if (!end_ms) {
    uint32_t dur_ms = rd32(req, 0x294), stop_ms = rd32(req, 0x290);
    end_ms = (stop_ms && (!dur_ms || stop_ms < dur_ms)) ? stop_ms : dur_ms;
  }
  uint32_t elapsed_ms = 0;
  if (!end_ms || ((tply_elapsed_fn)FW_TPLY_ELAPSED_MS)(req + 0x14, &elapsed_ms) != 0) {
    gapless_set_monitor_period((uint32_t)GAPLESS_IDLE_POLL_MS);
    return;
  }
  uint32_t remaining_ms = (end_ms > elapsed_ms) ? (end_ms - elapsed_ms) : 0u;
  gapless_set_monitor_period(remaining_ms <= (uint32_t)GAPLESS_FAST_POLL_WINDOW_MS
                                 ? (uint32_t)GAPLESS_FAST_POLL_MS
                                 : (uint32_t)GAPLESS_IDLE_POLL_MS);
  if (remaining_ms > (uint32_t)GAPLESS_PREWAKE_REARM_MS) {
    if (prewake_cookie == cookie)
      prewake_cookie = 0;
    return;
  }
  if (remaining_ms > (uint32_t)GAPLESS_PREWAKE_MS || prewake_cookie == cookie)
    return;
  if (((hdd_spinning_fn)FW_HDD_IS_SPINNING)() != 0)
    return;
  prewake_cookie = cookie;
  ((pm_client_fn)FW_PM_HOLD_AWAKE)(5u, 0u);
  ((pm_client_fn)FW_PM_SET_TIMEOUT)(5u, (uint32_t)GAPLESS_PREWAKE_HOLD_MS);
}

static uint32_t deferred_stop;

typedef void (*select_fn)(uint32_t source, uint32_t file);
typedef void (*state_fn)(const uint8_t *engine, uint32_t state);
typedef void (*engine_fn)(const uint8_t *engine);
typedef void (*queue_fn)(uint32_t queue);

uint32_t gapless_trim_soft_select(const uint8_t *engine, uint32_t file) {
  if (gapless_handoff_state[HANDOFF_PHASE] != 1 || !rd32(engine, ENGINE_RUNNING) ||
      !gapless_trim_enough_queued())
    return 0;
  ((select_fn)FW_SELECT_FILE_HELPER)(rd32(engine, 0x2e7c), file);
  deferred_stop = 1;
  DIAG_EV(0x0c);
  ((state_fn)FW_SET_ENGINE_STATE)(engine, 0);
  ((engine_fn)FW_ENGINE_WAKEUP)(engine);
  return 1;
}

uint32_t gapless_trim_state_is(const uint8_t *engine, uint32_t state) {
  if (rd8(engine, 0x2994) != state)
    return 0;
  if (state == 2 && gapless_handoff_state[HANDOFF_PHASE] == 1 && gapless_trim_queued()) {
    DIAG_INC(DG_UNSILENCED);
    return 0;
  }
  return 1;
}

uint32_t gapless_trim_dispose(uint8_t *tply, const uint8_t *request) {
  uint32_t cookie = rd32(request, 0x2cc), playing = gapless_engine_timing.cookie;
  if (!cookie || !playing || cookie == playing || rd32(tply, 0) != 0x74706c79u)
    return 0;
  tply[0x22a] = 1;
  *(volatile uint32_t *)(tply + 0x224) =
      ((uint32_t (*)(uint32_t))FW_TPLY_TIMER_FN)(rd32((void *)FW_TPLY_TIMER_BASE, 4));
  ((void (*)(void *, uint32_t))FW_TPLY_RELEASE_FN)(tply, 600);
  DIAG_INC(DG_QUIET_DISPOSE);
  TRACE(0x190, cookie, playing, 0);
  return 1;
}

static void deferred_stop_now(uint8_t *engine) {
  if (!deferred_stop)
    return;
  deferred_stop = 0;
  DIAG_EV(0x0d);
  ((queue_fn)FW_OUTPUT_STOP)(rd32(engine, ENGINE_QUEUE));
  *(volatile uint32_t *)(engine + ENGINE_RUNNING) = 0;
}

void gapless_trim_drain(uint8_t *engine) {
  ((engine_fn)FW_EOF_DRAIN)(engine);
  deferred_stop_now(engine);
}

void gapless_trim_reused(void) {
  deferred_stop = 0;
}

void gapless_trim_start(const uint8_t *engine, uint32_t decoder) {
  struct engine_timing *selected = &gapless_engine_timing;
  DIAG_INC(DG_START);
  DIAG_CORE(DGC_START);
  DIAG_EV(0x09);
  if (!rd32(engine, ENGINE_RUNNING)) {
    producer.reset_pending = 1;
    producer.pending_drop = 0;
    DIAG_INC(DG_COLD);
  } else {
    DIAG_INC(DG_CONT);
  }
  uint32_t start_ms = rd32(engine, 0x29c0);
  uint32_t cookie = selected->cookie, codec = rd8(engine, ENGINE_CODEC);
  if (codec == 11 && readable_word(decoder + 0x8088) &&
      rd32((void *)decoder, 0) == FW_VTABLE_ALAC && !start_ms &&
      !rd32(engine, 0x29c4) && rd8(engine, 0x2994) != 3 && rd8(engine, 0x2994) != 4 &&
      (int32_t)rd32(engine, 0x29b0) >= 0 && !rd32((void *)decoder, 0x8050) &&
      !rd32((void *)decoder, 0x8054) && !rd32((void *)decoder, 0x8070) &&
      !rd32((void *)decoder, 0x8084) && !rd32((void *)decoder, 0x8088))
    *(volatile uint32_t *)(uintptr_t)(decoder + 0x8050) = UINT32_MAX;
  int same = cookie && cookie == producer.started_cookie && codec == producer.codec;
  TRACE(0x110, start_ms, cookie, codec | rd32(engine, ENGINE_RUNNING) << 8 | (uint32_t)same << 9 |
        producer.armed << 10);
#ifdef GAPLESS_DIAG
  producer.first = 12;
#endif
  producer.started_cookie = cookie;
  producer.position = 0;
  producer.tail_removed = 0;
  producer.uncertain = start_ms != 0;
  const void *queue = (const void *)(uintptr_t)rd32(engine, ENGINE_QUEUE);
  if (same && producer.armed) {
    producer.uncertain = 1;
    if (codec == 0) {
      producer.front = 0;
      producer.end = UINT32_MAX;
    }
    producer.enabled = 1;
    return;
  }
  producer.codec = codec;
  producer.enabled = producer.armed = 0;
  producer.tail = producer.tail_known = 0;
  if (!cookie || same || !sdram((uintptr_t)queue) || !stereo16(queue))
    return;

  if (codec == 11) {
    producer.front = 0;
    producer.end = UINT32_MAX;
    producer.enabled = producer.armed = 1;
    return;
  }
  if (codec == 0) {
    gapless_start_mp3_clip(selected);
    if (start_ms)
      return;
    if (selected->timing.delay > 0xFFFFu || selected->timing.padding > 0xFFFFu) {
      uint32_t extra = gapless_mp3_extra_frames(cookie);
      producer.front = (extra <= UINT32_MAX - 529u) ? (529u + extra) : 529u;
      producer.end = UINT32_MAX;
      producer.uncertain = 1;
      producer.enabled = producer.armed = 1;
      return;
    }
    if (!selected->cursor.enabled)
      return;
    producer.front = selected->cursor.skip_remaining;
    uint64_t samples = ((uint64_t)selected->cursor.keep_high << 32) |
                       selected->cursor.keep_low;
    if (!samples_plausible(engine, cookie, samples)) {
      producer.end = UINT32_MAX;
      producer.uncertain = 1;
    } else {
      producer.end = selected->cursor.keep_high ? UINT32_MAX
                   : producer.front > UINT32_MAX - selected->cursor.keep_low ? UINT32_MAX
                   : producer.front + selected->cursor.keep_low;
    }
    producer.enabled = producer.armed = 1;
    DIAG_SET(DG_T_DELAY, selected->timing.delay);
    DIAG_SET(DG_T_SAMPLES, selected->timing.samples_low);
    return;
  }
  if (codec != 10)
    return;
  uint32_t delay = selected->timing.delay, end = UINT32_MAX;
  if (delay > 0xFFFFu || selected->timing.padding > 0xFFFFu) {
    delay = APPLE_AAC_DELAY;
    producer.uncertain = 1;
  } else if (!delay) {
    delay = APPLE_AAC_DELAY;
  } else if (!selected->timing.samples_high && selected->timing.samples_low) {
    if (samples_plausible(engine, cookie, selected->timing.samples_low))
      end = delay - 1024 + selected->timing.samples_low;
    else
      producer.uncertain = 1;
  }
  if (delay < 1024 || delay > 16 * AAC_FRAMES || (end != UINT32_MAX && end < delay - 1024))
    return;
  producer.front = start_ms ? 0 : delay - 1024;
  producer.end = end;
  uint32_t packets = aac_packets(decoder);
  if (end != UINT32_MAX && packets > 1 && packets < UINT32_MAX / AAC_FRAMES) {
    uint32_t total = (packets - 1) * AAC_FRAMES;
    if (total >= end && total - end <= MAX_TAIL) {
      producer.tail = total - end;
      producer.tail_known = 1;
    }
  }
  producer.enabled = producer.armed = 1;
  DIAG_SET(DG_T_DELAY, selected->timing.delay);
  DIAG_SET(DG_T_SAMPLES, selected->timing.samples_low);
  DIAG_SET(DG_TAIL, producer.tail_known ? producer.tail : 0xfff);
  TRACE(0x111, producer.front, producer.end, producer.tail_known ? producer.tail : 0xffffffffu);
}

#ifdef GAPLESS_DIAG
static volatile uint32_t join_watch;
#endif

void gapless_trim_eof(void) {
#ifdef GAPLESS_DIAG
  join_watch = 40;
#endif
  TRACE(0x140, producer.tail, producer.uncertain | producer.tail_known << 1 | producer.enabled << 2,
        producer.position);
  if (producer.enabled && producer.codec == 10 && producer.uncertain &&
      producer.tail_known && producer.tail)
    producer.pending_drop = producer.tail - producer.tail_removed;
}

void gapless_trim_finish_begin(uint8_t *engine) {
  finish_engine = 0;
  finish_blocks = 0;
  const uint8_t *queue = (const uint8_t *)(uintptr_t)rd32(engine, ENGINE_QUEUE);
  uint32_t frames = rd32((void *)WIRE_BYTES, 0) / 4;
  uint32_t max_block = producer.codec == 11 ? ALAC_FRAMES : MAX_BLOCK;
  if (!producer.armed || !rd32(engine, ENGINE_RUNNING) ||
      !sdram((uintptr_t)queue) || !rd32(queue, 0x18) ||
      !gapless_output_tx(queue) || frames < MIN_OUT || frames > max_block)
    return;
  uint32_t position, slot = slot_at(queue, 5, &position);
  if (!slot || rd32((void *)slot, 4) < 4 * frames ||
      rd32((void *)slot, 4) > 8 * max_block)
    return;
  finish_engine = engine;
  finish_ring = rd32(queue, 0x60);
  finish_capacity = rd32((void *)slot, 4);
  finish_frames = frames;
  finish_drop = producer.pending_drop;
  uint32_t chunk = frames & ~(uint32_t)(ALIGN - 1);
  for (uint32_t left = FIFO_FRAMES; left; left = left > chunk ? left - chunk : 0)
    ++finish_blocks;
}

uint32_t gapless_trim_finish_poll(uint8_t *queue) {
  if (finish_engine && rd32(finish_engine, ENGINE_QUEUE) == (uintptr_t)queue) {
    uint32_t position, slot = slot_at(queue, 5, &position);
    if (!rd32(finish_engine, ENGINE_RUNNING) || !rd32(queue, 0x18) ||
        !gapless_output_tx(queue) || rd32(queue, 0x60) != finish_ring || !slot ||
        rd32((void *)slot, 4) != finish_capacity)
      goto changed;
    if (finish_blocks) {
      volatile uint32_t *reserved = (volatile uint32_t *)(finish_engine + 0x1948);
      if (!*reserved)
        ((uint32_t (*)(void *, volatile uint32_t *))FW_SRAM_RESERVE_SLOT)(queue, reserved);
      if (*reserved) {
        if (rd8((void *)slot, 8) != 7 || rd32((void *)slot, 0) != *reserved)
          goto changed;
        uint32_t *buffer = (uint32_t *)(uintptr_t)*reserved;
        for (uint32_t i = 0; i < finish_capacity / 4; ++i)
          buffer[i] = 0;
        struct note *note = &notes[position];
        note->flags = NOTE_VALID | NOTE_END | (finish_drop ? NOTE_DROP : 0);
        note->lo = note->hi = note->hold = 0;
        note->frames = finish_frames;
        note->drop = finish_drop;
        note->tag = *reserved;
        if (((uint32_t (*)(void *))FW_SRAM_PUBLISH)(queue)) {
          note->tag = 0;
          goto changed;
        }
        *reserved = 0;
        --finish_blocks;
        finish_drop = producer.pending_drop = 0;
        ((void (*)(void *))FW_SRAM_MAILBOX)(queue);
      }
    }
    if (finish_blocks || rd32(queue, 0xe0))
      return 0;
    uint32_t ring = rd32(queue, 0x60), slots = rd32((void *)ring, 0x1c);
    uint32_t table = rd32((void *)ring, 0x30);
    if (slots > MAX_SLOTS || !sdram(table))
      return 0;
    for (uint32_t i = 0; i < slots; ++i) {
      uint32_t status = rd8((void *)(table + 16 * i), 8);
      if (status != 3 && status != 7)
        return 0;
    }
  }
  return ((uint32_t (*)(void *))FW_QUEUE_EMPTY_CHECK)(queue);
changed:
  TRACE(0x155, finish_blocks, finish_ring, rd32(queue, 0x60));
  finish_blocks = 0;
  finish_engine = 0;
  return ((uint32_t (*)(void *))FW_QUEUE_EMPTY_CHECK)(queue);
}

uint32_t gapless_trim_account(uint32_t frames) {
  return synthetic_output ? 0 : frames;
}

void gapless_trim_publish(const uint8_t *engine, uint32_t decoder) {
  DIAG_INC(DG_READY);
  DIAG_CORE(DGC_READY);
  const void *queue = (const void *)(uintptr_t)rd32(engine, ENGINE_QUEUE);
  uint32_t position, slot = slot_at(queue, 5, &position);
  if (!slot) {
    producer.enabled = 0;
    return;
  }
  uint32_t base = rd32((void *)slot, 0), frames = rd32(engine, ENGINE_FRAMES);
  unsigned codec = rd8(engine, ENGINE_CODEC);
  struct note *note = &notes[position];
  int alac = codec == 11 && frames == ALAC_FRAMES && note->tag == base &&
             note->flags == NOTE_ALAC && note->frames == frames &&
             note->hi && note->hi <= frames;
  uint32_t alac_frames = alac ? note->hi : frames;
  int block_ok = alac || (codec == 10 ? frames == AAC_FRAMES
               : codec == 0 && (frames == MP3_FRAMES || frames == MP3_FRAMES / 2));
  uint32_t flags = NOTE_VALID | (codec == 11 && frames == ALAC_FRAMES ? NOTE_ALAC : 0);
  uint32_t lo = 0, hi = frames;
  if (producer.reset_pending) {
    flags |= NOTE_RESET;
    producer.reset_pending = 0;
  }
  uint32_t drop = producer.pending_drop, hold = HOLD;
  if (drop) {
    flags |= NOTE_DROP;
    producer.pending_drop = 0;
  }
  unsigned state = rd8(engine, 0x2994);
  if (producer.enabled && (state == 3 || state == 4)) {
    if (!producer.uncertain)
      TRACE(0x132, state, producer.position, 0);
    producer.uncertain = 1;
    if (codec == 0) {
      producer.front = 0;
      producer.end = UINT32_MAX;
    }
    DIAG_INC(DG_SCANS);
  }
  if (producer.enabled && codec == 10) {
    int32_t at;
    if (aac_block_position(decoder, &at)) {
      DIAG_INC(DG_DERIVED);
      if (at != producer.position) {
        TRACE(0x130, at, producer.position, producer.uncertain);
        DIAG_INC(DG_RESYNC);
        DIAG_SET(DG_RESYNC_D, (at - producer.position) / AAC_FRAMES);
        producer.uncertain = 1;
        producer.tail_removed = 0;
        producer.position = at;
      }
    }
  }
  if (producer.enabled) {
    uint32_t why = (block_ok ? 0 : 1) | (rd32((void *)WIRE_BYTES, 0) == 4 * frames ? 0 : 2) |
                   (rd8((void *)slot, 8) == 7 ? 0 : 4) | (stereo16(queue) ? 0 : 8);
    int tail_mode = codec == 10 && producer.uncertain && producer.tail_known;
    if (codec == 10 && producer.tail_known)
      hold = HOLD + producer.tail;
    else if (codec == 0)
      hold = HOLD + MP3_FRAMES;
    else if (codec == 11)
      hold = MIN_OUT;
    if (!why) {
      int64_t at = producer.position;
      if (producer.end != UINT32_MAX && !tail_mode &&
          at > (int64_t)producer.end + 4 * MAX_BLOCK) {
        producer.end = UINT32_MAX;
        producer.uncertain = 1;
      }
      lo = clamp((int64_t)producer.front - at, frames);
      hi = producer.end == UINT32_MAX || tail_mode ? frames
         : clamp((int64_t)producer.end - at, frames);
      if (hi < lo)
        hi = lo;
      if (alac) {
        lo = 0;
        hi = alac_frames;
        flags |= NOTE_ALAC;
      }
      if (codec == 10 && producer.tail_known && !tail_mode && hi < frames) {
        uint32_t removed = frames - hi;
        uint32_t left = producer.tail - producer.tail_removed;
        producer.tail_removed += removed < left ? removed : left;
      }
#ifdef GAPLESS_DIAG
      uint32_t block = (uint32_t)producer.position / AAC_FRAMES;
      if (codec == 10 && producer.position >= 0 && block < 4 && sdram(base)) {
        const volatile int16_t *pcm = (const volatile int16_t *)(uintptr_t)base;
        uint32_t peak = 0;
        for (uint32_t i = 0; i < 2 * AAC_FRAMES; ++i) {
          int32_t v = pcm[i];
          uint32_t a = (uint32_t)(v < 0 ? -v : v);
          if (a > peak)
            peak = a;
        }
        gapless_diag[DG_PEAK + block] = peak >> 8;
        gapless_diag[DG_PEAK_POS + block] = producer.position;
        gapless_diag[DG_PEAK_LO + block] = lo;
      }
      if (producer.first) {
        TRACE(producer.first == 12 ? 0x112 : 0x113, producer.position, lo, hi | hold << 16);
        producer.first--;
      }
#endif
      producer.position = (int32_t)((uint32_t)producer.position + frames);
      flags |= NOTE_TRIM;
      DIAG_INC(DG_READY_OK);
    } else {
      DIAG_SET(DG_WHY, why);
      DIAG_INC(DG_SKIPPED);
      TRACE(0x131, why, rd8((void *)slot, 8), frames);
      if (codec == 10 || codec == 11) {
        producer.uncertain = 1;
        producer.position = (int32_t)((uint32_t)producer.position + frames);
        flags |= NOTE_RECOVER;
      } else {
        producer.enabled = 0;
      }
    }
  }
  note->flags = flags;
  note->lo = lo;
  note->hi = hi;
  note->frames = frames;
  note->hold = hold;
  note->drop = drop;
  note->tag = base;
  if (producer.position < -AAC_FRAMES)
    producer.enabled = 0;
}

#ifdef GAPLESS_DIAG
void gapless_txmode(uint32_t mode, uint32_t tx) {
  static uint32_t last_mode_plus_1, last_owner;
  const void *queue = (const void *)(uintptr_t)rd32((void *)FW_ENGINE_GLOBAL, ENGINE_QUEUE);
  if (!sdram((uintptr_t)queue) || tx != gapless_output_tx(queue))
    return;
  uint32_t owner = rd32((void *)tx, 0x30);
  if (mode + 1 != last_mode_plus_1)
    TRACE(0x170, mode, tx, rd8((void *)FW_ENGINE_GLOBAL, 0x2994));
  if (owner != last_owner && sdram(owner))
    TRACE(0x172, owner, rd32((void *)owner, 0), 0);
  last_mode_plus_1 = mode + 1;
  last_owner = owner;
}

void gapless_cleanup_note(const uint8_t *engine, uint32_t caller) {
  uint32_t decoder = FW_AAC_DECODER_OBJ;
  if (rd8(engine, ENGINE_CODEC) == 10 && rd32((void *)decoder, 0) == FW_VTABLE_AAC) {
    uint32_t done = rd32((void *)decoder, AAC_DONE), submitted = rd32((void *)decoder, AAC_SUBMITTED);
    TRACE(0x180, caller, rd32((void *)decoder, AAC_PACKET), aac_packets(decoder));
    TRACE(0x181, rd32((void *)decoder, AAC_EOF), submitted - done,
          rd8(engine, 0x2994) | rd32(engine, ENGINE_RUNNING) << 8 |
          gapless_handoff_state[HANDOFF_PHASE] << 16);
  } else {
    TRACE(0x180, caller, 0xffffffffu, rd8(engine, ENGINE_CODEC));
  }
}

void gapless_statecast(const uint8_t *engine, uint32_t caller) {
  TRACE(0x171, rd8(engine, 0x2994), caller, 0);
}
#endif

void gapless_trim_seek(uint32_t target, uint32_t source) {
  DIAG_INC(DG_SEEKS);
  DIAG_SET(DG_SEEK_T, target);
  DIAG_SET(DG_SEEK_POS, producer.position);
  DIAG_SET(DG_SEEK_SRC, source);
  TRACE(0x120, target, source, producer.position);
  (void)target;
  (void)source;
  if (producer.armed && producer.codec == 0) {
    producer.front = 0;
    producer.end = UINT32_MAX;
  }
  producer.uncertain = 1;
  producer.tail_removed = 0;
}

extern void copy_frames(uint32_t *to, const uint32_t *from, uint32_t count);

static uint32_t flush_into(uint32_t *buffer, uint32_t frames, uint32_t capacity_frames) {
  uint32_t held = fifo_len;
  fifo_len = 0;
  if (!held || held + frames > capacity_frames)
    return frames;
  for (uint32_t i = frames; i--;)
    buffer[held + i] = buffer[i];
  copy_frames(buffer, fifo, held);
  return held + frames;
}

uint32_t gapless_trim_output(uint32_t bytes, const uint8_t *queue) {
  empty_ready = 0;
  synthetic_output = 0;
  DIAG_INC(DG_GEOM);
  DIAG_CORE(DGC_GEOM);
  note_underrun(queue);
#ifdef GAPLESS_DIAG
  if (join_watch) {
    join_watch--;
    uint32_t tx = gapless_output_tx(queue);
    TRACE(0x160, sdram(tx) ? (rd32((void *)tx, 0x14) & 0xff) | (rd32((void *)tx, 0x18) & 0xff) << 8 |
                             (rd32((void *)tx, 0x0c) & 0xff) << 16 : 0xffffffffu,
          bytes / 4, fifo_len);
  }
#endif
  uint32_t position, slot = slot_at(queue, 4, &position);
  if (!slot || (bytes & 3) || !stereo16(queue))
    return bytes;
  uint32_t base = rd32((void *)slot, 0), capacity = rd32((void *)slot, 4);
  if (rd32(queue, 0xdc) != base || !sdram(base) || bytes > capacity)
    return bytes;
  uint32_t *buffer = (uint32_t *)(uintptr_t)base;
  uint32_t frames = bytes / 4, capacity_frames = capacity / 4;
  struct note *note = &notes[position];
  uint32_t flags = note->tag == base ? note->flags : 0;
  uint32_t lo = note->lo, hi = note->hi, note_frames = note->frames;
  uint32_t hold = note->hold, drop = note->drop;
  note->tag = 0;
  if (flags & NOTE_RESET) {
    TRACE(0x152, fifo_len, output_started, 0);
    fifo_len = output_started = 0;
    uint32_t saved = irq_save();
    empty_mask = empty_ring = 0;
    irq_restore(saved);
  }
  if (flags & NOTE_DROP) {
    TRACE(0x150, drop, fifo_len, hold);
    fifo_len -= drop < fifo_len ? drop : fifo_len;
    DIAG_SET(DG_DROPPED, drop);
  }
  if (flags & NOTE_END) {
    synthetic_output = 1;
    uint32_t real = note_frames < capacity_frames ? note_frames : capacity_frames;
    real &= ~(uint32_t)(ALIGN - 1);
    if (real > fifo_len)
      real = fifo_len;
    if (!real) {
      empty_queue = (uintptr_t)queue;
      empty_ready = position + 1;
      return 0;
    }
    uint32_t out = (real + ALIGN - 1) & ~(uint32_t)(ALIGN - 1);
    if (out < MIN_OUT)
      out = MIN_OUT;
    copy_frames(buffer, fifo, real);
    for (uint32_t i = real; i < out; ++i)
      buffer[i] = 0;
    fifo_len -= real;
    copy_frames(fifo, fifo + real, fifo_len);
    output_started = 1;
    DIAG_SET(DG_OUT_LAST, out);
    DIAG_SET(DG_FIFO, fifo_len);
    TRACE(0x154, real, out, fifo_len);
    return 4 * out;
  }
  uint32_t max_block = flags & NOTE_ALAC ? ALAC_FRAMES : MAX_BLOCK;
  if (flags & NOTE_ALAC)
    hold = MIN_OUT;
  else if (hold < HOLD || hold > HOLD + MAX_TAIL)
    hold = HOLD;
  if (!(flags & NOTE_TRIM) || frames != note_frames || frames > max_block ||
      hi > frames || lo > hi) {
    DIAG_INC(DG_BYPASS);
    if ((!fifo_len && !(flags & NOTE_ALAC)) || frames > max_block ||
        fifo_len + frames > FIFO_FRAMES) {
      if (fifo_len)
        TRACE(0x153, fifo_len, frames, capacity_frames);
      uint32_t out = flush_into(buffer, frames, capacity_frames);
      DIAG_SET(DG_OUT_LAST, out);
      return 4 * out;
    }
    lo = 0;
    hi = frames;
    if (!(flags & NOTE_RECOVER))
      hold = 0;
  }
  DIAG_INC(DG_GEOM_HIT);
  uint32_t audible = hi - lo;
  if (fifo_len + audible > FIFO_FRAMES)
    fifo_len = 0;
  copy_frames(fifo + fifo_len, buffer + lo, audible);
  fifo_len += audible;
  uint32_t out, real, pad = 0;
  if (fifo_len >= hold + MIN_OUT) {
    out = real = (fifo_len - hold) & ~(uint32_t)(ALIGN - 1);
    if (out > capacity_frames)
      out = real = capacity_frames & ~(uint32_t)(ALIGN - 1);
  }
  else if (fifo_len >= MIN_OUT)
    out = real = MIN_OUT;
  else if (!output_started) {
    out = pad = frames;
    real = 0;
    DIAG_INC(DG_FILL);
  } else {
    uint32_t ring = rd32(queue, 0x60);
    if (rd8((void *)FW_PROC_ID, 0) == 0x55 && gapless_output_tx(queue) &&
        (!empty_mask || empty_ring == ring)) {
      empty_queue = (uintptr_t)queue;
      empty_ready = position + 1;
      DIAG_SET(DG_OUT_LAST, 0);
      DIAG_SET(DG_FIFO, fifo_len);
      return 0;
    }
    out = MIN_OUT;
    real = fifo_len;
    for (uint32_t i = real; i < out; ++i)
      buffer[i] = 0;
    DIAG_INC(DG_FILL);
    TRACE(0x151, fifo_len, out, frames);
  }
  for (uint32_t i = 0; i < pad; ++i)
    buffer[i] = 0;
  copy_frames(buffer + pad, fifo, real);
  if (real)
    output_started = 1;
  fifo_len -= real;
  copy_frames(fifo, fifo + real, fifo_len);
  DIAG_SET(DG_OUT_LAST, out);
  DIAG_SET(DG_FIFO, fifo_len);
  return 4 * out;
}
