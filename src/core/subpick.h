/* File-aware automatic subtitle selection policy.
   Pure decision logic: takes embedded tracks, external/addon lists, loading state,
   stream hints, and preferences; returns whether to wait, pick a track, or stay off. */
#ifndef SB_SUBPICK_H
#define SB_SUBPICK_H
#include "core/stremio.h"
#include "core/subs.h"

#define SB_EMB_MAX 64

enum { SUBVAR_NONE = 0, SUBVAR_PT_BR = 1, SUBVAR_PT_PT = 2, SUBVAR_ES_LA = 3, SUBVAR_ES_ES = 4 };
typedef enum { SUBEV_NONE = 0, SUBEV_RELEASE = 1, SUBEV_HASH = 2 } SubEv;
typedef enum { SUBPICK_SAFE = 0, SUBPICK_LEGACY = 1 } SubPickMode;
typedef enum { SUBPREF_NONE = 0, SUBPREF_OFF, SUBPREF_EMB, SUBPREF_EXT } SubPrefKind;
typedef enum {
  SUBPICK_NONE = 0,
  SUBPICK_WAIT_EMB,
  SUBPICK_WAIT_EXT,
  SUBPICK_WAIT_SAME,
  SUBPICK_WAIT_PIC,
  SUBPICK_EMB,
  SUBPICK_EXT
} SubPickAct;

typedef struct {
  char lang[16], name[64];
  int idx, forced, sdh;
  int kind;     /* 0 unknown, 1 plain text, 2 ASS/SSA, 3 pictures */
  int playable; /* 1 if this track can be rendered (or LG TV-handled picture) */
} SubPickEmb;

typedef struct {
  SubPrefKind kind;
  char lang[24], name[96];
} SubPickPref;

typedef struct {
  SubPickMode mode;
  int wantForced;
  const char *wantLang;
  const char *fallbackLang;
  SubPickPref pref;
  const char *streamFile;
  const char *streamUrl;
  const SubPickEmb *emb;
  int nEmb;
  int embKnown;
  int embWaitOver;
  int picDecodersPending;
  const SubEntry *ext;
  int nExt;
  int extLoading;
  const SubEntry *adx;
  int nAdx;
  int adxLoading;
  int extWaitOver;
  int sameWaitOver;
} SubPickInput;

typedef struct {
  SubPickAct act;
  int done;       /* 1 if automatic selection is finished (selected or permanently none) */
  int embIdx;     /* VidTrack.idx when act == SUBPICK_EMB */
  int extList;    /* 1 = ext, 2 = adx when act == SUBPICK_EXT */
  int extIdx;     /* index in ext or adx when act == SUBPICK_EXT */
  SubEv ev;       /* evidence level for SUBPICK_EXT */
  int varTier;    /* 0..2 */
  int isFallback; /* 1 if fallbackLang was used */
} SubPickResult;

int   subpick_variant(const char *lang, const char *text);
int   subpick_variant_tier(const char *candLang, const char *candText, const char *wantLang);
int   subpick_commentary(const char *text);
int   subpick_release_match(const char *streamFile, const char *streamUrl, const char *candName);
SubEv subpick_ext_evidence(const char *streamFile, const char *streamUrl, const SubEntry *e);
void  subpick_decide(const SubPickInput *in, SubPickResult *out);

/* Monotonic request token gate immune to player state resets across close/reopen. */
typedef struct { unsigned seq, cur; } SubReqGate;
static inline unsigned subpick_gate_next(SubReqGate *g) {
  g->seq++;
  if (!g->seq) g->seq++;
  g->cur = g->seq;
  return g->cur;
}
static inline void subpick_gate_reset(SubReqGate *g) {
  g->seq++;
  if (!g->seq) g->seq++;
  g->cur = 0;
}
static inline int subpick_gate_accept(const SubReqGate *g, int open, int closing, unsigned tok) {
  return open && !closing && g->cur != 0 && tok == g->cur;
}
#endif
