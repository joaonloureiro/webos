/* The real async chooser with controlled addon replies and TV capabilities. */
#include "core/best.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const TvCaps tv = { .maxRes = 1080 };
static const char *const group = "aio|1080p|WEB-DL|playWEB";
static StreamPartCb part;
static StreamDoneCb done;
static void *request;
static int callbacks, engine;
static int dropKeptCalls, oneExCalls, allExCalls, lastOneWhich;
static int refreshCalls, refreshTotal;
static int addonListCount = 2;
static const char *addonList[2] = { "Other Addon", "AIOStreams" };
static const char *bestOrder = "origin";
static char picked[SB_URL_MAX];
static double clock_;

const char *T(const char *s) { return s; }
const char *T1(const char *s, const char *k, const char *v) { (void)k; (void)v; return s; }
const TvCaps *best_caps(void) { return &tv; }
double best_net_mbps(void) { return 30; }
double app_now(void) { return clock_; }
int p2p_available(void) { return engine; }
const char *store_get(const char *key, const char *def) {
  if (!strcmp(key, "bestOrder")) return bestOrder;
  return def;
}
void best_caps_probe(void (*cb)(const TvCaps *, void *), void *ud) { cb(&tv, ud); }
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb p, StreamDoneCb d, StreamAnsCb ans, void *ud) {
  assert(!strcmp(type, "series") && !strcmp(vid, "opaque_target"));
  allExCalls++;
  part = p; done = d; request = ud; ans(2, 2, ud); return 1;
}
void sb_streams_drop_kept(const char *vid) {
  assert(!strcmp(vid, "opaque_target"));
  dropKeptCalls++;
}
int sb_stream_addons(const char *type, const char *vid, char (*names)[96], int max) {
  assert(!strcmp(type, "series") && !strcmp(vid, "opaque_target"));
  int n = addonListCount < max ? addonListCount : max;
  for (int i = 0; i < n; i++) snprintf(names[i], 96, "%s", addonList[i]);
  return n;
}
unsigned sb_streams_one_ex(const char *type, const char *vid, int which, StreamPartCb p, StreamDoneCb d, StreamAnsCb ans, void *ud) {
  assert(!strcmp(type, "series") && !strcmp(vid, "opaque_target"));
  oneExCalls++; lastOneWhich = which;
  part = p; done = d; request = ud; if (ans) ans(1, 1, ud); return 1;
}

static void refresh_received(const Stream *s, int total, void *ud) {
  (void)ud;
  refreshCalls++; refreshTotal = total;
  snprintf(picked, sizeof picked, "%s", s ? s->url : "");
}

#include "flow.inc"

static const Stream ordinary = { .addon = "AIOStreams", .name = "1080p WEB-DL AVC EAC3 1.8 GB", .binge = "aio|1080p|WEB-DL|TEPES", .url = "https://fixture.invalid/tepes" };
static const Stream match = { .addon = "AIOStreams", .name = "1080p WEB-DL AVC EAC3 1.6 GB", .binge = "aio|1080p|WEB-DL|playWEB", .url = "https://fixture.invalid/playweb" };
static void received(const Stream *s, const BestRate *r, void *ud) { (void)ud; assert(!s || (r && r->s == s)); callbacks++; snprintf(picked, sizeof picked, "%s", s ? s->url : ""); }
static unsigned start(int allowFallback) { callbacks = 0; picked[0] = 0; return best_choose_binge("series", "opaque_target", 22, "AIOStreams", group, allowFallback, NULL, received, NULL); }
static void answer_gi(const Stream *s, int gi, void *ud) {
  StreamGroup g = { .n = 1, .items = malloc(sizeof *s) }; assert(g.items); g.items[0] = *s; part(&g, gi, ud);
}
static void answer(const Stream *s, void *ud) { answer_gi(s, 0, ud); }

int main(void) {
  const Stream *items[] = { &match, &ordinary };
  assert(best_pick(items, 2, 22, &tv, 30, NULL) == &ordinary);
  start(1);
  answer(&ordinary, request);
  assert(callbacks == 0); /* Don't accept a faster unrelated addon reply. */
  answer(&match, request);
  assert(callbacks == 1 && !strcmp(picked, match.url));
  done(2, request);
  assert(callbacks == 1);

  start(0);
  answer(&match, request);
  assert(callbacks == 1 && !strcmp(picked, match.url));

  Stream other = match;
  snprintf(other.addon, sizeof other.addon, "%s", "Other Addon");
  start(0);
  answer(&other, request);
  answer(&ordinary, request);
  done(2, request);
  assert(callbacks == 1 && !picked[0]);

  start(1);
  answer(&ordinary, request);
  clock_ += 10.1;
  decide(0);
  assert(callbacks == 1 && !strcmp(picked, ordinary.url));
  start(0);
  answer(&ordinary, request);
  clock_ += 10.1;
  decide(0);
  assert(callbacks == 1 && !picked[0]);

  Stream unplayable = match;
  snprintf(unplayable.name, sizeof unplayable.name, "%s", "2160p WEB-DL AVC EAC3 1.6 GB");
  const Stream *bad[] = { &unplayable };
  assert(!best_pick_binge(bad, 1, match.addon, group, 22, &tv, 30, NULL));
  snprintf(unplayable.name, sizeof unplayable.name, "%s", "1080p WEB-DL AV1 EAC3 1.6 GB");
  assert(!best_pick_binge(bad, 1, match.addon, group, 22, &tv, 30, NULL));
  assert(!best_pick_binge(items, 2, match.addon, group, 22, &tv, 2, NULL));
  unplayable = match; unplayable.p2p = 1;
  start(0);
  answer(&unplayable, request);
  done(1, request);
  assert(callbacks == 1 && !picked[0]);

  unsigned token = start(1);
  void *old = request;
  best_choose_cancel(token);
  start(0);
  answer(&match, old);
  assert(callbacks == 0);
  done(0, request);
  assert(callbacks == 1 && !picked[0]);

  /* Addon order mode: best_pick_order picks first compatible stream and async chooser orders by addon group index gi */
  const Stream bad4k = { .addon = "AIOStreams", .name = "2160p WEB-DL AVC EAC3 4.0 GB", .url = "https://fixture.invalid/4k" };
  const Stream badAv1 = { .addon = "AIOStreams", .name = "1080p WEB-DL AV1 EAC3 1.5 GB", .url = "https://fixture.invalid/av1" };
  const Stream *ordItems[] = { &bad4k, &badAv1, &match, &ordinary };
  assert(best_pick_order(ordItems, 4, 22, &tv, 30, NULL) == &match);

  bestOrder = "addon";
  callbacks = 0; picked[0] = 0;
  best_choose("series", "opaque_target", 22, NULL, received, NULL);
  answer_gi(&ordinary, 1, request); /* group 1 arrives first, must NOT jump ahead of group 0 */
  answer_gi(&match, 0, request);
  done(2, request);
  assert(callbacks == 1 && !strcmp(picked, match.url));
  bestOrder = "origin";

  bestOrder = "origin";

  /* Exact same-file matching tests */
  Stream want = { .addon = "AIOStreams", .name = "1080p WEB-DL", .title = "The Office S06E12\nplayWEB", .filename = "Season 6/The.Office.US.S06E12.playWEB.mkv", .binge = "aio|1080p|WEB-DL|playWEB", .hash = "abc123", .size = 1600000000.0, .url = "https://fixture.invalid/old" };
  Stream otherRel = { .addon = "AIOStreams", .name = "1080p WEB-DL", .title = "The Office S06E12\nTEPES", .filename = "The.Office.US.S06E12.TEPES.mkv", .binge = "aio|1080p|WEB-DL|TEPES", .hash = "def456", .size = 1800000000.0, .url = "https://fixture.invalid/tepes" };
  Stream sameHash = want; snprintf(sameHash.url, sizeof sameHash.url, "%s", "https://fixture.invalid/fresh-hash");
  Stream sameFileOld = want;
  Stream sameFileFresh = want; sameFileFresh.hash[0] = 0; snprintf(sameFileFresh.filename, sizeof sameFileFresh.filename, "%s", "The.Office.US.S06E12.playWEB.mkv"); snprintf(sameFileFresh.url, sizeof sameFileFresh.url, "%s", "https://fixture.invalid/fresh-file");
  /* Hash match beats filename-only, preferFreshUrl picks fresh URL among equal matches */
  const Stream *mh[] = { &otherRel, &sameFileOld, &sameHash };
  assert(best_pick_same_file(mh, 3, &want, 1) == &sameHash);
  /* Folder path vs bare basename + size match */
  Stream wantNoHash = want; wantNoHash.hash[0] = 0;
  const Stream *mf[] = { &otherRel, &sameFileOld, &sameFileFresh };
  assert(best_pick_same_file(mf, 3, &wantNoHash, 1) == &sameFileFresh);
  /* Filename contained in title when candidate omits filename */
  Stream inTitle = { .addon = "AIOStreams", .title = "Release: The.Office.US.S06E12.playWEB.mkv 1080p", .size = want.size, .url = "https://fixture.invalid/title-fn" };
  const Stream *mt[] = { &otherRel, &inTitle };
  assert(best_pick_same_file(mt, 2, &wantNoHash, 1) == &inTitle);
  /* binge + size when neither has filename/hash */
  Stream wantBinge = { .addon = "AIOStreams", .binge = "aio|1080p|WEB-DL|playWEB", .size = want.size, .url = "https://fixture.invalid/old-binge" };
  Stream candBinge = { .addon = "AIOStreams", .binge = "aio|1080p|WEB-DL|playWEB", .size = want.size, .url = "https://fixture.invalid/new-binge" };
  const Stream *mb[] = { &otherRel, &candBinge };
  assert(best_pick_same_file(mb, 2, &wantBinge, 1) == &candBinge);
  /* title + name fallback */
  Stream wantTN = { .addon = "AIOStreams", .name = "AIO 1080p", .title = "Exact Release Line", .url = "https://fixture.invalid/old-tn" };
  Stream candTN = { .addon = "AIOStreams", .name = "AIO 1080p", .title = "Exact Release Line", .url = "https://fixture.invalid/new-tn" };
  const Stream *mtn[] = { &otherRel, &candTN };
  assert(best_pick_same_file(mtn, 2, &wantTN, 1) == &candTN);
  /* Never match a different release from the same addon */
  const Stream *onlyOther[] = { &otherRel };
  assert(best_pick_same_file(onlyOther, 1, &want, 1) == NULL);

  /* Async best_refresh_stream: drops kept cache, queries only target addon via sb_streams_one_ex */
  dropKeptCalls = oneExCalls = allExCalls = refreshCalls = 0; lastOneWhich = -1; picked[0] = 0;
  best_refresh_stream("series", "opaque_target", &want, 1, NULL, refresh_received, NULL);
  assert(dropKeptCalls == 1 && oneExCalls == 1 && allExCalls == 0 && lastOneWhich == 1);
  /* Same URL arrives first: must wait for done when preferFreshUrl == 1 */
  answer(&sameFileOld, request);
  assert(refreshCalls == 0);
  /* Fresh URL arrives: returns immediately */
  answer(&sameHash, request);
  assert(refreshCalls == 1 && refreshTotal == 2 && !strcmp(picked, sameHash.url));
  done(1, request);
  assert(refreshCalls == 1);

  /* Reports totalStreams accurately when no match exists (0 vs >0) */
  refreshCalls = refreshTotal = 0; picked[0] = 0;
  best_refresh_stream("series", "opaque_target", &want, 1, NULL, refresh_received, NULL);
  done(1, request);
  assert(refreshCalls == 1 && refreshTotal == 0 && !picked[0]);

  refreshCalls = refreshTotal = 0; picked[0] = 0;
  best_refresh_stream("series", "opaque_target", &want, 1, NULL, refresh_received, NULL);
  answer(&otherRel, request);
  done(1, request);
  assert(refreshCalls == 1 && refreshTotal == 1 && !picked[0]);

  puts("cwstreams chooser: all passed");
  return 0;
}
