/* Offline regression tests for Matroska 28-track/BCP-47 parsing and subs.c transport/facts/dedup. */
#include "core/subs.h"
#include "core/subpick.h"
#include "core/mkvsubs.h"
#include "core/addons.h"
#include "core/net.h"
#include "core/json.h"
#include "platform/plat.h"
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- minimal platform / addon / net stubs ---- */
void plat_thread_background(int nice) { (void)nice; }
static cJSON *mock_addons;
cJSON *sb_addons(void) { return mock_addons; }
int sb_addon_on(const cJSON *ad) { (void)ad; return 1; }

typedef struct {
  unsigned char *mkvBuf;
  size_t mkvLen;
  char lastListUrl[4096];
  char lastFindUrls[8][4096];
  int nFindUrls;
  const char *listBody;
  int listStatus;
  const char *findBodies[8];
  int findStatuses[8];
  int rangeCalls;
  pthread_mutex_t mu;
  pthread_cond_t cv;
  int gateActive, gateOpen, gateEntered;
  char listUrls[16][4096];
  int nListUrls;
} MockNet;

static MockNet MN = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER };

struct NetRange { int dummy; };
NetRange *net_range_new(void) { return calloc(1, sizeof(NetRange)); }
void net_range_free(NetRange *r) { free(r); }

int net_range_get(NetRange *r, const char *url, long long start, long len,
                  unsigned char **out, long *got, long long *total, int *httpStatus, int timeoutMs) {
  (void)r; (void)timeoutMs;
  MN.rangeCalls++;
  if (strstr(url, "/movie.mkv") && MN.mkvBuf && MN.mkvLen > 0) {
    if (total) *total = (long long)MN.mkvLen;
    if (start < 0 || (size_t)start >= MN.mkvLen) { *out = NULL; *got = 0; if (httpStatus) *httpStatus = 416; return NR_HTTP; }
    size_t avail = MN.mkvLen - (size_t)start;
    size_t take = (size_t)len < avail ? (size_t)len : avail;
    *out = malloc(take);
    memcpy(*out, MN.mkvBuf + start, take);
    *got = (long)take;
    if (httpStatus) *httpStatus = 206;
    return NR_OK;
  }
  if (strstr(url, "/hashable.mkv")) {
    long long fakeTotal = 262144;
    if (total) *total = fakeTotal;
    if (start < 0 || start >= fakeTotal) { *out = NULL; *got = 0; if (httpStatus) *httpStatus = 416; return NR_HTTP; }
    long take = len;
    if (start + take > fakeTotal) take = (long)(fakeTotal - start);
    *out = malloc((size_t)take);
    for (long i = 0; i < take; i++) (*out)[i] = (unsigned char)((start + i) & 0xff);
    *got = take;
    if (httpStatus) *httpStatus = 206;
    return NR_OK;
  }
  const char *sg = strstr(url, "/slowgate");
  if (sg) {
    int idByte = sg[9] ? (unsigned char)sg[9] : 0;
    pthread_mutex_lock(&MN.mu);
    if (MN.gateActive && start == 0) {
      MN.gateEntered++;
      pthread_cond_broadcast(&MN.cv);
      while (!MN.gateOpen) pthread_cond_wait(&MN.cv, &MN.mu);
    }
    pthread_mutex_unlock(&MN.mu);
    long long fakeTotal = 262144 + idByte * 4096LL;
    if (total) *total = fakeTotal;
    long take = len;
    if (start + take > fakeTotal) take = (long)(fakeTotal - start);
    *out = malloc((size_t)take);
    for (long i = 0; i < take; i++) (*out)[i] = (unsigned char)((start + i + idByte * 17) & 0xff);
    *got = take;
    if (httpStatus) *httpStatus = 206;
    return NR_OK;
  }
  *out = NULL; *got = 0; if (total) *total = -1; if (httpStatus) *httpStatus = 404;
  return NR_NORANGE;
}

unsigned char *net_fetch_sync(const char *url, size_t *len, int *status, int timeoutMs) {
  (void)timeoutMs;
  if (strstr(url, "opensubtitles-v3.strem.io")) {
    pthread_mutex_lock(&MN.mu);
    snprintf(MN.lastListUrl, sizeof MN.lastListUrl, "%s", url);
    if (MN.nListUrls < 16) snprintf(MN.listUrls[MN.nListUrls++], 4096, "%s", url);
    pthread_mutex_unlock(&MN.mu);
    *status = MN.listStatus;
    if (!MN.listBody) { *len = 0; return NULL; }
    *len = strlen(MN.listBody);
    unsigned char *b = malloc(*len + 1);
    memcpy(b, MN.listBody, *len + 1);
    return b;
  }
  for (int i = 0; i < 8; i++) {
    char tag[32];
    snprintf(tag, sizeof tag, "addon%d.test", i);
    if (strstr(url, tag)) {
      if (MN.nFindUrls < 8) snprintf(MN.lastFindUrls[MN.nFindUrls++], 4096, "%s", url);
      *status = MN.findStatuses[i];
      if (!MN.findBodies[i]) { *len = 0; return NULL; }
      *len = strlen(MN.findBodies[i]);
      unsigned char *b = malloc(*len + 1);
      memcpy(b, MN.findBodies[i], *len + 1);
      return b;
    }
  }
  *status = 0; *len = 0; return NULL;
}

cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }

/* ---- minimal EBML builder for synthetic Matroska Tracks ---- */
typedef struct { unsigned char *d; size_t n, cap; } Buf;
static void buf_put(Buf *b, const void *p, size_t n) {
  if (b->n + n > b->cap) { b->cap = b->cap ? b->cap * 2 : 4096; while (b->cap < b->n + n) b->cap *= 2; b->d = realloc(b->d, b->cap); }
  memcpy(b->d + b->n, p, n); b->n += n;
}
static void buf_u8(Buf *b, unsigned char v) { buf_put(b, &v, 1); }
static void ebml_id(Buf *b, unsigned id) {
  if (id < 0x100) buf_u8(b, (unsigned char)id);
  else if (id < 0x10000) { buf_u8(b, (unsigned char)(id >> 8)); buf_u8(b, (unsigned char)id); }
  else if (id < 0x1000000) { buf_u8(b, (unsigned char)(id >> 16)); buf_u8(b, (unsigned char)(id >> 8)); buf_u8(b, (unsigned char)id); }
  else { buf_u8(b, (unsigned char)(id >> 24)); buf_u8(b, (unsigned char)(id >> 16)); buf_u8(b, (unsigned char)(id >> 8)); buf_u8(b, (unsigned char)id); }
}
static void ebml_sz(Buf *b, size_t sz) {
  if (sz < 0x7f) { buf_u8(b, (unsigned char)(0x80 | sz)); }
  else if (sz < 0x3fff) { buf_u8(b, (unsigned char)(0x40 | (sz >> 8))); buf_u8(b, (unsigned char)(sz & 0xff)); }
  else { buf_u8(b, (unsigned char)(0x10 | (sz >> 24))); buf_u8(b, (unsigned char)((sz >> 16) & 0xff)); buf_u8(b, (unsigned char)((sz >> 8) & 0xff)); buf_u8(b, (unsigned char)(sz & 0xff)); }
}
static void ebml_el(Buf *b, unsigned id, const void *p, size_t n) { ebml_id(b, id); ebml_sz(b, n); buf_put(b, p, n); }
static void ebml_uint(Buf *b, unsigned id, unsigned v) { unsigned char x = (unsigned char)v; ebml_el(b, id, &x, 1); }
static void ebml_str(Buf *b, unsigned id, const char *s) { ebml_el(b, id, s, strlen(s)); }

static void add_sub_track(Buf *tracks, int num, const char *codec, const char *lang, const char *bcp, const char *name, int forced) {
  Buf te = {0};
  ebml_uint(&te, 0xD7, (unsigned)num);
  ebml_uint(&te, 0x83, 17);
  ebml_str(&te, 0x86, codec);
  if (lang) ebml_str(&te, 0x22B59C, lang);
  if (bcp) ebml_str(&te, 0x22B59D, bcp);
  if (name) ebml_str(&te, 0x536E, name);
  if (forced) ebml_uint(&te, 0x55AA, 1);
  ebml_el(tracks, 0xAE, te.d, te.n);
  free(te.d);
}

static void build_test_mkv(Buf *out) {
  Buf tr = {0};
  /* track 1: video */
  { Buf te = {0}; ebml_uint(&te, 0xD7, 1); ebml_uint(&te, 0x83, 1); ebml_str(&te, 0x86, "V_MPEG4/ISO/AVC"); ebml_el(&tr, 0xAE, te.d, te.n); free(te.d); }
  /* track 2: audio */
  { Buf te = {0}; ebml_uint(&te, 0xD7, 2); ebml_uint(&te, 0x83, 2); ebml_str(&te, 0x86, "A_EAC3"); ebml_str(&te, 0x22B59C, "eng"); ebml_el(&tr, 0xAE, te.d, te.n); free(te.d); }
  /* 28 subtitle tracks; late tracks > 16 include pt-PT, forced, and full Brazil pt-BR at #22 */
  for (int i = 0; i < 28; i++) {
    int num = 3 + i;
    if (i == 0) add_sub_track(&tr, num, "S_TEXT/UTF8", "eng", "en-US", "English", 0);
    else if (i == 18) add_sub_track(&tr, num, "S_TEXT/UTF8", "por", "pt-PT", "Portugal", 0);
    else if (i == 19) add_sub_track(&tr, num, "S_TEXT/UTF8", "por", "pt-BR", "Brazil Forced", 1);
    else if (i == 21) add_sub_track(&tr, num, "S_TEXT/UTF8", "por", "pt-BR", "Brazil", 0);
    else if (i == 24) add_sub_track(&tr, num, "S_TEXT/UTF8", NULL, "pt-BR", "Only BCP47", 0);
    else add_sub_track(&tr, num, "S_TEXT/UTF8", "spa", NULL, "Other", 0);
  }
  Buf seg = {0};
  ebml_el(&seg, 0x1654AE6B, tr.d, tr.n);
  free(tr.d);
  /* empty Cluster so firstCluster exists */
  Buf cl = {0}; unsigned char ts0 = 0; ebml_el(&cl, 0xE7, &ts0, 1);
  ebml_el(&seg, 0x1F43B675, cl.d, cl.n);
  free(cl.d);

  unsigned char hdr[8] = { 0x42, 0x86, 0x81, 0x01 };
  ebml_el(out, 0x1A45DFA3, hdr, 4);
  ebml_el(out, 0x18538067, seg.d, seg.n);
  free(seg.d);
}

static int bad;
#define CHK(cond, msg) do { if (!(cond)) { bad++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)

typedef struct { SubEntry *subs; int n, ok, done; } ListRes;
static void on_list_res(SubEntry *subs, int n, int ok, void *ud) {
  ListRes *r = ud; r->subs = subs; r->n = n; r->ok = ok; r->done = 1;
}

typedef struct { SubEntry *subs; int n, final, ok; } FindRes;
static void on_find_res(SubEntry *subs, int n, int final, int ok, void *ud) {
  FindRes *r = ud;
  free(r->subs);
  r->subs = subs; r->n = n; r->final = final; r->ok = ok;
}

int main(void) {
  /* 1. Language display names for regional codes */
  CHK(subs_sub_name("pt-BR") && !strcmp(subs_sub_name("pt-BR"), "Portuguese (BR)"), "subs_sub_name pt-BR");
  CHK(subs_sub_name("pob") && !strcmp(subs_sub_name("pob"), "Portuguese (BR)"), "subs_sub_name pob");
  CHK(subs_sub_name("es-419") && !strcmp(subs_sub_name("es-419"), "Spanish (LA)"), "subs_sub_name es-419");

  /* 2. subs_entry_facts: unmarked vs hash-matched & full filename preserved */
  {
    SubEntry e; memset(&e, 0, sizeof e);
    cJSON *j = cJSON_Parse("{\"m\":\"i\",\"lang\":\"pob\",\"url\":\"http://x/1.srt\",\"releaseName\":\"The.Office.US.S04E13.Dinner.Party\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 0, "m:i must stay hm=0");
    cJSON_Delete(j);

    memset(&e, 0, sizeof e);
    j = cJSON_Parse("{\"lang\":\"pob\",\"url\":\"http://x/2.srt\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 0, "missing match marker must stay hm=0");
    cJSON_Delete(j);

    memset(&e, 0, sizeof e);
    j = cJSON_Parse("{\"m\":\"h\",\"lang\":\"pob\",\"url\":\"http://x/3.srt\",\"fileName\":\"The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.pt-BR.srt\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 1, "m:h sets hm=1");
    CHK(strstr(e.rel, "-playWEB") != NULL, "long release filename must not truncate group tag");
    cJSON_Delete(j);

    memset(&e, 0, sizeof e);
    j = cJSON_Parse("{\"matchedBy\":\"MovieHash\",\"lang\":\"pob\",\"url\":\"http://x/4.srt\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 1, "matchedBy MovieHash (case-insensitive) sets hm=1");
    cJSON_Delete(j);
  }

  /* 3. Matroska 28-track + BCP-47 test */
  {
    Buf mkvBuf = {0};
    build_test_mkv(&mkvBuf);
    MN.mkvBuf = mkvBuf.d; MN.mkvLen = mkvBuf.n;
    MkvSession *ms = mkv_open("http://stream.test/movie.mkv", 0, 0);
    for (int i = 0; i < 200 && !mkv_listed(ms); i++) usleep(5000);
    CHK(mkv_listed(ms), "synthetic mkv listed");
    MkvTrack tr[64];
    int nt = mkv_tracks(ms, tr, 64);
    CHK(nt == 28, "mkv_tracks returns all 28 subtitle tracks");
    CHK(nt >= 25 && !strcasecmp(tr[21].lang, "pt-BR"), "track #22 keeps pt-BR BCP-47 tag");
    CHK(nt >= 25 && !strcmp(tr[21].name, "Brazil"), "track #22 keeps Brazil name");
    CHK(nt >= 25 && !strcasecmp(tr[18].lang, "pt-PT"), "track #19 keeps pt-PT BCP-47 tag");
    CHK(nt >= 25 && tr[19].forced == 1, "track #20 keeps forced=1");
    CHK(nt >= 25 && !strcasecmp(tr[24].lang, "pt-BR"), "track #25 with only LanguageBCP47 keeps pt-BR instead of eng");
    mkv_close(ms);
    free(mkvBuf.d);
  }

  /* 4. subs_find deduplication preserves hm=1 when duplicate arrives second */
  {
    mock_addons = cJSON_Parse("["
      "{\"transportUrl\":\"http://addon0.test/manifest.json\",\"manifest\":{\"name\":\"A0\",\"resources\":[\"subtitles\"],\"types\":[\"series\"]}},"
      "{\"transportUrl\":\"http://addon1.test/manifest.json\",\"manifest\":{\"name\":\"A1\",\"resources\":[\"subtitles\"],\"types\":[\"series\"]}}"
    "]");
    MN.findStatuses[0] = 200;
    MN.findBodies[0] = "{\"subtitles\":[{\"lang\":\"pob\",\"url\":\"http://sub.test/same.srt\"}]}";
    MN.findStatuses[1] = 200;
    MN.findBodies[1] = "{\"subtitles\":[{\"lang\":\"pob\",\"url\":\"http://sub.test/same.srt\",\"hashMatch\":true,\"fileName\":\"The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.srt\"}]}";
    SubQuery q; memset(&q, 0, sizeof q);
    snprintf(q.type, sizeof q.type, "series");
    snprintf(q.vid, sizeof q.vid, "tt0386676:4:9");
    snprintf(q.url, sizeof q.url, "http://stream.test/hashable.mkv");
    snprintf(q.filename, sizeof q.filename, "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv");
    q.hashable = 1;
    MN.rangeCalls = 0; MN.nFindUrls = 0;
    FindRes fr = {0};
    subs_find(&q, NULL, 0, on_find_res, &fr);
    for (int i = 0; i < 200 && !fr.final; i++) { usleep(5000); subs_pump(); }
    CHK(fr.final == 1 && fr.n == 1, "dedup keeps single entry for same URL");
    CHK(fr.n == 1 && fr.subs[0].hm == 1, "dedup preserves hm=1 from second addon");
    CHK(fr.n == 1 && strstr(fr.subs[0].rel, "Local.Ad") != NULL, "dedup merges missing rel");
    CHK(MN.rangeCalls == 2, "hash computed once via two range requests");
    free(fr.subs);
    cJSON_Delete(mock_addons); mock_addons = NULL;
  }

  /* 5. subs_list_q sends file hints and reuses cached hash without extra range probes */
  {
    MN.listStatus = 200;
    MN.listBody = "{\"subtitles\":[{\"m\":\"i\",\"lang\":\"pob\",\"url\":\"http://os/idonly.srt\"},{\"m\":\"h\",\"lang\":\"pob\",\"url\":\"http://os/hash.srt\"}]}";
    MN.lastListUrl[0] = 0;
    SubQuery q; memset(&q, 0, sizeof q);
    snprintf(q.type, sizeof q.type, "series");
    snprintf(q.vid, sizeof q.vid, "tt0386676:4:9");
    snprintf(q.url, sizeof q.url, "http://stream.test/hashable.mkv");
    snprintf(q.filename, sizeof q.filename, "The.Office.US.S04E09.Local.Ad.1080p.AMZN.WEB-DL.DDP2.0.H.264-playWEB.mkv");
    q.hashable = 1;
    int beforeRange = MN.rangeCalls;
    ListRes lr = {0};
    subs_list_q(&q, on_list_res, &lr);
    for (int i = 0; i < 200 && !lr.done; i++) { usleep(5000); subs_pump(); }
    CHK(lr.done && lr.ok && lr.n == 2, "subs_list_q returns 2 entries");
    CHK(strstr(MN.lastListUrl, "videoHash=") != NULL && strstr(MN.lastListUrl, "filename=") != NULL, "subs_list_q sends videoHash and filename");
    CHK(MN.rangeCalls == beforeRange, "subs_list_q reuses cached hash without extra range probes");
    CHK(lr.subs[0].hm == 0 && lr.subs[1].hm == 1, "subs_list_q keeps m:i as hm=0 and m:h as hm=1");
    free(lr.subs);
  }

  /* 6. Reject false-positive matchedBy strings & ignore hm without sent videoHash */
  {
    SubEntry e; memset(&e, 0, sizeof e);
    cJSON *j = cJSON_Parse("{\"matchedBy\":\"no videoHash match\",\"lang\":\"pob\",\"url\":\"http://x/nohash.srt\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 0, "matchedBy='no videoHash match' must stay hm=0");
    cJSON_Delete(j);

    memset(&e, 0, sizeof e);
    j = cJSON_Parse("{\"matchedBy\":\"hash_miss\",\"lang\":\"pob\",\"url\":\"http://x/miss.srt\"}");
    subs_entry_facts(&e, j);
    CHK(e.hm == 0, "matchedBy='hash_miss' must stay hm=0");
    cJSON_Delete(j);

    MN.listStatus = 200;
    MN.listBody = "{\"subtitles\":[{\"m\":\"h\",\"hashMatch\":true,\"lang\":\"pob\",\"url\":\"http://os/fakehash.srt\"}]}";
    SubQuery q; memset(&q, 0, sizeof q);
    snprintf(q.type, sizeof q.type, "series");
    snprintf(q.vid, sizeof q.vid, "tt0386676:4:9");
    snprintf(q.url, sizeof q.url, "http://stream.test/unhashable.mkv");
    q.hashable = 0;
    ListRes lr = {0};
    subs_list_q(&q, on_list_res, &lr);
    for (int i = 0; i < 200 && !lr.done; i++) { usleep(5000); subs_pump(); }
    CHK(lr.done && lr.n == 1 && lr.subs[0].hm == 0, "hm stripped when request sent no videoHash");
    free(lr.subs);

    mock_addons = cJSON_Parse("[{\"transportUrl\":\"http://addon0.test/manifest.json\",\"manifest\":{\"name\":\"A0\",\"resources\":[\"subtitles\"],\"types\":[\"series\"]}}]");
    MN.findStatuses[0] = 200;
    MN.findBodies[0] = "{\"subtitles\":[{\"lang\":\"pob\",\"url\":\"http://sub.test/fakeaddon.srt\",\"hashMatch\":true}]}";
    FindRes fr = {0};
    subs_find(&q, NULL, 0, on_find_res, &fr);
    for (int i = 0; i < 200 && !fr.final; i++) { usleep(5000); subs_pump(); }
    CHK(fr.final && fr.n == 1 && fr.subs[0].hm == 0, "addon hm stripped when request sent no videoHash");
    free(fr.subs);
    cJSON_Delete(mock_addons); mock_addons = NULL;
  }

  /* 7. Close -> reopen session gate rejects delayed reply from previous episode */
  {
    SubReqGate gate = {0};
    unsigned tokEp1 = subpick_gate_next(&gate);
    subpick_gate_reset(&gate); /* simulated finish_close */
    unsigned tokEp2 = subpick_gate_next(&gate); /* reopened new episode */
    CHK(subpick_gate_accept(&gate, 1, 0, tokEp1) == 0, "delayed ep1 token rejected after close+reopen");
    CHK(subpick_gate_accept(&gate, 1, 0, tokEp2) == 1, "current ep2 token accepted after close+reopen");
    CHK(subpick_gate_accept(&gate, 0, 0, tokEp2) == 0, "closed player rejects current token");
  }

  /* 8. Concurrent 4-busy-slot + 5th-URL hash_keep/hash_acquire never corrupts URL->hash mapping */
  {
    pthread_mutex_lock(&MN.mu);
    MN.gateActive = 1; MN.gateOpen = 0; MN.gateEntered = 0; MN.nListUrls = 0;
    pthread_mutex_unlock(&MN.mu);
    MN.listStatus = 200;
    MN.listBody = "{\"subtitles\":[]}";

    ListRes lr[5]; memset(lr, 0, sizeof lr);
    for (int i = 0; i < 4; i++) {
      SubQuery q; memset(&q, 0, sizeof q);
      snprintf(q.type, sizeof q.type, "movie");
      snprintf(q.vid, sizeof q.vid, "tt999000%d", i);
      snprintf(q.url, sizeof q.url, "http://stream.test/slowgate%d.mkv", i);
      q.hashable = 1;
      subs_list_q(&q, on_list_res, &lr[i]);
    }
    pthread_mutex_lock(&MN.mu);
    for (int w = 0; w < 200 && MN.gateEntered < 4; w++) {
      pthread_mutex_unlock(&MN.mu);
      usleep(5000);
      pthread_mutex_lock(&MN.mu);
    }
    CHK(MN.gateEntered == 4, "all 4 hash workers entered net_range_get concurrently");
    pthread_mutex_unlock(&MN.mu);

    /* 5th URL runs hash_keep via subs_find while all 4 hash_acquire slots are busy */
    SubQuery qKeep; memset(&qKeep, 0, sizeof qKeep);
    snprintf(qKeep.type, sizeof qKeep.type, "movie");
    snprintf(qKeep.vid, sizeof qKeep.vid, "tt9990008");
    snprintf(qKeep.url, sizeof qKeep.url, "http://stream.test/prehashed.mkv");
    snprintf(qKeep.hash, sizeof qKeep.hash, "cafebabe12345678");
    qKeep.size = 123456789;
    mock_addons = cJSON_Parse("[{\"transportUrl\":\"http://addon0.test/manifest.json\",\"manifest\":{\"name\":\"A0\",\"resources\":[\"subtitles\"],\"types\":[\"movie\"]}}]");
    MN.findStatuses[0] = 200; MN.findBodies[0] = "{\"subtitles\":[]}";
    FindRes frKeep = {0};
    subs_find(&qKeep, NULL, 0, on_find_res, &frKeep);

    /* 6th URL waits in hash_acquire for a free slot */
    SubQuery q5; memset(&q5, 0, sizeof q5);
    snprintf(q5.type, sizeof q5.type, "movie");
    snprintf(q5.vid, sizeof q5.vid, "tt9990004");
    snprintf(q5.url, sizeof q5.url, "http://stream.test/slowgate4.mkv");
    q5.hashable = 1;
    subs_list_q(&q5, on_list_res, &lr[4]);

    usleep(30000);
    pthread_mutex_lock(&MN.mu);
    MN.gateOpen = 1;
    pthread_cond_broadcast(&MN.cv);
    pthread_mutex_unlock(&MN.mu);

    for (int w = 0; w < 400; w++) {
      subs_pump();
      int allDone = frKeep.final;
      for (int i = 0; i < 5; i++) if (!lr[i].done) allDone = 0;
      if (allDone) break;
      usleep(5000);
    }

    char expected[5][17];
    for (int i = 0; i < 5; i++) {
      char u[128]; double sz = 0; snprintf(u, sizeof u, "http://stream.test/slowgate%d.mkv", i);
      MN.gateActive = 0;
      CHK(subs_os_hash(u, &sz, expected[i]) == 1, "direct expected hash computed");
    }
    int matched[5] = {0};
    for (int k = 0; k < MN.nListUrls; k++) {
      for (int i = 0; i < 5; i++) {
        char vidTag[32]; snprintf(vidTag, sizeof vidTag, "tt999000%d", i);
        if (strstr(MN.listUrls[k], vidTag)) {
          char wantParam[32]; snprintf(wantParam, sizeof wantParam, "videoHash=%s", expected[i]);
          CHK(strstr(MN.listUrls[k], wantParam) != NULL, "concurrent slot request carried its own exact videoHash");
          matched[i] = 1;
        }
      }
    }
    for (int i = 0; i < 5; i++) CHK(matched[i] == 1, "all 5 slowgate requests completed");
    for (int i = 0; i < 5; i++) free(lr[i].subs);
    free(frKeep.subs);
    cJSON_Delete(mock_addons); mock_addons = NULL;
  }

  /* 9. Built-in OpenSubtitles filters to configured default + fallback languages before hitting 256-entry cap */
  {
    static char bigBuf[65536];
    size_t off = (size_t)snprintf(bigBuf, sizeof bigBuf, "{\"subtitles\":[");
    for (int i = 0; i < 270; i++) {
      const char *lg = (i % 3 == 0) ? "ara" : (i % 3 == 1) ? "spa" : "pt-pt";
      off += (size_t)snprintf(bigBuf + off, sizeof bigBuf - off,
        "%s{\"m\":\"i\",\"lang\":\"%s\",\"url\":\"http://os/%s_%d.srt\"}", i ? "," : "", lg, lg, i);
    }
    off += (size_t)snprintf(bigBuf + off, sizeof bigBuf - off,
      ",{\"m\":\"i\",\"lang\":\"eng\",\"url\":\"http://os/eng_last.srt\"},{\"m\":\"i\",\"lang\":\"pob\",\"url\":\"http://os/pob_last.srt\"}]}");
    MN.listStatus = 200;
    MN.listBody = bigBuf;

    SubQuery q = {0};
    snprintf(q.type, sizeof q.type, "movie");
    snprintf(q.vid, sizeof q.vid, "tt9991234");
    snprintf(q.lang1, sizeof q.lang1, "pob");
    snprintf(q.lang2, sizeof q.lang2, "eng");
    ListRes lr = {0};
    subs_list_q(&q, on_list_res, &lr);
    for (int i = 0; i < 200 && !lr.done; i++) { usleep(5000); subs_pump(); }
    CHK(lr.done && lr.ok && lr.n == 2, "OpenSubtitles filter keeps only configured primary + fallback across >260 other-lang entries");
    CHK(lr.n == 2 && !strcmp(lr.subs[0].lang, "pob") && !strcmp(lr.subs[1].lang, "eng"),
        "OpenSubtitles filter orders primary language (pob) before fallback (eng) and excludes pt-pt/ara/spa");
    free(lr.subs);
  }

  printf(bad ? "test_subs_mkv: %d FAILED\n" : "test_subs_mkv: all passed\n", bad);
  return bad != 0;
}
