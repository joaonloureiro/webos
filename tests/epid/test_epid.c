#include <assert.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "core/addons.h"
#include "core/app.h"
#include "core/httpd.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/net.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/tmdb.h"
#include "platform/plat.h"

/* ---- minimal platform / app / store / net stubs ---- */
static char gStoreDir[1024] = "/tmp/sb_epid_store";
static char gLang[16] = "pt-BR";
static unsigned gFrame = 1;
static unsigned gAddonGen = 1;
static const char *gNetMode = "office_combined";

const char *store_data_dir(void) { return gStoreDir; }
const char *store_get(const char *k, const char *def) { (void)k; return def; }
void store_set(const char *k, const char *v) { (void)k; (void)v; }
const char *i18n_lang(void) { return gLang; }
unsigned app_frame(void) { return gFrame; }
double app_now(void) { return 1000.0; }
void plat_thread_background(int nice) { (void)nice; }
void httpd_set_key_handler(int (*fn)(const char *)) { (void)fn; }

unsigned net_get_hdr(const char *url, const char *hdr, NetCb cb, void *ud) {
  (void)url; (void)hdr; (void)cb; (void)ud; return 0;
}

static const char *tmdb_fixture_body(const char *url, int *st) {
  *st = 200;
  if (strstr(url, "/find/")) {
    return "{\"tv_results\":[{\"id\":2316}],\"movie_results\":[]}";
  }
  if (strstr(url, "/season/1?")) {
    return "{\"episodes\":["
      "{\"episode_number\":1,\"name\":\"Piloto\",\"overview\":\"S01E01 PT\",\"air_date\":\"2005-03-24\"},"
      "{\"episode_number\":2,\"name\":\"Dia da Diversidade\",\"overview\":\"S01E02 PT\",\"air_date\":\"2005-03-29\"},"
      "{\"episode_number\":3,\"name\":\"Plano de Saude\",\"overview\":\"S01E03 PT\",\"air_date\":\"2005-04-05\"},"
      "{\"episode_number\":4,\"name\":\"A Alianca\",\"overview\":\"S01E04 PT\",\"air_date\":\"2005-04-12\"},"
      "{\"episode_number\":5,\"name\":\"Basquete\",\"overview\":\"S01E05 PT\",\"air_date\":\"2005-04-19\"},"
      "{\"episode_number\":6,\"name\":\"Garota Gostosa\",\"overview\":\"S01E06 PT\",\"air_date\":\"2005-04-26\"}"
      "]}";
  }
  if (strstr(url, "/season/4?")) {
    if (!strcmp(gNetMode, "office_split_tmdb")) {
      /* Reverse case: TMDB has 19 split episodes (with air dates matching split layout) */
      static char buf[8192];
      int pos = snprintf(buf, sizeof buf, "{\"episodes\":[");
      for (int e = 1; e <= 19; e++) {
        const char *nm = e == 5 ? "Festa de Lancamento Pt 1" : e == 9 ? "Anuncio Local Split" : e == 13 ? "Jantar Split" : "Episodio";
        const char *dt = e == 5 ? "2007-10-11" : e == 9 ? "2007-10-25" : e == 13 ? "2008-04-10" : "2007-10-01";
        pos += snprintf(buf + pos, sizeof buf - (size_t)pos,
                        "%s{\"episode_number\":%d,\"name\":\"%s\",\"overview\":\"Desc %d\",\"air_date\":\"%s\"}",
                        e > 1 ? "," : "", e, nm, e, dt);
      }
      snprintf(buf + pos, sizeof buf - (size_t)pos, "]}");
      return buf;
    }
    if (!strcmp(gNetMode, "ongoing_tmdb")) {
      return "{\"episodes\":["
        "{\"episode_number\":1,\"name\":\"Ep 1 PT\",\"overview\":\"O1\",\"air_date\":\"2024-01-01\"},"
        "{\"episode_number\":2,\"name\":\"Ep 2 PT\",\"overview\":\"O2\",\"air_date\":\"2024-01-08\"},"
        "{\"episode_number\":3,\"name\":\"Ep 3 PT\",\"overview\":\"O3\",\"air_date\":\"2024-01-15\"},"
        "{\"episode_number\":4,\"name\":\"Ep 4 PT\",\"overview\":\"O4\",\"air_date\":\"2024-01-22\"},"
        "{\"episode_number\":5,\"name\":\"Ep 5 PT\",\"overview\":\"O5\",\"air_date\":\"2024-01-29\"},"
        "{\"episode_number\":6,\"name\":\"Ep 6 PT\",\"overview\":\"O6\",\"air_date\":\"2024-02-05\"},"
        "{\"episode_number\":7,\"name\":\"Ep 7 PT\",\"overview\":\"O7\",\"air_date\":\"2024-02-12\"},"
        "{\"episode_number\":8,\"name\":\"Ep 8 PT\",\"overview\":\"O8\",\"air_date\":\"2024-02-19\"},"
        "{\"episode_number\":9,\"name\":\"Ep 9 PT\",\"overview\":\"O9\",\"air_date\":\"2099-01-01\"},"
        "{\"episode_number\":10,\"name\":\"Ep 10 PT\",\"overview\":\"O10\",\"air_date\":\"2099-01-08\"}"
        "]}";
    }
    if (!strcmp(gNetMode, "shifted_dates_tmdb")) {
      return "{\"episodes\":["
        "{\"episode_number\":1,\"name\":\"Shifted 1\",\"overview\":\"D1\",\"air_date\":\"2020-01-01\"},"
        "{\"episode_number\":2,\"name\":\"Shifted 2\",\"overview\":\"D2\",\"air_date\":\"2020-01-20\"}"
        "]}";
    }
    if (!strcmp(gNetMode, "tz_2day_tmdb")) {
      return "{\"episodes\":["
        "{\"episode_number\":1,\"name\":\"TZ Ep 1 PT\",\"overview\":\"D1\",\"air_date\":\"2020-01-03\"},"
        "{\"episode_number\":2,\"name\":\"TZ Ep 2 PT\",\"overview\":\"D2\",\"air_date\":\"2020-01-08\"}"
        "]}";
    }
    /* Default: 14 combined Office S04 episodes */
    return "{\"episodes\":["
      "{\"episode_number\":1,\"name\":\"Corrida Beneficente\",\"overview\":\"C1\",\"air_date\":\"2007-09-27\"},"
      "{\"episode_number\":2,\"name\":\"Dunder Mifflin Infinity\",\"overview\":\"C2\",\"air_date\":\"2007-10-04\"},"
      "{\"episode_number\":3,\"name\":\"Festa de Lancamento\",\"overview\":\"C3\",\"air_date\":\"2007-10-11\"},"
      "{\"episode_number\":4,\"name\":\"Dinheiro\",\"overview\":\"C4\",\"air_date\":\"2007-10-18\"},"
      "{\"episode_number\":5,\"name\":\"Anuncio Local\",\"overview\":\"C5\",\"air_date\":\"2007-10-25\"},"
      "{\"episode_number\":6,\"name\":\"Guerra de Ramais\",\"overview\":\"C6\",\"air_date\":\"2007-11-01\"},"
      "{\"episode_number\":7,\"name\":\"Sobrevivente\",\"overview\":\"C7\",\"air_date\":\"2007-11-08\"},"
      "{\"episode_number\":8,\"name\":\"O Depoimento\",\"overview\":\"C8\",\"air_date\":\"2007-11-15\"},"
      "{\"episode_number\":9,\"name\":\"Jantar\",\"overview\":\"C9\",\"air_date\":\"2008-04-10\"},"
      "{\"episode_number\":10,\"name\":\"Cadeira de Modelo\",\"overview\":\"C10\",\"air_date\":\"2008-04-17\"},"
      "{\"episode_number\":11,\"name\":\"Noite do Cassino PT\",\"overview\":\"C11\",\"air_date\":\"2008-04-24\"},"
      "{\"episode_number\":12,\"name\":\"Viagem\",\"overview\":\"C12\",\"air_date\":\"2008-05-01\"},"
      "{\"episode_number\":13,\"name\":\"Feira de Empregos\",\"overview\":\"C13\",\"air_date\":\"2008-05-08\"},"
      "{\"episode_number\":14,\"name\":\"Adeus Toby\",\"overview\":\"C14\",\"air_date\":\"2008-05-15\"}"
      "]}";
  }
  /* /tv/2316 details */
  return "{\"id\":2316,"
    "\"translations\":{\"translations\":[{\"iso_639_1\":\"pt\",\"iso_3166_1\":\"BR\",\"data\":{\"name\":\"Vida de Escritorio\",\"overview\":\"Serie PT-BR\"}}]},"
    "\"genres\":[{\"name\":\"Comedia\"}],"
    "\"images\":{\"logos\":[],\"posters\":[]},"
    "\"seasons\":[{\"season_number\":1,\"episode_count\":6},{\"season_number\":4,\"episode_count\":14}]}";
}

unsigned char *net_fetch_sync_hdr(const char *url, const char *hdr, size_t *len, int *status, int timeoutMs) {
  (void)hdr; (void)timeoutMs;
  int st = 0;
  const char *body = tmdb_fixture_body(url, &st);
  if (status) *status = st;
  size_t n = strlen(body);
  unsigned char *out = malloc(n + 1);
  memcpy(out, body, n + 1);
  if (len) *len = n;
  return out;
}

/* ---- sb_meta harness (mirrors metarescue harness using real addons.c) ---- */
typedef struct { int kind, used, first; unsigned id; NetCb cb; void *ud; char url[600]; } Pending;
static Pending gPend[64]; static int gNp; static unsigned gNextId = 1;
static int gRunMs = -1, gDiskOk, gDiskWrites, gMetaCalls;
static cJSON *gAddons, *gMetaGot;
static char gDiskBody[32768];
static unsigned enq(int kind, int first, const char *url, NetCb cb, void *ud) {
  assert(gNp < 64);
  gPend[gNp] = (Pending){ kind, 0, first, gNextId++, cb, ud, "" };
  snprintf(gPend[gNp].url, sizeof gPend[gNp].url, "%s", url);
  return gPend[gNp++].id;
}
static int kind_of(const char *url) { return strstr(url, "v3-cinemeta.strem.io") ? 2 : 1; }
unsigned net_get(const char *url, NetCb cb, void *ud) { return enq(kind_of(url), 0, url, cb, ud); }
unsigned net_get_first(const char *url, NetCb cb, void *ud) { return enq(2, 1, url, cb, ud); }
unsigned net_file(const char *path, NetCb cb, void *ud) { (void)path; return enq(3, 0, "disk", cb, ud); }
int net_running_ms(unsigned id) { for (int i = gNp - 1; i >= 0; i--) if (gPend[i].id == id) return gPend[i].used ? -1 : gRunMs; return -1; }
cJSON *net_json(const unsigned char *b) { return b ? cJSON_Parse((const char *)b) : NULL; }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned addon_gen(void) { return gAddonGen; }
cJSON *sb_addons(void) { return gAddons; }
int sb_addon_on(const cJSON *ad) { (void)ad; return 1; }
int cache_file(const char *k, long age, char *path, size_t cap) { (void)k; (void)age; snprintf(path, cap, "disk"); return gDiskOk; }
void cache_write(const char *k, const unsigned char *b, size_t n) { (void)k; assert(n < sizeof gDiskBody); memcpy(gDiskBody, b, n); gDiskBody[n] = 0; gDiskWrites++; }
int sb_is_imdb(const char *id) { return id && id[0] == 't' && id[1] == 't'; }
static void copy_str(char *out, size_t cap, const char *s) { snprintf(out, cap, "%s", s); }
static Uint32 SDL_GetTicks(void) { return 0; }
#include "meta-section.inc"

static void meta_answer(cJSON *m, void *ud) { (void)ud; gMetaCalls++; gMetaGot = m; }
static void reply_meta(int kind, int st, const char *body) {
  for (int i = 0; i < gNp; i++) if (!gPend[i].used && gPend[i].kind == kind) {
    gPend[i].used = 1;
    gPend[i].cb(st, (const unsigned char *)body, body ? strlen(body) : 0, gPend[i].ud);
    return;
  }
  fprintf(stderr, "no request of kind %d waiting\n", kind); abort();
}
static void reset_meta(const char *addonsJson) {
  for (int i = 0; i < 40; i++) { cJSON_Delete(metaMem[i].meta); memset(&metaMem[i], 0, sizeof metaMem[i]); }
  cJSON_Delete(gAddons); gAddons = cJSON_Parse(addonsJson);
  gNp = gDiskOk = gDiskWrites = gMetaCalls = 0; gRunMs = -1; gMetaGot = NULL; gDiskBody[0] = 0;
  gAddonGen++;
}

/* ---- helpers to build synthetic series metadata & load TMDB lookups ---- */
static void add_ep(cJSON *arr, const char *id, int s, int e, const char *name, const char *rel) {
  cJSON *v = cJSON_CreateObject();
  cJSON_AddStringToObject(v, "id", id);
  cJSON_AddNumberToObject(v, "season", s);
  cJSON_AddNumberToObject(v, "episode", e);
  cJSON_AddStringToObject(v, "name", name);
  cJSON_AddStringToObject(v, "overview", name);
  if (rel && *rel) cJSON_AddStringToObject(v, "released", rel);
  cJSON_AddItemToArray(arr, v);
}

static cJSON *make_office_split_meta(const char *id) {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "id", id);
  cJSON_AddStringToObject(m, "name", "The Office (US)");
  cJSON *vs = cJSON_CreateArray();
  const char *s1n[6] = { "Pilot", "Diversity Day", "Health Care", "The Alliance", "Basketball", "Hot Girl" };
  const char *s1d[6] = { "2005-03-24", "2005-03-29", "2005-04-05", "2005-04-12", "2005-04-19", "2005-04-26" };
  for (int e = 1; e <= 6; e++) {
    char eid[64]; snprintf(eid, sizeof eid, "%s:1:%d", id, e);
    add_ep(vs, eid, 1, e, s1n[e - 1], s1d[e - 1]);
  }
  const char *s4n[19] = {
    "Fun Run (Part 1)", "Fun Run (Part 2)", "Dunder Mifflin Infinity (Part 1)", "Dunder Mifflin Infinity (Part 2)",
    "Launch Party (Part 1)", "Launch Party (Part 2)", "Money (Part 1)", "Money (Part 2)",
    "Local Ad", "Branch Wars", "Survivor Man", "The Deposition",
    "Dinner Party", "Chair Model", "Night Out", "Did I Stutter?",
    "Job Fair", "Goodbye, Toby (Part 1)", "Goodbye, Toby (Part 2)"
  };
  const char *s4d[19] = {
    "2007-09-27", "2007-09-27", "2007-10-04", "2007-10-04",
    "2007-10-11", "2007-10-11", "2007-10-18", "2007-10-18",
    "2007-10-25", "2007-11-01", "2007-11-08", "2007-11-15",
    "2008-04-10", "2008-04-17", "2008-04-24", "2008-05-01",
    "2008-05-08", "2008-05-15", "2008-05-15"
  };
  for (int e = 1; e <= 19; e++) {
    char eid[64]; snprintf(eid, sizeof eid, "%s:4:%d", id, e);
    add_ep(vs, eid, 4, e, s4n[e - 1], s4d[e - 1]);
  }
  cJSON_AddItemToObject(m, "videos", vs);
  return m;
}

static cJSON *make_office_combined_meta(const char *id) {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "id", id);
  cJSON_AddStringToObject(m, "name", "The Office (US)");
  cJSON *vs = cJSON_CreateArray();
  for (int e = 1; e <= 6; e++) {
    char eid[64], nm[64]; snprintf(eid, sizeof eid, "%s:1:%d", id, e); snprintf(nm, sizeof nm, "S1E%d", e);
    add_ep(vs, eid, 1, e, nm, "2005-04-01");
  }
  const char *s4n[14] = {
    "Fun Run", "Dunder Mifflin Infinity", "Launch Party", "Money", "Local Ad",
    "Branch Wars", "Survivor Man", "The Deposition", "Dinner Party", "Chair Model",
    "Night Out", "Did I Stutter?", "Job Fair", "Goodbye, Toby"
  };
  const char *s4d[14] = {
    "2007-09-27", "2007-10-04", "2007-10-11", "2007-10-18", "2007-10-25",
    "2007-11-01", "2007-11-08", "2007-11-15", "2008-04-10", "2008-04-17",
    "2008-04-24", "2008-05-01", "2008-05-08", "2008-05-15"
  };
  for (int e = 1; e <= 14; e++) {
    char eid[64]; snprintf(eid, sizeof eid, "%s:4:%d", id, e);
    add_ep(vs, eid, 4, e, s4n[e - 1], s4d[e - 1]);
  }
  cJSON_AddItemToObject(m, "videos", vs);
  return m;
}

static const cJSON *find_ep(const cJSON *meta, const char *vid) {
  const cJSON *v;
  cJSON_ArrayForEach(v, js_arr(meta, "videos")) {
    if (!strcmp(js_str(v, "id", ""), vid)) return v;
  }
  return NULL;
}

static void clear_loc_cache(void) {
  char dir[1200]; snprintf(dir, sizeof dir, "%s/cache/loc", gStoreDir);
  DIR *d = opendir(dir); if (!d) return;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.') continue;
    char p[1400]; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); remove(p);
  }
  closedir(d);
}

static const TmdbLoc *load_loc_fresh(const char *id, const char *mode) {
  gNetMode = mode;
  clear_loc_cache();
  /* trigger cache reset via language toggle */
  snprintf(gLang, sizeof gLang, "en"); gFrame++; (void)tmdb_generation();
  snprintf(gLang, sizeof gLang, "pt-BR"); gFrame++; (void)tmdb_generation();
  for (int i = 0; i < 200; i++) {
    gFrame++;
    int st = tmdb_state("series", id, 0);
    if (st == TMDB_READY) return tmdb_loc("series", id, 0);
    usleep(5000);
  }
  fprintf(stderr, "timed out waiting for tmdb_loc %s\n", id);
  abort();
}

static const TmdbLoc *load_loc_legacy_2elem(const char *id, int splitS4) {
  char path[1400]; snprintf(path, sizeof path, "%s/cache/loc/pt-BR_%s.json", gStoreDir, id);
  cJSON *eps = cJSON_CreateObject();
  for (int e = 1; e <= 6; e++) {
    char k[16], nm[32]; snprintf(k, sizeof k, "1:%d", e); snprintf(nm, sizeof nm, "S1E%d PT", e);
    cJSON *a = cJSON_CreateArray(); cJSON_AddItemToArray(a, cJSON_CreateString(nm)); cJSON_AddItemToArray(a, cJSON_CreateString("D"));
    cJSON_AddItemToObject(eps, k, a);
  }
  int n4 = splitS4 ? 19 : 14;
  for (int e = 1; e <= n4; e++) {
    char k[16], nm[32]; snprintf(k, sizeof k, "4:%d", e);
    if (!splitS4 && e == 5) snprintf(nm, sizeof nm, "Anuncio Local");
    else if (!splitS4 && e == 9) snprintf(nm, sizeof nm, "Jantar");
    else snprintf(nm, sizeof nm, "S4E%d PT", e);
    cJSON *a = cJSON_CreateArray(); cJSON_AddItemToArray(a, cJSON_CreateString(nm)); cJSON_AddItemToArray(a, cJSON_CreateString("D"));
    cJSON_AddItemToObject(eps, k, a);
  }
  cJSON *v = cJSON_CreateObject();
  cJSON_AddStringToObject(v, "name", "Vida de Escritorio");
  cJSON_AddStringToObject(v, "overview", "Serie PT-BR");
  cJSON_AddStringToObject(v, "logo", ""); cJSON_AddStringToObject(v, "poster", "");
  cJSON_AddNumberToObject(v, "ed", 1);
  cJSON_AddItemToObject(v, "genres", cJSON_CreateArray());
  cJSON_AddItemToObject(v, "eps", eps);

  struct timeval tv; gettimeofday(&tv, NULL);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "at", tv.tv_sec * 1000.0);
  cJSON_AddItemToObject(o, "v", v);
  char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
  clear_loc_cache();
  FILE *f = fopen(path, "wb"); assert(f); fwrite(s, 1, strlen(s), f); fclose(f); free(s);

  snprintf(gLang, sizeof gLang, "en"); gFrame++; (void)tmdb_generation();
  snprintf(gLang, sizeof gLang, "pt-BR"); gFrame++; (void)tmdb_generation();
  for (int i = 0; i < 200; i++) {
    gFrame++;
    int st = tmdb_state("series", id, 0);
    if (st == TMDB_READY) return tmdb_loc("series", id, 0);
    usleep(5000);
  }
  abort();
}

static int bad;
#define CHK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); bad++; } } while (0)

int main(int argc, char **argv) {
  if (argc > 1) snprintf(gStoreDir, sizeof gStoreDir, "%s", argv[1]);
  char locDir[1200], kp[1200];
  snprintf(locDir, sizeof locDir, "%s/cache/loc", gStoreDir);
  mkdir(gStoreDir, 0755);
  { char cd[1200]; snprintf(cd, sizeof cd, "%s/cache", gStoreDir); mkdir(cd, 0755); }
  mkdir(locDir, 0755);
  snprintf(kp, sizeof kp, "%s/tmdb.key", gStoreDir);
  { FILE *f = fopen(kp, "wb"); assert(f); fprintf(f, "012345678901234567890123"); fclose(f); }
  tmdb_init();

  /* 1. 19-split meta + 14-combined TMDB PT-BR (with dates): S01 localized, S04 NOT grafted */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386676", "office_combined");
    cJSON *m = make_office_split_meta("tt0386676");
    CHK(tmdb_season_compatible(m, L, 1) == 1, "S01 compatible");
    CHK(tmdb_season_compatible(m, L, 4) == 0, "S04 split vs combined incompatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(m, "locName", ""), "Vida de Escritorio"), "show-level locName still applied");
    CHK(!strcmp(js_str(find_ep(m, "tt0386676:1:1"), "name", ""), "Piloto"), "compatible S01 ep1 localized");
    CHK(!strcmp(js_str(find_ep(m, "tt0386676:4:5"), "name", ""), "Launch Party (Part 1)"), "split S04E05 NOT relabeled Anuncio Local");
    CHK(!strcmp(js_str(find_ep(m, "tt0386676:4:9"), "name", ""), "Local Ad"), "split S04E09 tt0386676:4:9 keeps Local Ad (NOT Jantar)");
    CHK(!strcmp(js_str(find_ep(m, "tt0386676:4:13"), "name", ""), "Dinner Party"), "split S04E13 keeps Dinner Party");
    cJSON_Delete(m);
  }

  /* 2. Undated legacy 2-element cache entries never relabel episodes blindly */
  {
    const TmdbLoc *L = load_loc_legacy_2elem("tt0386677", 0);
    cJSON *m = make_office_split_meta("tt0386677");
    CHK(tmdb_season_compatible(m, L, 1) == 0, "undated S01 not blindly approved");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386677:1:1"), "name", ""), "Pilot"), "undated S01 keeps Pilot");
    CHK(!strcmp(js_str(find_ep(m, "tt0386677:4:9"), "name", ""), "Local Ad"), "legacy cache: split S04E09 NOT grafted with combined Jantar");
    cJSON_Delete(m);
  }

  /* 3. Reverse mismatch: 14-combined meta + 19-split TMDB (with dates and without dates) */
  {
    const TmdbLoc *L1 = load_loc_fresh("tt0386678", "office_split_tmdb");
    cJSON *m1 = make_office_combined_meta("tt0386678");
    tmdb_apply_meta(m1, L1);
    CHK(!strcmp(js_str(find_ep(m1, "tt0386678:4:5"), "name", ""), "Local Ad"), "reverse mismatch with dates: combined E05 NOT relabeled Launch Party");
    CHK(!strcmp(js_str(find_ep(m1, "tt0386678:4:9"), "name", ""), "Dinner Party"), "reverse mismatch with dates: combined E09 NOT relabeled Local Ad");
    cJSON_Delete(m1);

    const TmdbLoc *L2 = load_loc_legacy_2elem("tt0386679", 1);
    cJSON *m2 = make_office_combined_meta("tt0386679");
    tmdb_apply_meta(m2, L2);
    CHK(!strcmp(js_str(find_ep(m2, "tt0386679:4:9"), "name", ""), "Dinner Party"), "reverse mismatch without dates: combined E09 NOT relabeled");
    cJSON_Delete(m2);
  }

  /* 4. Matching combined order: 14-combined meta + 14-combined TMDB -> localized */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386680", "office_combined");
    cJSON *m = make_office_combined_meta("tt0386680");
    CHK(tmdb_season_compatible(m, L, 4) == 1, "matching combined S04 compatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386680:4:9"), "name", ""), "Jantar"), "matching combined S04E09 localized to Jantar");
    cJSON_Delete(m);
  }

  /* 5. Ongoing season: meta E01..E08 aired; TMDB E01..E10 matching on E01..E08 */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386681", "ongoing_tmdb");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386681");
    cJSON *vs = cJSON_CreateArray();
    const char *dts[8] = { "2024-01-01", "2024-01-08", "2024-01-15", "2024-01-22", "2024-01-29", "2024-02-05", "2024-02-12", "2024-02-19" };
    for (int e = 1; e <= 8; e++) {
      char eid[32], nm[32]; snprintf(eid, sizeof eid, "tt0386681:4:%d", e); snprintf(nm, sizeof nm, "Orig %d", e);
      add_ep(vs, eid, 4, e, nm, dts[e - 1]);
    }
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_season_compatible(m, L, 4) == 1, "ongoing season compatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386681:4:1"), "name", ""), "Ep 1 PT"), "ongoing season E01 localized");
    CHK(!strcmp(js_str(find_ep(m, "tt0386681:4:8"), "name", ""), "Ep 8 PT"), "ongoing season E08 localized");
    cJSON_Delete(m);
  }

  /* 6. Same-length season with shifted air dates (> 3 days apart) -> NOT grafted */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386682", "shifted_dates_tmdb");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386682");
    cJSON *vs = cJSON_CreateArray();
    add_ep(vs, "tt0386682:4:1", 4, 1, "Orig 1", "2020-01-01");
    add_ep(vs, "tt0386682:4:2", 4, 2, "Orig 2", "2020-01-08");
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_season_compatible(m, L, 4) == 0, "shifted dates season incompatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386682:4:2"), "name", ""), "Orig 2"), "same-length shifted dates NOT grafted");
    cJSON_Delete(m);
  }

  /* 7. Same-length season within +/-2 day timezone tolerance -> localized */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386683", "tz_2day_tmdb");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386683");
    cJSON *vs = cJSON_CreateArray();
    add_ep(vs, "tt0386683:4:1", 4, 1, "Orig 1", "2020-01-01");
    add_ep(vs, "tt0386683:4:2", 4, 2, "Orig 2", "2020-01-08");
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_season_compatible(m, L, 4) == 1, "+/-2d timezone delta compatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386683:4:1"), "name", ""), "TZ Ep 1 PT"), "+/-2d timezone delta localized");
    cJSON_Delete(m);
  }

  /* 8. sb_meta() addon selection and episode ID preservation (split vs combined) */
  {
    const char *ADDON_LIST = "[{\"transportUrl\":\"https://split.test/manifest.json\",\"manifest\":{\"id\":\"split.meta\",\"name\":\"Split\",\"types\":[\"series\"],\"resources\":[\"meta\"]}},{\"transportUrl\":\"https://v3-cinemeta.strem.io/manifest.json\",\"manifest\":{\"id\":\"cinemeta\",\"name\":\"Cinemeta\",\"types\":[\"series\"],\"resources\":[\"meta\"]}}]";
    reset_meta(ADDON_LIST);

    cJSON *splitMeta = make_office_split_meta("tt0386676");
    cJSON *splitWrap = cJSON_CreateObject(); cJSON_AddItemToObject(splitWrap, "meta", splitMeta);
    char *splitStr = cJSON_PrintUnformatted(splitWrap); cJSON_Delete(splitWrap);

    cJSON *combMeta = make_office_combined_meta("tt0386676");
    cJSON *combWrap = cJSON_CreateObject(); cJSON_AddItemToObject(combWrap, "meta", combMeta);
    char *combStr = cJSON_PrintUnformatted(combWrap); cJSON_Delete(combWrap);

    /* Split addon answers promptly -> 19 split rows preserved, E05/E06 & E07/E08 kept, tt0386676:4:9 is Local Ad */
    sb_meta("series", "tt0386676", meta_answer, NULL);
    gRunMs = 100; sb_meta_tick();
    reply_meta(1, 200, splitStr);
    CHK(gMetaCalls == 1 && gMetaGot != NULL, "split addon meta delivered");
    const cJSON *e5 = find_ep(gMetaGot, "tt0386676:4:5"), *e6 = find_ep(gMetaGot, "tt0386676:4:6");
    const cJSON *e7 = find_ep(gMetaGot, "tt0386676:4:7"), *e8 = find_ep(gMetaGot, "tt0386676:4:8");
    const cJSON *e9 = find_ep(gMetaGot, "tt0386676:4:9");
    CHK(e5 && !strcmp(js_str(e5, "name", ""), "Launch Party (Part 1)"), "split E05 Launch Party Pt 1 preserved");
    CHK(e6 && !strcmp(js_str(e6, "name", ""), "Launch Party (Part 2)"), "split E06 Launch Party Pt 2 preserved");
    CHK(e7 && !strcmp(js_str(e7, "name", ""), "Money (Part 1)"), "split E07 Money Pt 1 preserved");
    CHK(e8 && !strcmp(js_str(e8, "name", ""), "Money (Part 2)"), "split E08 Money Pt 2 preserved");
    CHK(e9 && !strcmp(js_str(e9, "id", ""), "tt0386676:4:9") && !strcmp(js_str(e9, "name", ""), "Local Ad"),
        "split E09 keeps exact video ID tt0386676:4:9 and Local Ad");

    /* Configured combined addon intentionally selected -> 14 combined rows remain valid */
    reset_meta("[{\"transportUrl\":\"https://v3-cinemeta.strem.io/manifest.json\",\"manifest\":{\"id\":\"cinemeta\",\"name\":\"Cinemeta\",\"types\":[\"series\"],\"resources\":[\"meta\"]}}]");
    sb_meta("series", "tt0386676", meta_answer, NULL);
    reply_meta(2, 200, combStr);
    CHK(gMetaCalls == 1 && gMetaGot != NULL, "combined addon meta delivered");
    CHK(find_ep(gMetaGot, "tt0386676:4:15") == NULL && !strcmp(js_str(find_ep(gMetaGot, "tt0386676:4:9"), "name", ""), "Dinner Party"),
        "intentional combined order remains valid");

    reset_meta("[]");
    free(splitStr); free(combStr);
  }

  /* 9. Partial-season fixture: S04 with matching E01 date + undated E09 (Local Ad) against 14-ep combined TMDB */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386684", "office_combined");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386684");
    cJSON *vs = cJSON_CreateArray();
    add_ep(vs, "tt0386684:4:1", 4, 1, "Fun Run (Part 1)", "2007-09-27");
    add_ep(vs, "tt0386684:4:9", 4, 9, "Local Ad", ""); /* undated split E09 */
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_episode_compatible(m, L, 4, 9) == 0, "partial season undated E09 NOT approved by E01 date");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386684:4:9"), "name", ""), "Local Ad"),
        "partial season undated E09 keeps Local Ad (NOT relabeled Jantar / Dinner Party)");
    cJSON_Delete(m);
  }

  /* 10. Partial-season fixture: S04 E01 matching date + E09 dated Local Ad (2007-10-25) -> conflict invalidates BOTH */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386685", "office_combined");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386685");
    cJSON *vs = cJSON_CreateArray();
    add_ep(vs, "tt0386685:4:1", 4, 1, "Fun Run (Part 1)", "2007-09-27");
    add_ep(vs, "tt0386685:4:9", 4, 9, "Local Ad", "2007-10-25");
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_episode_compatible(m, L, 4, 1) == 0, "E09 date conflict invalidates partial S04 E01 too");
    CHK(tmdb_episode_compatible(m, L, 4, 9) == 0, "E09 date conflict rejects E09");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386685:4:9"), "name", ""), "Local Ad"),
        "partial season dated E09 keeps Local Ad");
    cJSON_Delete(m);
  }

  /* 11. Ongoing season with E01..E08 dated + E09 undated: dated rows localize, undated E09 stays original */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386686", "ongoing_tmdb");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386686");
    cJSON *vs = cJSON_CreateArray();
    const char *dts[8] = { "2024-01-01", "2024-01-08", "2024-01-15", "2024-01-22", "2024-01-29", "2024-02-05", "2024-02-12", "2024-02-19" };
    for (int e = 1; e <= 8; e++) {
      char eid[32], nm[32]; snprintf(eid, sizeof eid, "tt0386686:4:%d", e); snprintf(nm, sizeof nm, "Orig %d", e);
      add_ep(vs, eid, 4, e, nm, dts[e - 1]);
    }
    add_ep(vs, "tt0386686:4:9", 4, 9, "Orig 9", "");
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_episode_compatible(m, L, 4, 8) == 1, "ongoing dated E08 approved");
    CHK(tmdb_episode_compatible(m, L, 4, 9) == 0, "ongoing undated E09 not blindly approved");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386686:4:8"), "name", ""), "Ep 8 PT"), "ongoing dated E08 localized");
    CHK(!strcmp(js_str(find_ep(m, "tt0386686:4:9"), "name", ""), "Orig 9"), "ongoing undated E09 keeps original name");
    cJSON_Delete(m);
  }

  /* 12. Same count & max episode number, both undated, different episodes -> NEVER relabel Local Ad as Dinner Party */
  {
    const TmdbLoc *L = load_loc_legacy_2elem("tt0386687", 0);
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386687");
    cJSON *vs = cJSON_CreateArray();
    for (int e = 1; e <= 14; e++) {
      char eid[32]; snprintf(eid, sizeof eid, "tt0386687:4:%d", e);
      add_ep(vs, eid, 4, e, e == 9 ? "Local Ad" : "Other Ep", "");
    }
    cJSON_AddItemToObject(m, "videos", vs);
    CHK(tmdb_season_compatible(m, L, 4) == 0, "14 vs 14 undated season not treated as compatible");
    CHK(tmdb_episode_compatible(m, L, 4, 9) == 0, "14 vs 14 undated E09 not treated as compatible");
    tmdb_apply_meta(m, L);
    CHK(!strcmp(js_str(find_ep(m, "tt0386687:4:9"), "name", ""), "Local Ad"),
        "14 vs 14 undated E09 keeps Local Ad (NOT Jantar)");
    cJSON_Delete(m);
  }

  /* 13. Next Up / video lookup uses exact video row metadata, never ID suffix */
  {
    const TmdbLoc *L = load_loc_fresh("tt0386688", "office_combined");
    cJSON *m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "id", "tt0386688");
    cJSON *vs = cJSON_CreateArray();
    add_ep(vs, "addon:4:0", 4, 1, "Fun Run", "2007-09-27");
    add_ep(vs, "addon:4:1", 4, 2, "Dunder Mifflin Infinity", "2007-10-04");
    cJSON_AddItemToObject(m, "videos", vs);
    const char *nm = NULL, *ov = NULL;
    CHK(tmdb_episode_for_video(m, L, "addon:4:1", &nm, &ov) == 1 && !strcmp(nm, "Dunder Mifflin Infinity"),
        "addon:4:1 with explicit S4E02 metadata resolves S4E02 title (NOT S4E01 from ID suffix)");
    CHK(tmdb_episode_for_video(m, L, "addon:4:0", &nm, &ov) == 1 && !strcmp(nm, "Corrida Beneficente"),
        "addon:4:0 with explicit S4E01 metadata resolves S4E01 title");
    CHK(tmdb_episode_for_video(m, L, "addon:4:99", &nm, &ov) == 0,
        "missing video ID returns 0 without ID suffix parsing");
    cJSON_Delete(m);
  }

  printf(bad ? "test_epid: %d FAILED\n" : "test_epid: all passed\n", bad);
  return bad != 0;
}
