/* File-aware automatic subtitle selection policy (see subpick.h). */
#include "core/subpick.h"
#include "core/forcedsubs.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static unsigned utf8_next(const unsigned char **p) {
  unsigned c = *(*p)++;
  if (c < 0x80) return c;
  int n = (c & 0xe0) == 0xc0 ? 1 : (c & 0xf0) == 0xe0 ? 2 : (c & 0xf8) == 0xf0 ? 3 : 0;
  if (!n) return ' ';
  c &= (1u << (6 - n)) - 1;
  for (int i = 0; i < n; i++) {
    if ((**p & 0xc0) != 0x80) return ' ';
    c = (c << 6) | (*(*p)++ & 0x3f);
  }
  return c;
}

static char latin_fold_ch(unsigned c) {
  if (c < 128) return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : (char)c;
  switch (c) {
    case 0xc0: case 0xc1: case 0xc2: case 0xc3: case 0xc4: case 0xc5:
    case 0xe0: case 0xe1: case 0xe2: case 0xe3: case 0xe4: case 0xe5: return 'a';
    case 0xc7: case 0xe7: return 'c';
    case 0xc8: case 0xc9: case 0xca: case 0xcb:
    case 0xe8: case 0xe9: case 0xea: case 0xeb: return 'e';
    case 0xcc: case 0xcd: case 0xce: case 0xcf:
    case 0xec: case 0xed: case 0xee: case 0xef: return 'i';
    case 0xd1: case 0xf1: return 'n';
    case 0xd2: case 0xd3: case 0xd4: case 0xd5: case 0xd6:
    case 0xf2: case 0xf3: case 0xf4: case 0xf5: case 0xf6: return 'o';
    case 0xd9: case 0xda: case 0xdb: case 0xdc:
    case 0xf9: case 0xfa: case 0xfb: case 0xfc: return 'u';
    case 0xdd: case 0xfd: case 0xff: return 'y';
    default: return ' ';
  }
}

static void fold_words(const char *src, char *out, size_t cap) {
  if (!cap) return;
  size_t n = 0;
  const unsigned char *p = (const unsigned char *)(src ? src : "");
  out[n++] = ' ';
  while (*p && n + 2 < cap) {
    unsigned c = utf8_next(&p);
    char f = latin_fold_ch(c);
    int al = (f >= 'a' && f <= 'z') || (f >= '0' && f <= '9');
    if (al) out[n++] = f;
    else if (out[n - 1] != ' ') out[n++] = ' ';
  }
  if (out[n - 1] != ' ') out[n++] = ' ';
  out[n] = 0;
}

static int has_word(const char *folded, const char *w) {
  char k[64];
  size_t l = strlen(w);
  if (l + 3 > sizeof k) return 0;
  k[0] = ' '; memcpy(k + 1, w, l); k[l + 1] = ' '; k[l + 2] = 0;
  return strstr(folded, k) != NULL;
}

static int any_word(const char *folded, const char *const *ws) {
  for (int i = 0; ws[i]; i++) if (has_word(folded, ws[i])) return 1;
  return 0;
}

static int subpick_variant_text(const char *lang, const char *text, int allowBareBr) {
  if (!text || !*text) return SUBVAR_NONE;
  char can[16] = "";
  subs_lang_canon(lang, can, sizeof can);
  char f[512];
  fold_words(text, f, sizeof f);

  if (!strcmp(can, "por")) {
    static const char *const BR_FULL[] = { "brazil", "brazilian", "brasil", "brasileiro", "brasileira", "pt br", "ptbr", "pob", "br", NULL };
    static const char *const BR_REL[] = { "brazil", "brazilian", "brasil", "brasileiro", "brasileira", "pt br", "ptbr", "pob", NULL };
    static const char *const PT[] = { "portugal", "european", "europeu", "europeia", "iberico", "iberica", "pt pt", "ptpt", "pt eu", NULL };
    int br = any_word(f, allowBareBr ? BR_FULL : BR_REL), pt = any_word(f, PT);
    if (br && !pt) return SUBVAR_PT_BR;
    if (pt && !br) return SUBVAR_PT_PT;
  } else if (!strcmp(can, "spa")) {
    static const char *const LA[] = { "latin", "latino", "latam", "hispan", "mexic", "es 419", "es la", "spl", NULL };
    static const char *const ES[] = { "spain", "castilian", "castellano", "espana", "european", "es es", NULL };
    int la = any_word(f, LA), es = any_word(f, ES);
    if (la && !es) return SUBVAR_ES_LA;
    if (es && !la) return SUBVAR_ES_ES;
  }
  return SUBVAR_NONE;
}

int subpick_variant(const char *lang, const char *text) {
  char l[24] = "";
  if (lang) {
    size_t i = 0;
    for (; lang[i] && i + 1 < sizeof l; i++) {
      char c = lang[i];
      if (c == '_') c = '-';
      else if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
      l[i] = c;
    }
    l[i] = 0;
  }
  if (!strcmp(l, "pob") || !strcmp(l, "pb") || !strcmp(l, "pt-br") || !strcmp(l, "ptbr") || !strcmp(l, "por-br"))
    return SUBVAR_PT_BR;
  if (!strcmp(l, "pt-pt") || !strcmp(l, "ptpt") || !strcmp(l, "por-pt") || !strcmp(l, "pt-eu"))
    return SUBVAR_PT_PT;
  if (!strcmp(l, "spl") || !strcmp(l, "es-419") || !strcmp(l, "es-la") || !strcmp(l, "es-mx") || !strcmp(l, "spa-419"))
    return SUBVAR_ES_LA;
  if (!strcmp(l, "es-es") || !strcmp(l, "spa-es"))
    return SUBVAR_ES_ES;

  return subpick_variant_text(l, text, 1);
}

int subpick_variant_tier(const char *candLang, const char *candText, const char *wantLang) {
  if (!subs_lang_match(candLang, wantLang)) return 0;
  int wv = subpick_variant(wantLang, NULL);
  int vCode = subpick_variant(candLang, NULL);
  int vTxt = subpick_variant_text(candLang, candText, 1);
  if (vCode != SUBVAR_NONE && vTxt != SUBVAR_NONE && vCode != vTxt) return 0;
  int cv = vCode != SUBVAR_NONE ? vCode : vTxt;
  if (wv == SUBVAR_NONE) return cv == SUBVAR_NONE ? 2 : 1;
  if (cv == wv) return 2;
  if (cv == SUBVAR_NONE) return 1;
  return 0;
}

int subpick_commentary(const char *text) {
  if (!text || !*text) return 0;
  char f[512];
  fold_words(text, f, sizeof f);
  static const char *const W[] = { "comment", "kommentar", "commento", "comentario", "commentaar", "komentarz", "komment", NULL };
  for (int i = 0; W[i]; i++) if (strstr(f, W[i])) return 1;
  return 0;
}

static int hexval(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static int has_ci_ext(const char *s, size_t len, const char *const *exts) {
  for (int i = 0; exts[i]; i++) {
    size_t el = strlen(exts[i]);
    if (len > el && !strncasecmp(s + len - el, exts[i], el)) return (int)el;
  }
  return 0;
}

static void stream_basename(const char *streamFile, const char *streamUrl, char *out, size_t cap) {
  out[0] = 0;
  if (streamFile && *streamFile) {
    const char *sl = strrchr(streamFile, '/'), *bs = strrchr(streamFile, '\\');
    const char *p = sl > bs ? sl + 1 : bs ? bs + 1 : streamFile;
    snprintf(out, cap, "%s", p);
    return;
  }
  if (!streamUrl || !*streamUrl) return;
  const char *q = strpbrk(streamUrl, "?#");
  size_t ulen = q ? (size_t)(q - streamUrl) : strlen(streamUrl);
  const char *sl = NULL;
  for (size_t i = 0; i < ulen; i++) if (streamUrl[i] == '/') sl = streamUrl + i + 1;
  if (!sl || (size_t)(streamUrl + ulen - sl) == 0) return;
  char tmp[512];
  size_t o = 0;
  for (const char *p = sl; p < streamUrl + ulen && o + 1 < sizeof tmp; p++) {
    if (*p == '%' && p + 2 < streamUrl + ulen) {
      int a = hexval(p[1]), b = hexval(p[2]);
      if (a >= 0 && b >= 0) { tmp[o++] = (char)((a << 4) | b); p += 2; continue; }
    }
    tmp[o++] = *p;
  }
  tmp[o] = 0;
  static const char *const VID_EXT[] = { ".mkv", ".mp4", ".avi", ".m4v", ".mov", ".ts", ".webm", NULL };
  if (has_ci_ext(tmp, o, VID_EXT)) snprintf(out, cap, "%s", tmp);
}

static void strip_cand_suffixes(char *s) {
  static const char *const SUB_EXT[] = { ".gz", ".srt", ".vtt", ".ass", ".ssa", ".sub", ".txt", NULL };
  static const char *const TRAILS[] = {
    ".pt-br", ".pt_br", ".pt-pt", ".pt_pt", ".en-us", ".en_us", ".en-gb", ".en_gb", ".es-la", ".es_la", ".es-419",
    ".ptbr", ".ptpt", ".pob", ".por", ".pt", ".eng", ".en", ".spa", ".spl", ".es", ".fre", ".fra", ".fr", ".ger", ".deu", ".de",
    ".sdh", ".hi", ".cc", ".forced", ".default", ".full", ".utf8",
    "-pt-br", "-pt_br", "-pt-pt", "-pt_pt", "-en-us", "-en-gb", "-es-la", "-es-419",
    "-ptbr", "-pob", "-por", "-eng", "-spa", "-sdh", "-forced",
    "_pt-br", "_pt_br", "_ptbr", "_pob", "_por", "_eng", "_sdh", "_forced", NULL
  };
  size_t len = strlen(s);
  for (int pass = 0; pass < 3; pass++) {
    int el = has_ci_ext(s, len, SUB_EXT);
    if (!el) break;
    len -= (size_t)el; s[len] = 0;
  }
  for (;;) {
    int el = has_ci_ext(s, len, TRAILS);
    if (!el) break;
    len -= (size_t)el; s[len] = 0;
  }
}

static void strip_vid_ext(char *s) {
  static const char *const VID_EXT[] = { ".mkv", ".mp4", ".avi", ".m4v", ".mov", ".ts", ".webm", NULL };
  size_t len = strlen(s);
  int el = has_ci_ext(s, len, VID_EXT);
  if (el) s[len - (size_t)el] = 0;
}

static void extract_group(const char *stem, char *grp, size_t cap) {
  grp[0] = 0;
  const char *dash = strrchr(stem, '-');
  if (!dash || !dash[1]) return;
  const char *g = dash + 1;
  size_t n = 0;
  for (; g[n]; n++) {
    unsigned char c = (unsigned char)g[n];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return;
  }
  if (n < 2 || n >= cap) return;
  static const char *const NOT_GRP[] = { "dl", "ray", "hd", "rip", "264", "265", "ac3", NULL };
  char low[32];
  for (size_t i = 0; i < n; i++) low[i] = (char)tolower((unsigned char)g[i]);
  low[n] = 0;
  for (int i = 0; NOT_GRP[i]; i++) if (!strcmp(low, NOT_GRP[i])) return;
  if (low[0] == 'e' && isdigit((unsigned char)low[1])) return;
  snprintf(grp, cap, "%s", low);
}

static int is_se_tok(const char *s) {
  if (s[0] != 's' || !isdigit((unsigned char)s[1])) return 0;
  const char *p = s + 1;
  while (isdigit((unsigned char)*p)) p++;
  if (*p != 'e' || !isdigit((unsigned char)p[1])) return 0;
  return 1;
}

static int is_ep_only(const char *s) {
  if (s[0] != 'e' || !isdigit((unsigned char)s[1])) return 0;
  for (const char *p = s + 1; *p; p++) if (!isdigit((unsigned char)*p)) return 0;
  return 1;
}

static int is_digits(const char *s) {
  if (!*s) return 0;
  for (; *s; s++) if (!isdigit((unsigned char)*s)) return 0;
  return 1;
}

static int is_uni_sep(unsigned c) {
  return c == 0x00A0 || (c >= 0x2000 && c <= 0x206F) || (c >= 0x3000 && c <= 0x303F) ||
         (c >= 0xFF01 && c <= 0xFF0F) || (c >= 0xFF1A && c <= 0xFF20) ||
         (c >= 0xFF3B && c <= 0xFF40) || (c >= 0xFF5B && c <= 0xFF65);
}

static int tokenize_release(const char *stem, char tok[][64], int max) {
  char raw[64][64];
  int nr = 0;
  size_t l = 0;
  char cur[64];
  for (const unsigned char *p = (const unsigned char *)stem;;) {
    const unsigned char *start = p;
    unsigned c = utf8_next(&p);
    size_t clen = (size_t)(p - start);
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      if (l + 1 >= sizeof cur) return -1;
      cur[l++] = (char)tolower((int)c);
      continue;
    }
    if (c >= 0x80 && !is_uni_sep(c)) {
      if (l + clen >= sizeof cur) return -1;
      memcpy(cur + l, start, clen);
      l += clen;
      continue;
    }
    if (l > 0) {
      cur[l] = 0;
      if (nr >= 64) return -1;
      memcpy(raw[nr++], cur, l + 1);
      l = 0;
    }
    if (!*start) break;
  }
  int n = 0;
  for (int i = 0; i < nr; i++) {
    if (n >= max) return -1;
    const char *a = raw[i], *b = i + 1 < nr ? raw[i + 1] : NULL, *c = i + 2 < nr ? raw[i + 2] : NULL;
    char merged[64] = "";
    if (b && c && !strcmp(a, "e") && !strcmp(b, "ac") && !strcmp(c, "3")) { snprintf(merged, sizeof merged, "eac3"); i += 2; }
    else if (b && c && !strcmp(a, "dts") && !strcmp(b, "hd") && !strcmp(c, "ma")) { snprintf(merged, sizeof merged, "dtshdma"); i += 2; }
    else if (b && c && (!strcmp(a, "ddp") || !strcmp(a, "dd")) && is_digits(b) && is_digits(c)) { snprintf(merged, sizeof merged, "%s%s%s", a, b, c); i += 2; }
    else if (b && c && !strcmp(a, "aac") && is_digits(b) && is_digits(c)) { snprintf(merged, sizeof merged, "aac%s%s", b, c); i += 2; }
    else if (b && !strcmp(a, "web") && (!strcmp(b, "dl") || !strcmp(b, "rip"))) { snprintf(merged, sizeof merged, "web%s", b); i++; }
    else if (b && !strcmp(a, "blu") && !strcmp(b, "ray")) { snprintf(merged, sizeof merged, "bluray"); i++; }
    else if (b && (!strcmp(a, "h") || !strcmp(a, "x")) && (!strcmp(b, "264") || !strcmp(b, "265"))) { snprintf(merged, sizeof merged, "%s%s", a, b); i++; }
    else if (b && !strcmp(a, "ac") && !strcmp(b, "3")) { snprintf(merged, sizeof merged, "ac3"); i++; }
    else if (b && !strcmp(a, "eac") && !strcmp(b, "3")) { snprintf(merged, sizeof merged, "eac3"); i++; }
    else if (b && !strcmp(a, "dts") && !strcmp(b, "hd")) { snprintf(merged, sizeof merged, "dtshd"); i++; }
    else if (b && is_se_tok(a) && is_ep_only(b)) { snprintf(merged, sizeof merged, "%s%s", a, b); i++; }
    else if (b && !strcmp(a, "pt") && is_digits(b)) { snprintf(merged, sizeof merged, "part"); }
    else if (!strcmp(a, "4k")) { snprintf(merged, sizeof merged, "2160p"); }
    else snprintf(merged, sizeof merged, "%s", a);
    snprintf(tok[n++], 64, "%s", merged);
  }
  return n;
}

static int has_tech_fingerprint(char tok[][64], int n) {
  static const char *const TECH[] = {
    "2160p", "1080p", "720p", "576p", "480p",
    "webdl", "webrip", "bluray", "bdrip", "brrip", "hdtv", "dvdrip", "remux",
    "h264", "x264", "h265", "x265", "hevc", "av1", NULL
  };
  for (int i = 0; i < n; i++)
    for (int j = 0; TECH[j]; j++)
      if (!strcmp(tok[i], TECH[j])) return 1;
  return 0;
}

int subpick_release_match(const char *streamFile, const char *streamUrl, const char *candName) {
  if (!candName || !*candName) return 0;
  char sbuf[512], cbuf[512];
  stream_basename(streamFile, streamUrl, sbuf, sizeof sbuf);
  if (!sbuf[0]) return 0;
  strip_vid_ext(sbuf);

  const char *csl = strrchr(candName, '/'), *cbs = strrchr(candName, '\\');
  const char *cp = csl > cbs ? csl + 1 : cbs ? cbs + 1 : candName;
  snprintf(cbuf, sizeof cbuf, "%s", cp);
  strip_cand_suffixes(cbuf);

  char grpA[32], grpB[32];
  extract_group(sbuf, grpA, sizeof grpA);
  extract_group(cbuf, grpB, sizeof grpB);
  if (!grpA[0] || !grpB[0] || strcmp(grpA, grpB) != 0) return 0;

  char tokA[64][64], tokB[64][64];
  int na = tokenize_release(sbuf, tokA, 64);
  int nb = tokenize_release(cbuf, tokB, 64);
  if (na < 3 || nb < 3 || na != nb) return 0;
  if (!has_tech_fingerprint(tokA, na)) return 0;
  for (int i = 0; i < na; i++) if (strcmp(tokA[i], tokB[i]) != 0) return 0;
  return 1;
}

SubEv subpick_ext_evidence(const char *streamFile, const char *streamUrl, const SubEntry *e) {
  if (!e) return SUBEV_NONE;
  if (e->hm) return SUBEV_HASH;
  if (e->rel[0] && subpick_release_match(streamFile, streamUrl, e->rel)) return SUBEV_RELEASE;
  if (!e->rel[0] && e->label[0] && subpick_release_match(streamFile, streamUrl, e->label)) return SUBEV_RELEASE;
  return SUBEV_NONE;
}

typedef struct {
  int valid;
  int list;
  int idx;
  int tier;
  SubEv ev;
  int prefAddon;
  int isAddon;
} ExtPick;

static int ext_better(const ExtPick *a, const ExtPick *b) {
  if (!b->valid) return a->valid;
  if (!a->valid) return 0;
  if (a->tier != b->tier) return a->tier > b->tier;
  if (a->ev != b->ev) return a->ev > b->ev;
  if (a->prefAddon != b->prefAddon) return a->prefAddon > b->prefAddon;
  if (a->isAddon != b->isAddon) return a->isAddon > b->isAddon;
  return a->idx < b->idx;
}

static void scan_ext_list(const SubPickInput *in, int list, const SubEntry *arr, int n,
                          const char *wantLang, const char *prefAddon, int allowUnverified, ExtPick *best) {
  for (int i = 0; i < n; i++) {
    const SubEntry *e = &arr[i];
    if (!in->wantForced && e->forced) continue;
    if (in->wantForced && !e->forced) continue;
    const char *txt = e->label[0] ? e->label : e->name;
    if (!in->wantForced && (subpick_commentary(txt) || (e->rel[0] && subpick_commentary(e->rel)))) continue;
    if (!subs_lang_match(e->lang, wantLang)) continue;
    int vCode = subpick_variant(e->lang, NULL);
    int vTxt = subpick_variant_text(e->lang, txt, 1);
    int vRel = e->rel[0] ? subpick_variant_text(e->lang, e->rel, 0) : SUBVAR_NONE;
    if (vCode != SUBVAR_NONE && ((vTxt != SUBVAR_NONE && vTxt != vCode) || (vRel != SUBVAR_NONE && vRel != vCode))) continue;
    if (vTxt != SUBVAR_NONE && vRel != SUBVAR_NONE && vTxt != vRel) continue;
    int wv = subpick_variant(wantLang, NULL);
    int cv = vCode != SUBVAR_NONE ? vCode : (vTxt != SUBVAR_NONE ? vTxt : vRel);
    int tier = (wv == SUBVAR_NONE) ? (cv == SUBVAR_NONE ? 2 : 1)
             : (cv == wv) ? 2 : (cv == SUBVAR_NONE ? 1 : 0);
    if (tier <= 0) continue;
    SubEv ev = subpick_ext_evidence(in->streamFile, in->streamUrl, e);
    if (!allowUnverified && ev == SUBEV_NONE) continue;
    ExtPick c = {
      1, list, i, tier, ev,
      (prefAddon && *prefAddon && !strcmp(e->addon, prefAddon)) ? 1 : 0,
      list == 2 ? 1 : 0
    };
    if (ext_better(&c, best)) *best = c;
  }
}

static int pick_embedded(const SubPickInput *in, const char *wantLang, const char *prefName) {
  int hasText = 0;
  for (int i = 0; i < in->nEmb; i++)
    if (in->emb[i].kind == 1 || in->emb[i].kind == 2) { hasText = 1; break; }

  int best = -1, bestTier = 0, bestPref = 0, bestNonPic = 0, bestSdh = 1;
  for (int i = 0; i < in->nEmb; i++) {
    const SubPickEmb *t = &in->emb[i];
    if (!t->playable) continue;
    int pref = (prefName && *prefName && !strcmp(t->name, prefName)) ? 1 : 0;
    if (t->kind == 3 && hasText && !pref) continue;
    if (!in->wantForced && t->forced) continue;
    if (in->wantForced && !t->forced) continue;
    if (!in->wantForced && subpick_commentary(t->name)) continue;
    int tier = subpick_variant_tier(t->lang, t->name, wantLang);
    if (tier <= 0) continue;
    int nonPic = t->kind != 3;
    if (best < 0 || pref > bestPref ||
        (pref == bestPref && (tier > bestTier ||
         (tier == bestTier && (nonPic > bestNonPic || (nonPic == bestNonPic && t->sdh < bestSdh)))))) {
      best = i; bestTier = tier; bestPref = pref; bestNonPic = nonPic; bestSdh = t->sdh;
    }
  }
  return best;
}

static void pass_decide(const SubPickInput *in, const char *wantLang, const char *prefName,
                        const char *prefAddon, int isFallback, SubPickResult *out) {
  memset(out, 0, sizeof *out);
  out->isFallback = isFallback;

  /* 1. Remembered external addon preference: check verified match from prefAddon before embedded. */
  if (prefAddon && *prefAddon) {
    ExtPick prefBest = {0};
    scan_ext_list(in, 2, in->adx, in->nAdx, wantLang, prefAddon, 0, &prefBest);
    scan_ext_list(in, 1, in->ext, in->nExt, wantLang, prefAddon, 0, &prefBest);
    if (prefBest.valid && prefBest.prefAddon) {
      out->act = SUBPICK_EXT; out->done = 1; out->extList = prefBest.list; out->extIdx = prefBest.idx;
      out->ev = prefBest.ev; out->varTier = prefBest.tier;
      return;
    }
    if (in->adxLoading && !in->sameWaitOver) {
      out->act = SUBPICK_WAIT_SAME; return;
    }
  }

  /* 2. Embedded tracks win when usable and matching the requested variant. */
  int em = pick_embedded(in, wantLang, prefName);
  if (em >= 0) {
    out->act = SUBPICK_EMB; out->done = 1; out->embIdx = in->emb[em].idx;
    out->varTier = subpick_variant_tier(in->emb[em].lang, in->emb[em].name, wantLang);
    return;
  }
  if (!in->embKnown && !in->embWaitOver) {
    out->act = SUBPICK_WAIT_EMB; return;
  }

  /* 3. Verified external tracks (hash or exact normalized release). */
  ExtPick best = {0};
  scan_ext_list(in, 2, in->adx, in->nAdx, wantLang, prefAddon, 0, &best);
  scan_ext_list(in, 1, in->ext, in->nExt, wantLang, prefAddon, 0, &best);

  int loading = in->extLoading || in->adxLoading;
  if (best.valid) {
    /* Primary-language exact-variant verified match can be selected immediately. */
    if (!isFallback && best.tier == 2) {
      out->act = SUBPICK_EXT; out->done = 1; out->extList = best.list; out->extIdx = best.idx;
      out->ev = best.ev; out->varTier = best.tier;
      return;
    }
    if (loading && !in->extWaitOver) {
      out->act = SUBPICK_WAIT_EXT; return;
    }
    out->act = SUBPICK_EXT; out->done = 1; out->extList = best.list; out->extIdx = best.idx;
    out->ev = best.ev; out->varTier = best.tier;
    return;
  }

  if (loading && !in->extWaitOver) {
    out->act = SUBPICK_WAIT_EXT; return;
  }

  /* 4. Legacy fallback only when explicitly enabled. */
  if (in->mode == SUBPICK_LEGACY) {
    scan_ext_list(in, 2, in->adx, in->nAdx, wantLang, prefAddon, 1, &best);
    scan_ext_list(in, 1, in->ext, in->nExt, wantLang, prefAddon, 1, &best);
    if (best.valid) {
      out->act = SUBPICK_EXT; out->done = 1; out->extList = best.list; out->extIdx = best.idx;
      out->ev = SUBEV_NONE; out->varTier = best.tier;
      return;
    }
  }

  out->act = SUBPICK_NONE;
  out->done = 1;
}

void subpick_decide(const SubPickInput *in, SubPickResult *out) {
  memset(out, 0, sizeof *out);
  if (!in) { out->done = 1; return; }
  if (in->pref.kind == SUBPREF_OFF) { out->act = SUBPICK_NONE; out->done = 1; return; }
  if (in->picDecodersPending) { out->act = SUBPICK_WAIT_PIC; return; }

  const char *w = in->wantLang ? in->wantLang : "";
  if (in->pref.kind == SUBPREF_NONE && !*w) { out->act = SUBPICK_NONE; out->done = 1; return; }
  if (in->pref.kind != SUBPREF_NONE && in->pref.lang[0]) {
    pass_decide(in, in->pref.lang,
                in->pref.kind == SUBPREF_EMB ? in->pref.name : NULL,
                in->pref.kind == SUBPREF_EXT ? in->pref.name : NULL,
                0, out);
    if (out->act != SUBPICK_NONE) return;
    if (*w && !subs_lang_match(in->pref.lang, w)) {
      pass_decide(in, w, NULL, NULL, 0, out);
      if (out->act != SUBPICK_NONE) return;
    }
  } else if (*w) {
    pass_decide(in, w, NULL, NULL, 0, out);
    if (out->act != SUBPICK_NONE) return;
  }

  const char *fb = in->fallbackLang ? in->fallbackLang : "";
  if (*w && *fb && !subs_lang_match(w, fb) &&
      (in->pref.kind == SUBPREF_NONE || !in->pref.lang[0] || !subs_lang_match(in->pref.lang, fb))) {
    pass_decide(in, fb, NULL, NULL, 1, out);
    if (out->act != SUBPICK_NONE) return;
  }

  out->act = SUBPICK_NONE;
  out->done = (in->mode == SUBPICK_SAFE && (in->extLoading || in->adxLoading)) ? 0 : 1;
}
